#include "runtime/vj_dvd_stream_scheduler.hpp"

#include <algorithm>
#include <cstring>

namespace vj::runtime {

VjDvdStreamScheduler::VjDvdStreamScheduler(size_t stream_ring_capacity) {
    stream_.ring_capacity = (stream_ring_capacity >= 256u) ? stream_ring_capacity : 256u;
    ring_buf_.assign(stream_.ring_capacity, uint8_t{0u});
}

void VjDvdStreamScheduler::reset() {
    queue_.clear();
    ready_callbacks_.clear();
    const size_t cap = stream_.ring_capacity;
    stream_ = DvdSchedStreamState{};
    stream_.ring_capacity = cap;
    std::fill(ring_buf_.begin(), ring_buf_.end(), uint8_t{0u});
    next_request_id_ = 1ull;
    submitted_ = 0ull;
    completed_ = 0ull;
    canceled_ = 0ull;
    io_errors_ = 0ull;
    callbacks_flushed_ = 0ull;
}

uint64_t VjDvdStreamScheduler::enqueue_read(
    uint32_t disc_offset,
    uint32_t length,
    uint8_t priority,
    DvdSchedCallback cb
) {
    const uint8_t clamped_prio = (priority > kDvdSchedMaxPriority) ? kDvdSchedMaxPriority : priority;
    const uint64_t id = next_request_id_++;
    queue_.push_back(DvdSchedRequest{id, clamped_prio, disc_offset, length, std::move(cb)});
    submitted_ += 1ull;
    return id;
}

bool VjDvdStreamScheduler::cancel_request(uint64_t request_id) {
    for (size_t i = 0u; i < queue_.size(); ++i) {
        if (queue_[i].request_id == request_id) {
            DvdSchedRequest req = std::move(queue_[i]);
            queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(i));
            DvdSchedCompletion comp{};
            comp.request_id = req.request_id;
            comp.priority = req.priority;
            comp.disc_offset = req.disc_offset;
            comp.bytes_transferred = 0u;
            comp.status = DvdSchedStatus::Canceled;
            ready_callbacks_.emplace_back(std::move(comp), std::move(req.callback));
            canceled_ += 1ull;
            return true;
        }
    }
    return false;
}

size_t VjDvdStreamScheduler::cancel_all_requests() {
    const size_t count = queue_.size();
    for (auto& req : queue_) {
        DvdSchedCompletion comp{};
        comp.request_id = req.request_id;
        comp.priority = req.priority;
        comp.disc_offset = req.disc_offset;
        comp.bytes_transferred = 0u;
        comp.status = DvdSchedStatus::Canceled;
        ready_callbacks_.emplace_back(std::move(comp), std::move(req.callback));
        canceled_ += 1ull;
    }
    queue_.clear();
    return count;
}

bool VjDvdStreamScheduler::pump_next() {
    if (queue_.empty()) {
        return false;
    }

    // Select lowest numeric priority (0 = highest), FIFO tie-break by request_id.
    size_t best_idx = 0u;
    for (size_t i = 1u; i < queue_.size(); ++i) {
        if (queue_[i].priority < queue_[best_idx].priority ||
            (queue_[i].priority == queue_[best_idx].priority &&
             queue_[i].request_id < queue_[best_idx].request_id)) {
            best_idx = i;
        }
    }

    DvdSchedRequest req = std::move(queue_[best_idx]);
    queue_.erase(queue_.begin() + static_cast<std::ptrdiff_t>(best_idx));

    DvdSchedCompletion comp{};
    comp.request_id = req.request_id;
    comp.priority = req.priority;
    comp.disc_offset = req.disc_offset;

    std::vector<uint8_t> data;
    if (reader_ && reader_(req.disc_offset, req.length, data)) {
        comp.bytes_transferred = static_cast<uint32_t>(data.size());
        comp.payload = std::move(data);
        comp.status = DvdSchedStatus::Completed;
        completed_ += 1ull;
    } else {
        comp.bytes_transferred = 0u;
        comp.status = DvdSchedStatus::IoError;
        io_errors_ += 1ull;
    }

    ready_callbacks_.emplace_back(std::move(comp), std::move(req.callback));
    return true;
}

size_t VjDvdStreamScheduler::pump_all() {
    size_t count = 0u;
    while (pump_next()) {
        ++count;
    }
    return count;
}

size_t VjDvdStreamScheduler::flush_callbacks() {
    auto pending = std::move(ready_callbacks_);
    ready_callbacks_.clear();
    for (const auto& [comp, cb] : pending) {
        if (cb) {
            cb(comp);
        }
        callbacks_flushed_ += 1ull;
    }
    return pending.size();
}

