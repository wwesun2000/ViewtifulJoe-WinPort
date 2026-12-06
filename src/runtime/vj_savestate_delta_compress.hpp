#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Differential XOR+RLE Dirty-Page
// Savestate Snapshot & Deterministic Rewind Engine
// Standalone C++20; uses distinct SvDelta* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr size_t kSvDeltaPageSize = 4096u;

struct SvDeltaPagePatch {
    uint32_t page_index = 0u;
    std::vector<uint8_t> xor_rle_bytes;
};

struct SvDeltaFrameSnapshot {
    uint64_t frame_index = 0ull;
    uint32_t dirty_pages = 0u;
    size_t raw_dirty_bytes = 0u;
    size_t compressed_bytes = 0u;
    std::vector<SvDeltaPagePatch> patches;
};

struct SvDeltaStats {
    size_t region_bytes = 0u;
    size_t page_count = 0u;
    size_t snapshot_count = 0u;
    size_t total_compressed_bytes = 0u;
    double avg_compression_ratio = 1.0; // compressed / full_region
};

class VjSavestateDeltaCompress {
public:
    explicit VjSavestateDeltaCompress(size_t region_bytes = 0u);

    void reset(size_t region_bytes);

    // ---- Low-Level Self-Inverse XOR + Zero-Run RLE Codec ----
    [[nodiscard]] static std::vector<uint8_t> encode_xor_rle(
        std::span<const uint8_t> prev,
        std::span<const uint8_t> curr
    );

    [[nodiscard]] static bool apply_xor_rle_inplace(
        std::span<uint8_t> target,
        std::span<const uint8_t> xor_rle
    ) noexcept;

    // ---- Dirty-Page Tracking ----
    void mark_dirty_range(size_t offset, size_t len) noexcept;
    void mark_all_dirty() noexcept;
    void clear_dirty_flags() noexcept;
    [[nodiscard]] size_t dirty_page_count() const noexcept;

    // ---- Keyframe + Incremental Delta Capture & Instant Rewind ----
    bool capture_keyframe(uint64_t frame_index, std::span<const uint8_t> full_mem);
    bool capture_delta(uint64_t frame_index, std::span<const uint8_t> curr_mem, bool scan_all_pages = false);

    // Rewinds `live_mem` backward by 1 captured delta snapshot (pops top delta).
    bool rewind_one_step(std::span<uint8_t> live_mem, uint64_t* out_restored_frame = nullptr);

    // Rewinds `live_mem` all the way back to the target_frame (must match a captured frame or keyframe).
    bool rewind_to_frame(uint64_t target_frame, std::span<uint8_t> live_mem);

    [[nodiscard]] uint64_t current_frame() const noexcept { return current_frame_; }
    [[nodiscard]] uint64_t keyframe_index() const noexcept { return keyframe_index_; }
    [[nodiscard]] const std::vector<SvDeltaFrameSnapshot>& history() const noexcept { return history_; }
    [[nodiscard]] SvDeltaStats stats() const noexcept;

private:
    size_t region_bytes_ = 0u;
    size_t page_count_ = 0u;
    uint64_t keyframe_index_ = 0ull;
    uint64_t current_frame_ = 0ull;
    bool has_keyframe_ = false;

    std::vector<uint8_t> shadow_mem_; // latest captured memory image
    std::vector<uint8_t> dirty_pages_;
    std::vector<SvDeltaFrameSnapshot> history_;
};

} // namespace vj::runtime
