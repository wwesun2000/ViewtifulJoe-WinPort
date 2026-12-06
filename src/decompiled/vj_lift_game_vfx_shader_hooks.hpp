#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Lifted GVFJ08 VFX Pass0/1/2 Bitmask & Film-Reel
// Mask Setup Hooks (0x801AA990, 0x801AAA30, 0x801AAAD0, 0x801AACE8)
// Reads/writes g_sys+0xAB8 (vfx_active_bitmask) and outputs clean film-reel,
// Zoom, Slow, Mach Speed render hints with 16:9/21:9 sprocket clamp & Burnout
// reset parity.
// Standalone C++20 (/W4 clean), zero <windows.h>, zero fabricated addresses.
// ============================================================================

#include <array>
#include <cstdint>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "decompiled/vj_decomp_vfx_combat_sim.hpp"
#include "gfx/vj_vfx_film_overlay.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace vfx_shader_anchors {

// Verified .text entry-point hooks (re_anchors_batch01.json & vj_text_symbols.json)
inline constexpr uint32_t kFnVfxPass0Dispatcher     = 0x801AA990u;
inline constexpr uint32_t kFnVfxPass1Dispatcher     = 0x801AAA30u;
inline constexpr uint32_t kFnVfxPass2Dispatcher     = 0x801AAAD0u;
inline constexpr uint32_t kFnVfxOrthoSetup          = 0x801AACE8u;
inline constexpr uint32_t kFnVfxQuadEmitter         = 0x801AB2ECu;

// Verified dispatch tables & .rodata float constants
inline constexpr uint32_t kAddrPass0Table           = 0x8024BAD0u;
inline constexpr uint32_t kAddrPass1Table           = 0x8024BB38u;
inline constexpr uint32_t kAddrPass2Table           = 0x8024BBA0u;

inline constexpr uint32_t kAddrVfxOrthoTopLeft      = 0x8020DD58u; // 0.0f
inline constexpr uint32_t kAddrVfxOrthoBottom       = 0x8020DD60u; // 448.0f
inline constexpr uint32_t kAddrVfxOrthoRight        = 0x8020DD64u; // 512.0f
inline constexpr uint32_t kAddrVfxOrthoZFar         = 0x8020DD68u; // -100.0f
inline constexpr uint32_t kAddrVfxZoomRotScale      = 0x8020DE68u; // 1.01f
inline constexpr uint32_t kAddrVfxFilmQuadHeight    = 0x8020DED8u; // 448.0f
inline constexpr uint32_t kAddrVfxFilmQuadWidth     = 0x8020DEDCu; // 512.0f

inline constexpr float    kDefaultVfxQuadW          = 512.0f;
inline constexpr float    kDefaultVfxQuadH          = 448.0f;
inline constexpr float    kDefaultVfxZFar           = -100.0f;
inline constexpr float    kDefaultZoomRotScale      = 1.01f;

} // namespace vfx_shader_anchors

struct LiftVfxShaderConfig {
    vj::gfx::VfxAspectMode aspect_mode         = vj::gfx::VfxAspectMode::Ratio16x9;
    float                  custom_aspect       = vj::gfx::kBaseAspect16x9;
    float                  min_sprocket_band   = 0.06f;
    float                  max_sprocket_band   = 0.14f;
    float                  base_sprocket_uv_x  = 8.0f;
};

struct LiftVfxRenderHints {
    uint32_t             raw_gsys_bitmask       = 0u;
    uint32_t             gfx_vfx_bits           = vj::gfx::kVfxBitNone;
    bool                 slow_active            = false;
    bool                 mach_active            = false;
    bool                 zoom_active            = false;
    bool                 film_frame_active      = false;
    bool                 burned_out_cleared     = false;

    float                active_aspect          = vj::gfx::kBaseAspect16x9;
    float                sepia_weight           = 0.0f;
    float                film_grain_amount      = 0.0f;
    float                warm_afterimage_weight = 0.0f;
    float                speedline_density      = 0.0f;
    float                vignette_strength      = 0.0f;
    float                zoom_rot_scale         = 1.0f;
    float                spotlight_radius_x     = 0.0f;
    float                spotlight_radius_y     = 0.0f;

    float                sprocket_band_height   = 0.0f;
    float                sprocket_uv_repeat_x   = 8.0f;
    float                sprocket_scroll_u      = 0.0f;
    float                ndc_cover_left         = -1.0f;
    float                ndc_cover_right        = 1.0f;
    bool                 covers_full_ndc_width  = true;

