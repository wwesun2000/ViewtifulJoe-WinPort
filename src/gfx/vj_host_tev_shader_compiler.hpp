#pragma once

// ============================================================================
// Viewtiful Joe WinPort -- Host 16-Stage GX TEV + Indirect Bump + AlphaCompare
// + Fog Parity Shader Compiler (HLSL PS_5_0 <-> Vulkan GLSL 450)
// Backed by VjTevShaderCache LRU deduplication.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include "gfx/vj_gx_efb_fog_state.hpp"
#include "gfx/vj_gx_indirect_tex_pass.hpp"
#include "gfx/vj_gx_types.hpp"
#include "gfx/vj_tev_shader_cache.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vj::gfx {

enum class HostTevCelMode : uint8_t {
    Off                = 0u,
    ToonRamp3Band      = 1u,
    BackfaceInkOutline = 2u,
    VfxFilmTint        = 3u
};

struct HostTevShaderDesc {
    TevCachePipelineKey                                tev_key{};
    EfbFogAlphaCompareState                            alpha_compare{};
    EfbFogParams                                       fog{};
    std::array<IndTexTevBinding, kIndTexTevStages>     indirect_bindings{};
    std::array<IndTexOrderEntry, kIndTexStageCount>    indirect_orders{};
    HostTevCelMode                                     cel_mode = HostTevCelMode::Off;
};

struct HostTevCompiledProgram {
    uint64_t    descriptor_hash   = 0ull;
    uint64_t    backing_cache_key = 0ull;
    std::string entry_point       = "ps_main";
    std::string hlsl_profile      = "ps_5_0";
    std::string hlsl_source{};
    std::string glsl_source{};
    uint8_t     active_tev_stages = 0u;
    uint8_t     active_ind_stages = 0u;
    uint8_t     texture_slot_mask = 0u;
    bool        has_alpha_compare = false;
    bool        has_fog           = false;
    bool        from_cache        = false;
};

struct HostTevCompilerStats {
    size_t   capacity         = 256u;
    size_t   current_entries  = 0u;
    uint64_t total_compiles   = 0ull;
    uint64_t cache_hits       = 0ull;
    uint64_t cache_misses     = 0ull;
    uint64_t evictions        = 0ull;
    uint64_t prewarmed_loaded = 0ull;
    double   hit_ratio        = 0.0;
};

class VjHostTevShaderCompiler {
public:
    explicit VjHostTevShaderCompiler(size_t max_cache_entries = 256u) noexcept;

    void reset(size_t max_cache_entries = 256u);

    // Deterministic 64-bit FNV-1a hash covering active TEV stages, indirect bindings,
    // alpha compare state, fog mode/parameters, and Clover cel mode.
    [[nodiscard]] static uint64_t compute_descriptor_hash(const HostTevShaderDesc& desc) noexcept;

    // Canonical Viewtiful Joe shader presets for cel shading, water refraction, and Fire Leo heat haze.
    [[nodiscard]] static HostTevShaderDesc build_cel_toon_preset(uint8_t num_stages = 3u) noexcept;
    [[nodiscard]] static HostTevShaderDesc build_undersea_water_preset() noexcept;
    [[nodiscard]] static HostTevShaderDesc build_fire_leo_heat_preset() noexcept;

    // Translates a runtime GXDrawBatch + optional indirect & EFB fog state into a compiler descriptor.
    [[nodiscard]] static HostTevShaderDesc from_gx_draw_batch(
        const vj::GXDrawBatch& batch,
        const VjGxIndirectTexPass* ind_pass = nullptr,
        const VjGxEfbFogState* efb_fog = nullptr
    ) noexcept;

    // Scans HLSL source for forbidden lowercase keywords (pass, in, out, sample).
    [[nodiscard]] static bool find_forbidden_hlsl_keyword(
        std::string_view hlsl_src,
        std::string& found_token
    );

    // Compiles or retrieves a cached parity HLSL + GLSL program backed by VjTevShaderCache.
    const HostTevCompiledProgram& compile(
        const HostTevShaderDesc& desc,
        bool* was_cache_hit = nullptr
    );

    [[nodiscard]] bool contains_hash(uint64_t descriptor_hash) const noexcept;
    [[nodiscard]] std::vector<uint64_t> lru_order_mru_to_lru() const;

    bool save_cache_manifest(const std::filesystem::path& manifest_path) const;
    size_t prewarm_cache_manifest(const std::filesystem::path& manifest_path);

    [[nodiscard]] HostTevCompilerStats stats() const noexcept;
    [[nodiscard]] const VjTevShaderCache& backing_cache() const noexcept { return tev_cache_; }

private:
    struct LruProgramNode {
        uint64_t               descriptor_hash = 0ull;
        HostTevCompiledProgram program{};
    };

    static std::string generate_hlsl_ps50(
        const HostTevShaderDesc& desc,
        uint64_t desc_hash,
        uint8_t active_stages,
        uint8_t active_ind_count,
        uint8_t tex_mask,
        bool has_alpha_cmp,
        bool has_fog
    );

    static std::string generate_glsl_vk450(
        const HostTevShaderDesc& desc,
        uint64_t desc_hash,
        uint8_t active_stages,
        uint8_t active_ind_count,
        uint8_t tex_mask,
        bool has_alpha_cmp,
        bool has_fog
    );

    static bool is_alpha_compare_active(const EfbFogAlphaCompareState& cmp) noexcept;
    static TevCachePipelineKey make_backing_cache_key(
        const HostTevShaderDesc& desc,
        uint64_t desc_hash
    ) noexcept;

    size_t                                                              capacity_       = 256u;
    VjTevShaderCache                                                    tev_cache_{256u};
    std::list<LruProgramNode>                                           program_lru_{};
    std::unordered_map<uint64_t, std::list<LruProgramNode>::iterator>   program_index_{};
    uint64_t                                                            total_compiles_ = 0ull;
    uint64_t                                                            cache_hits_     = 0ull;
    uint64_t                                                            cache_misses_   = 0ull;
    uint64_t                                                            evictions_      = 0ull;
};

} // namespace vj::gfx
