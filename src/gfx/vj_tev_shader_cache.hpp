#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room 16-Stage TEV Pipeline Key 64-Bit Hasher,
// Bounded LRU Shader Cache & Disk Pre-Warming Manifest
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct TevCache* identifiers to coexist cleanly with
// vj_gx_tev_hlsl_gen.hpp and vj_gx_types.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj::gfx {

inline constexpr uint8_t kTevCacheMaxStages = 16u;

struct TevCacheStageDesc {
    uint8_t color_in_a = 0u;
    uint8_t color_in_b = 0u;
    uint8_t color_in_c = 0u;
    uint8_t color_in_d = 0u;
    uint8_t color_op   = 0u;
    uint8_t alpha_in_a = 0u;
    uint8_t alpha_in_b = 0u;
    uint8_t alpha_in_c = 0u;
    uint8_t alpha_in_d = 0u;
    uint8_t alpha_op   = 0u;
    uint8_t tex_map    = 0xFFu;
    uint8_t tex_coord  = 0xFFu;
    bool    clamp_out  = true;
};

struct TevCachePipelineKey {
    uint8_t                                        num_stages      = 1u;
    uint8_t                                        vtx_format_mask = 0u;
    uint8_t                                        alpha_comp_op   = 0u;
    uint8_t                                        blend_mode      = 0u;
    uint8_t                                        fog_mode        = 0u;
    std::array<TevCacheStageDesc, kTevCacheMaxStages> stages{};
};

struct TevCacheEntry {
    uint64_t            key_hash       = 0ull;
    TevCachePipelineKey key{};
    std::string         hlsl_source{};
    uint64_t            hit_count      = 0ull;
    bool                prewarmed      = false;
};

struct VjTevShaderCacheStats {
    size_t   capacity         = 256u;
    size_t   current_entries  = 0u;
    uint64_t total_lookups    = 0ull;
    uint64_t cache_hits       = 0ull;
    uint64_t cache_misses     = 0ull;
    uint64_t evictions        = 0ull;
    uint64_t prewarmed_loaded = 0ull;
    double   hit_ratio        = 0.0;
};

class VjTevShaderCache {
public:
    explicit VjTevShaderCache(size_t max_entries = 256u) noexcept;

    void reset(size_t max_entries = 256u);

    // Canonical 64-bit FNV-1a pipeline state hash (only hashes active stages [0..num_stages-1]).
    [[nodiscard]] static uint64_t compute_key_hash(const TevCachePipelineKey& key) noexcept;

    // Synthesizes a clean HLSL pixel-shader body (zero reserved keywords pass/in/out/sample).
    [[nodiscard]] static std::string synthesize_hlsl_stub(const TevCachePipelineKey& key, uint64_t hash);

    // Lookup or compile-and-insert entry; promotes accessed entry to MRU front.
    const TevCacheEntry& get_or_compile(const TevCachePipelineKey& key, bool* out_was_hit = nullptr);
    [[nodiscard]] bool contains_hash(uint64_t key_hash) const noexcept;

    // Disk binary manifest persistence for stutter-free startup pre-warming.
    bool save_manifest(const std::filesystem::path& manifest_path) const;
    size_t prewarm_from_manifest(const std::filesystem::path& manifest_path);

    [[nodiscard]] VjTevShaderCacheStats stats() const noexcept;
    [[nodiscard]] std::vector<uint64_t> lru_order_mru_to_lru() const;

private:
    using LruList = std::list<TevCacheEntry>;

    void insert_mru(TevCacheEntry entry);

    size_t                                            capacity_         = 256u;
    LruList                                           lru_list_{};
    std::unordered_map<uint64_t, LruList::iterator>   index_{};
    uint64_t                                          total_lookups_    = 0ull;
    uint64_t                                          cache_hits_       = 0ull;
    uint64_t                                          cache_misses_     = 0ull;
    uint64_t                                          evictions_        = 0ull;
    uint64_t                                          prewarmed_loaded_ = 0ull;
};

} // namespace vj::gfx
