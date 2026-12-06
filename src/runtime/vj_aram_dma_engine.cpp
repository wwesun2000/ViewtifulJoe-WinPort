#include "vj_aram_dma_engine.hpp"

#include <algorithm>
#include <cstring>

namespace vj::runtime {

VjAramDmaEngine::VjAramDmaEngine() {
    aram_.resize(kAramTotalBytes, 0u);
    reset();
}

void VjAramDmaEngine::reset() {
    std::fill(aram_.begin(), aram_.end(), uint8_t{0});
    free_list_.clear();
    free_list_.push_back({ kAramOsReservedBytes, kAramTotalBytes - kAramOsReservedBytes });
    alloc_map_.clear();
    allocated_bytes_ = 0u;
    chunk_size_      = kArqDefaultChunkBytes;
    next_req_id_     = 1u;
    high_queue_.clear();
    low_queue_.clear();
    arq_stats_       = ArqStats{};
}

void VjAramDmaEngine::set_mram_callbacks(MramReadFn reader, MramWriteFn writer) {
    mram_reader_ = std::move(reader);
    mram_writer_ = std::move(writer);
}

void VjAramDmaEngine::set_chunk_size(uint32_t chunk_bytes) noexcept {
    chunk_size_ = std::max(kAramDmaAlignBytes, align_up_32(chunk_bytes));
}

uint32_t VjAramDmaEngine::align_up_32(uint32_t v) noexcept {
    const uint32_t rem = v % kAramDmaAlignBytes;
    return (rem == 0u) ? v : (v + (kAramDmaAlignBytes - rem));
}

void VjAramDmaEngine::coalesce_free_list() {
    if (free_list_.size() <= 1u) {
        return;
    }
    std::sort(free_list_.begin(), free_list_.end(), [](const FreeSegment& a, const FreeSegment& b) {
        return a.offset < b.offset;
    });

    std::vector<FreeSegment> merged;
    merged.reserve(free_list_.size());
    for (const auto& seg : free_list_) {
        if (seg.length == 0u) {
            continue;
        }
        if (!merged.empty() && (merged.back().offset + merged.back().length) == seg.offset) {
            merged.back().length += seg.length;
        } else {
            merged.push_back(seg);
        }
    }
    free_list_ = std::move(merged);
}

uint32_t VjAramDmaEngine::ar_alloc(uint32_t size_bytes) {
    if (size_bytes == 0u) {
        return 0u;
    }
    const uint32_t aligned = align_up_32(size_bytes);
    if (aligned > (kAramTotalBytes - kAramOsReservedBytes)) {
        return 0u;
    }

    for (auto it = free_list_.begin(); it != free_list_.end(); ++it) {
        if (it->length >= aligned) {
            const uint32_t addr = it->offset;
            if (it->length == aligned) {
                free_list_.erase(it);
            } else {
                it->offset += aligned;
                it->length -= aligned;
            }
            alloc_map_[addr] = aligned;
            allocated_bytes_ += aligned;
            return addr;
        }
    }
    return 0u;
}

uint32_t VjAramDmaEngine::ar_free(uint32_t aram_addr) {
    const auto it = alloc_map_.find(aram_addr);
    if (it == alloc_map_.end()) {
        return 0u;
    }
    const uint32_t freed = it->second;
    alloc_map_.erase(it);
    allocated_bytes_ -= freed;
    free_list_.push_back({ aram_addr, freed });
    coalesce_free_list();
    return freed;
}

AramAllocatorStats VjAramDmaEngine::allocator_stats() const noexcept {
    AramAllocatorStats s{};
    s.total_bytes     = kAramTotalBytes;
    s.reserved_bytes  = kAramOsReservedBytes;
    s.allocated_bytes = allocated_bytes_;
    s.free_bytes      = (kAramTotalBytes - kAramOsReservedBytes) - allocated_bytes_;
    s.active_blocks   = static_cast<uint32_t>(alloc_map_.size());
    s.free_segments   = static_cast<uint32_t>(free_list_.size());
    uint32_t largest  = 0u;
    for (const auto& seg : free_list_) {
        largest = std::max(largest, seg.length);
    }
    s.largest_free_block = largest;
    return s;
}

size_t VjAramDmaEngine::read_aram(uint32_t aram_addr, std::span<uint8_t> dst) const noexcept {
    if (dst.empty() || aram_addr >= kAramTotalBytes) {
        return 0u;
    }
    const size_t avail   = static_cast<size_t>(kAramTotalBytes - aram_addr);
    const size_t to_copy = std::min(dst.size(), avail);
    std::memcpy(dst.data(), aram_.data() + aram_addr, to_copy);
    if (to_copy < dst.size()) {
        std::memset(dst.data() + to_copy, 0, dst.size() - to_copy);
    }
    return to_copy;
}

size_t VjAramDmaEngine::write_aram(uint32_t aram_addr, std::span<const uint8_t> src) noexcept {
    if (src.empty() || aram_addr >= kAramTotalBytes) {
        return 0u;
    }
    const size_t avail   = static_cast<size_t>(kAramTotalBytes - aram_addr);
    const size_t to_copy = std::min(src.size(), avail);
    std::memcpy(aram_.data() + aram_addr, src.data(), to_copy);
    return to_copy;
}

size_t VjAramDmaEngine::read_adpcm_lookahead_slice(
    uint32_t aram_byte_addr,
    uint32_t byte_count,
    std::vector<uint8_t>& out_slice,
    bool looped,
    uint32_t loop_start_addr,
    uint32_t loop_end_addr
) const {
    out_slice.clear();
    if (byte_count == 0u || aram_byte_addr >= kAramTotalBytes) {
        return 0u;
    }
    out_slice.reserve(byte_count);

    const bool valid_loop = looped &&
                            (loop_end_addr > loop_start_addr) &&
                            (loop_end_addr <= kAramTotalBytes) &&
                            (aram_byte_addr >= loop_start_addr) &&
                            (aram_byte_addr < loop_end_addr);

    if (!valid_loop) {
        const size_t avail = static_cast<size_t>(kAramTotalBytes - aram_byte_addr);
        const size_t count = std::min(static_cast<size_t>(byte_count), avail);
        out_slice.assign(aram_.begin() + static_cast<std::ptrdiff_t>(aram_byte_addr),
                         aram_.begin() + static_cast<std::ptrdiff_t>(aram_byte_addr + count));
        return count;
    }

    uint32_t cursor = aram_byte_addr;
    for (uint32_t i = 0u; i < byte_count; ++i) {
        out_slice.push_back(aram_[cursor]);
        ++cursor;
        if (cursor >= loop_end_addr) {
            cursor = loop_start_addr;
        }
    }
    return out_slice.size();
}

uint64_t VjAramDmaEngine::arq_post_request(
    uint32_t owner,
    ArqDirection direction,
    ArqPriority priority,
    uint32_t mram_addr,
    uint32_t aram_addr,
    uint32_t length_bytes,
    ArqCallback cb
) {
    QueuedDma req{};
    req.request_id   = next_req_id_++;
    req.owner        = owner;
    req.direction    = direction;
    req.priority     = priority;
    req.mram_addr    = mram_addr;
    req.aram_addr    = aram_addr;
    req.total_length = length_bytes;
    req.bytes_done   = 0u;
    req.callback     = std::move(cb);

    if (priority == ArqPriority::High) {
        ++arq_stats_.posted_high;
        high_queue_.push_back(std::move(req));
    } else {
        ++arq_stats_.posted_low;
        low_queue_.push_back(std::move(req));
    }
    return req.request_id;
}

bool VjAramDmaEngine::execute_dma_step(std::deque<QueuedDma>& q) {
    if (q.empty()) {
        return false;
    }
    QueuedDma& front = q.front();

    const bool bad_align = ((front.mram_addr % kAramDmaAlignBytes) != 0u) ||
                           ((front.aram_addr % kAramDmaAlignBytes) != 0u) ||
                           ((front.total_length % kAramDmaAlignBytes) != 0u);
    const bool bad_bounds = (front.total_length == 0u) ||
                            (front.aram_addr >= kAramTotalBytes) ||
                            (front.total_length > (kAramTotalBytes - front.aram_addr));

    if (bad_align || bad_bounds) {
        front.failed = true;
    } else {
        const uint32_t rem  = front.total_length - front.bytes_done;
        const uint32_t step = std::min(rem, chunk_size_);
        const uint32_t m_off = front.mram_addr + front.bytes_done;
        const uint32_t a_off = front.aram_addr + front.bytes_done;

        std::vector<uint8_t> bounce(step, 0u);
        if (front.direction == ArqDirection::MramToAram) {
            if (!mram_reader_ || !mram_reader_(m_off, bounce)) {
                front.failed = true;
            } else {
                write_aram(a_off, bounce);
                front.bytes_done += step;
                arq_stats_.bytes_mram_to_aram += step;
            }
        } else {
            read_aram(a_off, bounce);
            if (!mram_writer_ || !mram_writer_(m_off, bounce)) {
                front.failed = true;
            } else {
                front.bytes_done += step;
                arq_stats_.bytes_aram_to_mram += step;
            }
        }
    }

    if (front.failed || front.bytes_done >= front.total_length) {
        QueuedDma done = std::move(front);
        q.pop_front();

        ArqRequestResult res{};
        res.request_id        = done.request_id;
        res.owner             = done.owner;
        res.direction         = done.direction;
        res.priority          = done.priority;
        res.mram_addr         = done.mram_addr;
        res.aram_addr         = done.aram_addr;
        res.bytes_transferred = done.bytes_done;
        res.succeeded         = !done.failed;

        if (done.failed) {
            ++arq_stats_.failed_transfers;
        } else if (done.priority == ArqPriority::High) {
            ++arq_stats_.completed_high;
        } else {
            ++arq_stats_.completed_low;
        }

        if (done.callback) {
            done.callback(res);
        }
    }
    return true;
}

bool VjAramDmaEngine::arq_process_one_chunk() {
    if (!high_queue_.empty()) {
        return execute_dma_step(high_queue_);
    }
    if (!low_queue_.empty()) {
        return execute_dma_step(low_queue_);
    }
    return false;
}

uint32_t VjAramDmaEngine::arq_flush_all() {
    const uint64_t before = arq_stats_.completed_high + arq_stats_.completed_low + arq_stats_.failed_transfers;
    while (arq_process_one_chunk()) {
    }
    const uint64_t after = arq_stats_.completed_high + arq_stats_.completed_low + arq_stats_.failed_transfers;
    return static_cast<uint32_t>(after - before);
}

} // namespace vj::runtime
