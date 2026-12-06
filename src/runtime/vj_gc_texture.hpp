#pragma once

// ============================================================================
// Standalone Reusable GameCube GX Texture Decoder & FNV-1a Content-Hash Cache
// Supports all 11 Flipper GX texture formats:
//   I4, I8, IA4, IA8, RGB565, RGB5A3, RGBA8, CI4, CI8, CI14X2, CMPR (DXT1)
// and all 3 TLUT palette formats:
//   IA8 (0), RGB565 (1), RGB5A3 (2).
//
// Zero game-specific coupling — designed for direct Phase 5 backport to
// ngc-winport-template.
// ============================================================================

#include "vj_gx_types.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

constexpr uint16_t kGcMaxTextureDim = 1024u;

struct GcTextureDecodeRequest {
    uint16_t                 width       = 0u;
    uint16_t                 height      = 0u;
    uint32_t                 format      = GX_TF_RGBA8;
    std::span<const uint8_t> tex_bytes{};
    std::span<const uint8_t> tlut_bytes{};
    uint32_t                 tlut_format = 1u; // 0=IA8, 1=RGB565, 2=RGB5A3
};

struct GcTextureCacheStats {
    size_t   entry_count = 0u;
    size_t   capacity    = 0u;
    uint64_t hits        = 0ull;
    uint64_t misses      = 0ull;
    uint64_t evictions   = 0ull;
};

// Returns true if the Flipper GX texture format uses a TLUT palette (CI4 / CI8 / CI14X2).
[[nodiscard]] bool gc_texture_is_paletted(uint32_t format) noexcept;

// Returns maximum TLUT byte count referenced by a paletted GX format (32 / 512 / 32768), or 0 for non-paletted.
[[nodiscard]] size_t gc_texture_max_tlut_bytes(uint32_t format) noexcept;

// Computes exact tiled byte size for any of the 11 GX formats (returns 0 on invalid dims/format).
[[nodiscard]] size_t gc_texture_byte_size(uint16_t width, uint16_t height, uint32_t format) noexcept;

// Computes deterministic FNV-1a 64-bit content hash over texture metadata + tex_bytes + active tlut_bytes.
[[nodiscard]] uint64_t compute_gc_texture_content_hash(const GcTextureDecodeRequest& req) noexcept;

// Decodes a single 16-bit big-endian TLUT / pixel color in IA8 / RGB565 / RGB5A3 format into RGBA8.
void decode_gc_rgb565(uint16_t c, uint8_t out_rgba[4]) noexcept;
void decode_gc_rgb5a3(uint16_t c, uint8_t out_rgba[4]) noexcept;
void decode_gc_tlut_entry(uint16_t raw_be16, uint32_t tlut_format, uint8_t out_rgba[4]) noexcept;

// Bounds-safe decoder converting any of the 11 GameCube GX tiled texture formats to linear RGBA8.
// Safely handles non-tile-aligned dimensions (e.g. 24x24, 44x368 *mes.eff, odd widths/heights)
// and truncated/empty input spans without out-of-bounds reads.
// Returns empty vector on invalid dimensions (0 or > 1024) or unsupported format.
[[nodiscard]] std::vector<uint8_t> decode_gc_texture_rgba8(const GcTextureDecodeRequest& req);

// Lightweight FNV-1a content-hash LRU cache to avoid redundant per-frame UI/font texture decoding.
class GcTextureDecodeCache {
public:
    explicit GcTextureDecodeCache(size_t max_entries = 512u) noexcept;

    void clear() noexcept;
    void set_capacity(size_t max_entries) noexcept;

    // Returns cached linear RGBA8 pixels (decoding & inserting on cache miss).
    // Returns nullptr if decoding fails (invalid dimensions or unsupported format).
    const std::vector<uint8_t>* get_or_decode(const GcTextureDecodeRequest& req, uint64_t* out_hash = nullptr);

    [[nodiscard]] GcTextureCacheStats stats() const noexcept;

private:
    struct CacheEntry {
        std::vector<uint8_t> rgba8;
        uint64_t             last_tick = 0ull;
    };

    size_t                                   capacity_  = 512u;
    uint64_t                                 lru_tick_  = 0ull;
    uint64_t                                 hits_      = 0ull;
    uint64_t                                 misses_    = 0ull;
    uint64_t                                 evictions_ = 0ull;
    std::unordered_map<uint64_t, CacheEntry> entries_;
};

} // namespace vj::runtime
