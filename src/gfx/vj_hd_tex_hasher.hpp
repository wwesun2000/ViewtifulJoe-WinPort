#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin TPL/CMPR/CI8/RGBA8 Texture
// Canonical Hasher & Frame-Budgeted Async VRAM Upload Queue
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct HdTexHash* identifiers to coexist cleanly with
// vj_hd_texture_pack.hpp, vj_gc_texture.hpp, and vj_hd_assets_bridge.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <deque>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace vj::gfx {

inline constexpr size_t kHdTexHashMaxGpuCachedTextures = 2048u;

enum class HdTexHashFormat : uint8_t {
    I4     = 0x00u,
    I8     = 0x01u,
    IA4    = 0x02u,
    IA8    = 0x03u,
    RGB565 = 0x04u,
    RGB5A3 = 0x05u,
    RGBA8  = 0x06u,
    C4     = 0x08u,
    C8     = 0x09u,
    C14X2  = 0x0Au,
    CMPR   = 0x0Eu
};

struct HdTexHashKey {
    uint16_t        width      = 0u;
    uint16_t        height     = 0u;
    HdTexHashFormat format     = HdTexHashFormat::RGBA8;
    uint64_t        tex_hash   = 0ull;
    uint64_t        tlut_hash  = 0ull;
    bool            is_paletted = false;
    std::string     dolphin_id{}; // tex1_<w>x<h>_<hash>[_<tlut>]_<fmt>
};

struct HdTexHashUploadRequest {
    HdTexHashKey         key{};
    uint32_t             byte_size = 0u;
    uint8_t              priority  = 0u;
};

struct HdTexHashQueueStats {
    size_t   max_cached_textures = kHdTexHashMaxGpuCachedTextures;
    size_t   cached_textures     = 0u;
    size_t   pending_uploads     = 0u;
    uint64_t completed_uploads   = 0ull;
    uint64_t bytes_uploaded      = 0ull;
    uint64_t cache_evictions     = 0ull;
};

class VjHdTexHasher {
public:
    explicit VjHdTexHasher(size_t max_cached = kHdTexHashMaxGpuCachedTextures) noexcept;

    void reset(size_t max_cached = kHdTexHashMaxGpuCachedTextures);

    // Exact Dolphin GameCube tiled texture byte-size estimator for all 11 GC formats.
    [[nodiscard]] static bool is_paletted_format(HdTexHashFormat fmt) noexcept;
    [[nodiscard]] static uint32_t estimate_gc_texture_bytes(
        uint16_t width,
        uint16_t height,
        HdTexHashFormat fmt
    ) noexcept;

    // Canonical 64-bit FNV-1a hash & Dolphin-compatible identifier formatter.
    [[nodiscard]] static uint64_t hash_bytes_fnv1a64(std::span<const uint8_t> bytes) noexcept;
    [[nodiscard]] static HdTexHashKey compute_texture_key(
        uint16_t width,
        uint16_t height,
        HdTexHashFormat fmt,
        std::span<const uint8_t> texel_bytes,
        std::span<const uint8_t> tlut_bytes = {}
    );

    // Frame-budgeted async VRAM upload queue (deduplicates already cached/queued keys).
    bool enqueue_upload(const HdTexHashKey& key, uint32_t byte_size, uint8_t priority = 0u);
    uint32_t process_frame_budget(uint32_t max_uploads_per_frame, uint32_t max_bytes_per_frame);

    [[nodiscard]] bool is_cached(const std::string& dolphin_id) const noexcept;
    [[nodiscard]] HdTexHashQueueStats stats() const noexcept;

private:
    size_t                              max_cached_        = kHdTexHashMaxGpuCachedTextures;
    std::deque<HdTexHashUploadRequest>  pending_queue_{};
    std::unordered_set<std::string>     queued_ids_{};
    std::deque<std::string>             cached_fifo_{};
    std::unordered_set<std::string>     cached_set_{};
    uint64_t                            completed_uploads_ = 0ull;
    uint64_t                            bytes_uploaded_    = 0ull;
    uint64_t                            cache_evictions_   = 0ull;
};

} // namespace vj::gfx
