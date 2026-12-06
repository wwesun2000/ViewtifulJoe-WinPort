#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin DVD Priority Request Queue &
// AI Audio-Stream Ring Buffer Prefetch Scheduler
// Standalone C++20; uses distinct DvdSched* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "runtime/vj_dvd_fst_vfs.hpp"

namespace vj::runtime {

inline constexpr uint8_t kDvdSchedMaxPriority = 3u; // 0 = highest, 3 = lowest

enum class DvdSchedStatus : uint8_t {
    Queued = 0u,
    Completed,
    Canceled,
    IoError
};

struct DvdSchedCompletion {
    uint64_t request_id = 0ull;
    uint8_t priority = 2u;
    uint32_t disc_offset = 0u;
    uint32_t bytes_transferred = 0u;
    DvdSchedStatus status = DvdSchedStatus::Completed;
    std::vector<uint8_t> payload;
};

using DvdSchedCallback = std::function<void(const DvdSchedCompletion&)>;
using DvdSchedBackingReadFn = std::function<bool(uint32_t disc_offset, uint32_t length, std::vector<uint8_t>& out_data)>;

struct DvdSchedRequest {
    uint64_t request_id = 0ull;
    uint8_t priority = 2u;
    uint32_t disc_offset = 0u;
    uint32_t length = 0u;
    DvdSchedCallback callback;
};

struct DvdSchedStreamState {
    bool active = false;
    bool loop = false;
    uint32_t start_offset = 0u;
    uint32_t total_length = 0u;
    uint32_t read_cursor = 0u;
    uint32_t chunk_size = 4096u;
    size_t ring_capacity = 16384u;
    size_t ring_read_pos = 0u;
    size_t ring_write_pos = 0u;
    size_t ring_buffered = 0u;
    uint64_t total_prefetched = 0ull;
    uint64_t total_consumed = 0ull;
    uint64_t underrun_count = 0ull;
};

struct DvdSchedStats {
    uint64_t submitted = 0ull;
    uint64_t completed = 0ull;
    uint64_t canceled = 0ull;
    uint64_t io_errors = 0ull;
    uint64_t callbacks_flushed = 0ull;
    size_t pending_requests = 0u;
    size_t pending_callbacks = 0u;
};

class VjDvdStreamScheduler {
public:
    explicit VjDvdStreamScheduler(size_t stream_ring_capacity = 16384u);

    void reset();
    void set_backing_reader(DvdSchedBackingReadFn reader) { reader_ = std::move(reader); }

    // ---- Prioritized Async Read Queue (prio 0..3) ----
    [[nodiscard]] uint64_t enqueue_read(
        uint32_t disc_offset,
        uint32_t length,
        uint8_t priority,
        DvdSchedCallback cb
    );

    bool cancel_request(uint64_t request_id);
    size_t cancel_all_requests();

    // Pumps highest-priority queued request(s) and queues their callbacks.
    bool pump_next();
    size_t pump_all();

    // Flushes ready callbacks in deterministic completion order.
    size_t flush_callbacks();

    // ---- AI Audio-Stream Ring Buffer (DVDPrepareStreamAsync / DVDCancelStream) ----
    bool prepare_stream_async(
        uint32_t start_offset,
        uint32_t total_length,
        uint32_t chunk_size,
        bool loop,
        DvdSchedCallback ready_cb = nullptr
    );
    size_t prefetch_stream_chunk();
    size_t consume_stream_bytes(uint8_t* dst, size_t count);
    void cancel_stream(DvdSchedCallback cancel_cb = nullptr);

    [[nodiscard]] const DvdSchedStreamState& stream_state() const noexcept { return stream_; }
    [[nodiscard]] DvdSchedStats stats() const noexcept;

private:
    size_t ring_free_space() const noexcept { return stream_.ring_capacity - stream_.ring_buffered; }
    void ring_push(const uint8_t* src, size_t len) noexcept;

    DvdSchedBackingReadFn reader_{};
    uint64_t next_request_id_ = 1ull;

    std::vector<DvdSchedRequest> queue_;
    std::vector<std::pair<DvdSchedCompletion, DvdSchedCallback>> ready_callbacks_;

    DvdSchedStreamState stream_{};
    std::vector<uint8_t> ring_buf_;

    uint64_t submitted_ = 0ull;
    uint64_t completed_ = 0ull;
    uint64_t canceled_ = 0ull;
    uint64_t io_errors_ = 0ull;
    uint64_t callbacks_flushed_ = 0ull;
};

} // namespace vj::runtime