    std::array<float, 4> primary_tint_rgba{ 1.0f, 1.0f, 1.0f, 0.0f };
    uint32_t             frame_counter          = 0u;
};

struct LiftVfxShaderStats {
    uint64_t pass0_calls       = 0ull;
    uint64_t pass1_calls       = 0ull;
    uint64_t pass2_calls       = 0ull;
    uint64_t ortho_setup_calls = 0ull;
    uint64_t burnout_resets    = 0ull;
};

class VjLiftGameVfxShaderHooks {
public:
    explicit VjLiftGameVfxShaderHooks(
        const LiftVfxShaderConfig& cfg = LiftVfxShaderConfig{}
    ) noexcept;

    void configure(const LiftVfxShaderConfig& cfg) noexcept;
    void set_aspect_mode(vj::gfx::VfxAspectMode mode, float custom_aspect = vj::gfx::kBaseAspect16x9) noexcept;
    void reset_stats() noexcept;

    [[nodiscard]] const LiftVfxShaderConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] float target_aspect() const noexcept;

    // Translates between decompiled g_sys+0xAB8 bitmask (kVfxMask*) and vj::gfx::kVfxBit*.
    [[nodiscard]] static uint32_t normalize_to_gfx_bits(uint32_t gsys_bitmask) noexcept;
    [[nodiscard]] static uint32_t combine_gsys_bitmask(bool slow, bool mach, bool zoom, bool film_frame) noexcept;

    // Seeds verified VFX .rodata float constants in MEM1.
    bool seed_verified_rodata_constants(vj::runtime::Memory& mem);

    // Syncs CombatFrameResult into g_sys+0xAB8; triggers burnout reset if burned_out is true.
    bool sync_from_combat_frame(vj::runtime::Memory& mem, const CombatFrameResult& frame);

    // Clears g_sys+0xAB8 and resets all render hints to neutral upon VFX Burnout.
    bool apply_burnout_reset(vj::runtime::Memory& mem);

    // Lifted hook 0x801AA990 (Pass 0): reads g_sys+0xAB8, sets Slow sepia & film-reel base hints.
    bool lift_vfx_pass0(vj::runtime::Memory& mem, uint32_t frame_counter = 0u);

    // Lifted hook 0x801AAA30 (Pass 1): sets Mach Speed afterimage/speedlines & Zoom spotlight/rot hints.
    bool lift_vfx_pass1(vj::runtime::Memory& mem, uint32_t frame_counter = 0u);

    // Lifted hook 0x801AAAD0 (Pass 2): finalizes 4:3/16:9/21:9 sprocket clamp & fullscreen tint hints.
    bool lift_vfx_pass2(vj::runtime::Memory& mem, uint32_t frame_counter = 0u);

    // Lifted hook 0x801AACE8: builds fullscreen VFX ortho BeMtx44 (writes to out_mtx_va if non-zero).
    bool lift_vfx_ortho_setup(vj::runtime::Memory& mem, uint32_t out_mtx_va = 0u);

    // Registers verified .text hooks (0x801AA990, 0x801AAA30, 0x801AAAD0, 0x801AACE8).
    [[nodiscard]] bool register_hooks(DecompDispatchRegistry& registry, bool allow_override = false);

    [[nodiscard]] const LiftVfxRenderHints& hints() const noexcept { return hints_; }
    [[nodiscard]] const BeMtx44& last_vfx_ortho_mtx() const noexcept { return last_vfx_ortho_; }
    [[nodiscard]] const LiftVfxShaderStats& stats() const noexcept { return stats_; }

private:
    [[nodiscard]] uint32_t read_gsys_bitmask(vj::runtime::Memory& mem) const noexcept;
    void decode_bitmask_flags(uint32_t raw_mask) noexcept;

    LiftVfxShaderConfig cfg_{};
    LiftVfxRenderHints  hints_{};
    BeMtx44             last_vfx_ortho_{};
    LiftVfxShaderStats  stats_{};
};

// Context passed as void* user_ctx to DecompDispatchRegistry::dispatch()
struct LiftVfxDispatchCtx {
    VjLiftGameVfxShaderHooks* lifter = nullptr;
    vj::runtime::Memory*      memory = nullptr;
};

} // namespace vj::decompiled
