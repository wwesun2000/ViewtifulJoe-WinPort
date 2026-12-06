#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

inline constexpr uint32_t kAramTotalBytes       = 16u * 1024u * 1024u; // 16 MiB GameCube ARAM
inline constexpr uint32_t kAramOsReservedBytes  = 0x4000u;             // 16 KiB OS/DSP reserved base
inline constexpr uint32_t kAramDmaAlignBytes    = 32u;
inline constexpr uint32_t kArqDefaultChunkBytes = 4096u;

enum class ArqDirection : uint8_t {
    MramToAram = 0u,
    AramToMram = 1u
};

enum class ArqPriority : uint8_t {
    Low  = 0u,
    High = 1u
};

struct ArqRequestResult {
    uint64_t     request_id        = 0u;
    uint32_t     owner             = 0u;
    ArqDirection direction         = ArqDirection::MramToAram;
    ArqPriority  priority          = ArqPriority::Low;
    uint32_t     mram_addr         = 0u;
    uint32_t     aram_addr         = 0u;
    uint32_t     bytes_transferred = 0u;
    bool         succeeded         = false;
};

using ArqCallback = std::function<void(const ArqRequestResult&)>;
using MramReadFn  = std::function<bool(uint32_t mram_addr, std::span<uint8_t> dst)>;
using MramWriteFn = std::function<bool(uint32_t mram_addr, std::span<const uint8_t> src)>;

struct AramAllocatorStats {
    uint32_t total_bytes        = kAramTotalBytes;
    uint32_t reserved_bytes     = kAramOsReservedBytes;
    uint32_t allocated_bytes    = 0u;
    uint32_t free_bytes         = kAramTotalBytes - kAramOsReservedBytes;
    uint32_t active_blocks      = 0u;
    uint32_t free_segments      = 1u;
    uint32_t largest_free_block = kAramTotalBytes - kAramOsReservedBytes;
};

struct ArqStats {
    uint64_t posted_high        = 0u;
    uint64_t posted_low         = 0u;
    uint64_t completed_high     = 0u;
    uint64_t completed_low      = 0u;
    uint64_t failed_transfers   = 0u;
    uint64_t bytes_mram_to_aram = 0u;
    uint64_t bytes_aram_to_mram = 0u;
};

class VjAramDmaEngine {
public:
    VjAramDmaEngine();

    void reset();
    void set_mram_callbacks(MramReadFn reader, MramWriteFn writer);
    void set_chunk_size(uint32_t chunk_bytes) noexcept;
    [[nodiscard]] uint32_t chunk_size() const noexcept { return chunk_size_; }

    // 16 MiB ARAM heap allocator (32-byte aligned, coalescing free-list)
    [[nodiscard]] uint32_t ar_alloc(uint32_t size_bytes);
    uint32_t ar_free(uint32_t aram_addr);
    [[nodiscard]] AramAllocatorStats allocator_stats() const noexcept;

    // Bounds-clamped direct ARAM memory access
    size_t read_aram(uint32_t aram_addr, std::span<uint8_t> dst) const noexcept;
    size_t write_aram(uint32_t aram_addr, std::span<const uint8_t> src) noexcept;

    // DSP-ADPCM lookahead slice reader with optional loop wraparound & OOB clamping
    size_t read_adpcm_lookahead_slice(
        uint32_t aram_byte_addr,
        uint32_t byte_count,
        std::vector<uint8_t>& out_slice,
        bool looped = false,
        uint32_t loop_start_addr = 0u,
        uint32_t loop_end_addr = 0u
    ) const;

    // ARQPostRequest high/low priority asynchronous DMA queue
    uint64_t arq_post_request(
        uint32_t owner,
        ArqDirection direction,
        ArqPriority priority,
        uint32_t mram_addr,
        uint32_t aram_addr,
        uint32_t length_bytes,
        ArqCallback cb = {}
    );

    // Executes one chunk (up to chunk_size_) of the highest-priority queued DMA request.
    // Returns true if work was performed.
    bool arq_process_one_chunk();

    // Drains all queued DMA requests in priority order; returns number of completed requests.
    uint32_t arq_flush_all();

    [[nodiscard]] size_t pending_high_count() const noexcept { return high_queue_.size(); }
    [[nodiscard]] size_t pending_low_count() const noexcept { return low_queue_.size(); }
    [[nodiscard]] const ArqStats& arq_stats() const noexcept { return arq_stats_; }

private:
    struct FreeSegment {
        uint32_t offset = 0u;
        uint32_t length = 0u;
    };

    struct QueuedDma {
        uint64_t     request_id    = 0u;
        uint32_t     owner         = 0u;
        ArqDirection direction     = ArqDirection::MramToAram;
        ArqPriority  priority      = ArqPriority::Low;
        uint32_t     mram_addr     = 0u;
        uint32_t     aram_addr     = 0u;
        uint32_t     total_length  = 0u;
        uint32_t     bytes_done    = 0u;
        bool         failed        = false;
        ArqCallback  callback{};
    };

    static uint32_t align_up_32(uint32_t v) noexcept;
    void coalesce_free_list();
    bool execute_dma_step(std::deque<QueuedDma>& q);

    std::vector<uint8_t>                   aram_{};
    std::vector<FreeSegment>               free_list_{};
    std::unordered_map<uint32_t, uint32_t> alloc_map_{};
    uint32_t                               allocated_bytes_ = 0u;

    MramReadFn                             mram_reader_{};
    MramWriteFn                            mram_writer_{};
    uint32_t                               chunk_size_      = kArqDefaultChunkBytes;
    uint64_t                               next_req_id_     = 1u;
    std::deque<QueuedDma>                  high_queue_{};
    std::deque<QueuedDma>                  low_queue_{};
    ArqStats                               arq_stats_{};
};

} // namespace vj::runtime
