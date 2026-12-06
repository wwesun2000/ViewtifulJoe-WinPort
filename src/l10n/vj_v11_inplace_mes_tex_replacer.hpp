#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj {

// True In-Place *mes.eff GX Texture Replacer (VjV11).
// Strict hash-only exact match: NEVER falls back to rendering "0x..." hex keys.
// Bounded LRU RGBA8 cache + unmapped candidate ring buffer for live MCP harvesting.

struct VjV11LocalizedTextureSpec {
    uint64_t content_hash = 0ull;
    std::string translated_utf8;
    uint32_t pad_x = 2u;
    uint32_t pad_y = 2u;
    uint32_t ink_outline_px = 2u;
    uint32_t fill_rgba = 0xFFFFFFFFu;
    uint32_t outline_rgba = 0x000000FFu;
};

struct VjV11UnmappedCandidate {
    uint64_t content_hash = 0ull;
    uint32_t width = 0u;
    uint32_t height = 0u;
    uint32_t gx_format = 0u;
    uint32_t seen_count = 0u;
};

struct VjV11ReplacerTelemetry {
    uint64_t cache_hits = 0ull;
    uint64_t cache_misses = 0ull;
    uint64_t spec_misses = 0ull;
    uint64_t lru_evictions = 0ull;
    uint64_t invalid_hex_key_rejections = 0ull;
    size_t current_entries = 0u;
    size_t current_bytes = 0u;
};

// Optional custom rasterizer callback: renders UTF-8 text onto transparent RGBA8 canvas (tex_w x tex_h).
using VjV11RasterizeCallback = std::function<bool(
    const VjV11LocalizedTextureSpec& spec,
    uint32_t tex_w,
    uint32_t tex_h,
    std::vector<uint8_t>& out_rgba8)>;

class VjV11InplaceMesTexReplacer {
public:
    VjV11InplaceMesTexReplacer(
        size_t max_entries = 256u,
        size_t max_bytes = 16u * 1024u * 1024u,
        size_t max_unmapped_ring = 128u);

    // Registers a localized text spec. Rejects empty text or text starting with "0x"/"sprite:0x".
    [[nodiscard]] bool has_spec(uint64_t content_hash) const { return specs_.contains(content_hash); }
    [[nodiscard]] bool register_spec(const VjV11LocalizedTextureSpec& spec);

    void set_rasterizer(VjV11RasterizeCallback cb) { rasterizer_ = std::move(cb); }

    // Strict exact-hash lookup. Returns false on miss (never fabricates "0x..." fallback pixels).
    [[nodiscard]] bool try_replace_texture(
        uint64_t content_hash,
        uint32_t tex_w,
        uint32_t tex_h,
        uint32_t gx_format,
        std::vector<uint8_t>& out_rgba8);

    void record_unmapped_candidate(uint64_t content_hash, uint32_t width, uint32_t height, uint32_t gx_format);

    [[nodiscard]] std::vector<VjV11UnmappedCandidate> snapshot_unmapped_candidates() const;
    [[nodiscard]] VjV11ReplacerTelemetry telemetry() const noexcept;
    void clear_cache() noexcept;

private:
    struct CacheKey {
        uint64_t hash = 0ull;
        uint32_t w = 0u;
        uint32_t h = 0u;
        bool operator==(const CacheKey& o) const noexcept { return hash == o.hash && w == o.w && h == o.h; }
    };
    struct CacheKeyHash {
        size_t operator()(const CacheKey& k) const noexcept {
            return static_cast<size_t>(k.hash ^ (static_cast<uint64_t>(k.w) << 32u) ^ static_cast<uint64_t>(k.h));
        }
    };
    struct CacheNode {
        CacheKey key{};
        std::vector<uint8_t> rgba8;
    };

    static bool is_forbidden_hex_fallback(const std::string& text) noexcept;
    static bool builtin_transparent_comic_rasterize(
        const VjV11LocalizedTextureSpec& spec, uint32_t tex_w, uint32_t tex_h, std::vector<uint8_t>& out_rgba8);
    void evict_if_needed(size_t incoming_bytes) noexcept;

    size_t max_entries_ = 256u;
    size_t max_bytes_ = 16u * 1024u * 1024u;
    size_t max_unmapped_ring_ = 128u;
    size_t current_bytes_ = 0u;

    std::unordered_map<uint64_t, VjV11LocalizedTextureSpec> specs_;
    std::list<CacheNode> lru_list_;
    std::unordered_map<CacheKey, std::list<CacheNode>::iterator, CacheKeyHash> lru_map_;
    std::deque<VjV11UnmappedCandidate> unmapped_ring_;

    VjV11RasterizeCallback rasterizer_;
    VjV11ReplacerTelemetry stats_{};
};

} // namespace vj