void VjDvdStreamScheduler::ring_push(const uint8_t* src, size_t len) noexcept {
    if (len == 0u || stream_.ring_capacity == 0u) {
        return;
    }
    const size_t first = std::min<size_t>(len, stream_.ring_capacity - stream_.ring_write_pos);
    std::memcpy(ring_buf_.data() + stream_.ring_write_pos, src, first);
    const size_t rem = len - first;
    if (rem > 0u) {
        std::memcpy(ring_buf_.data(), src + first, rem);
    }
    stream_.ring_write_pos = (stream_.ring_write_pos + len) % stream_.ring_capacity;
    stream_.ring_buffered += len;
}

bool VjDvdStreamScheduler::prepare_stream_async(
    uint32_t start_offset,
    uint32_t total_length,
    uint32_t chunk_size,
    bool loop,
    DvdSchedCallback ready_cb
) {
    if (total_length == 0u || chunk_size == 0u) {
        return false;
    }
    stream_.active = true;
    stream_.loop = loop;
    stream_.start_offset = start_offset;
    stream_.total_length = total_length;
    stream_.read_cursor = 0u;
    stream_.chunk_size = chunk_size;
    stream_.ring_read_pos = 0u;
    stream_.ring_write_pos = 0u;
    stream_.ring_buffered = 0u;
    stream_.total_prefetched = 0ull;
    stream_.total_consumed = 0ull;
    stream_.underrun_count = 0ull;

    const size_t prefetched = prefetch_stream_chunk();
    if (ready_cb) {
        DvdSchedCompletion comp{};
        comp.request_id = next_request_id_++;
        comp.priority = 0u;
        comp.disc_offset = start_offset;
        comp.bytes_transferred = static_cast<uint32_t>(prefetched);
        comp.status = (prefetched > 0u) ? DvdSchedStatus::Completed : DvdSchedStatus::IoError;
        ready_callbacks_.emplace_back(std::move(comp), std::move(ready_cb));
    }
    return prefetched > 0u;
}

size_t VjDvdStreamScheduler::prefetch_stream_chunk() {
    if (!stream_.active || !reader_) {
        return 0u;
    }
    const size_t free_bytes = ring_free_space();
    if (free_bytes == 0u) {
        return 0u;
    }

    if (stream_.read_cursor >= stream_.total_length) {
        if (!stream_.loop) {
            return 0u;
        }
        stream_.read_cursor = 0u;
    }

    const uint32_t remaining_in_track = stream_.total_length - stream_.read_cursor;
    const size_t to_read = std::min<size_t>(
        free_bytes,
        std::min<size_t>(static_cast<size_t>(stream_.chunk_size), static_cast<size_t>(remaining_in_track))
    );
    if (to_read == 0u) {
        return 0u;
    }

    std::vector<uint8_t> chunk;
    if (!reader_(stream_.start_offset + stream_.read_cursor, static_cast<uint32_t>(to_read), chunk)) {
        return 0u;
    }
    const size_t got = std::min<size_t>(chunk.size(), free_bytes);
    ring_push(chunk.data(), got);
    stream_.read_cursor += static_cast<uint32_t>(got);
    stream_.total_prefetched += got;
    return got;
}

size_t VjDvdStreamScheduler::consume_stream_bytes(uint8_t* dst, size_t count) {
    if (!stream_.active || count == 0u) {
        return 0u;
    }
    if (stream_.ring_buffered < count) {
        stream_.underrun_count += 1ull;
    }
    const size_t to_take = std::min<size_t>(count, stream_.ring_buffered);
    if (to_take == 0u) {
        return 0u;
    }
    const size_t first = std::min<size_t>(to_take, stream_.ring_capacity - stream_.ring_read_pos);
    if (dst != nullptr) {
        std::memcpy(dst, ring_buf_.data() + stream_.ring_read_pos, first);
    }
    const size_t rem = to_take - first;
    if (rem > 0u && dst != nullptr) {
        std::memcpy(dst + first, ring_buf_.data(), rem);
    }
    stream_.ring_read_pos = (stream_.ring_read_pos + to_take) % stream_.ring_capacity;
    stream_.ring_buffered -= to_take;
    stream_.total_consumed += to_take;
    return to_take;
}

void VjDvdStreamScheduler::cancel_stream(DvdSchedCallback cancel_cb) {
    const uint32_t off = stream_.start_offset;
    stream_.active = false;
    stream_.ring_read_pos = 0u;
    stream_.ring_write_pos = 0u;
    stream_.ring_buffered = 0u;
    if (cancel_cb) {
        DvdSchedCompletion comp{};
        comp.request_id = next_request_id_++;
        comp.priority = 0u;
        comp.disc_offset = off;
        comp.bytes_transferred = 0u;
        comp.status = DvdSchedStatus::Canceled;
        ready_callbacks_.emplace_back(std::move(comp), std::move(cancel_cb));
    }
}

DvdSchedStats VjDvdStreamScheduler::stats() const noexcept {
    return DvdSchedStats{
        submitted_,
        completed_,
        canceled_,
        io_errors_,
        callbacks_flushed_,
        queue_.size(),
        ready_callbacks_.size()
    };
}

} // namespace vj::runtime
