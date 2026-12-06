#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Lifted GVFJ08 3D Perspective, Projected Light
// Perspective, 2D Ortho & Built-In Font Matrix Hooks
// Strictly lifts verified GVFJ08 Rev 0 anchors from re_anchors_batch01.json
// and re_anchors_phase4_gameplay.json.
// Standalone C++20 (/W4 clean), zero <windows.h>, zero fabricated addresses.
// ============================================================================

#include <cstdint>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_camera_director.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "decompiled/vj_decomp_gx_matrix_hooks.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace camera_widescreen_anchors {

// Verified .text entry-point hooks (all present in re_data/vj_text_symbols.json)
inline constexpr uint32_t kFnPrimary3dPerspective   = 0x80003E6Cu;
inline constexpr uint32_t kFnLightTexturePersp      = 0x801A8D68u;
inline constexpr uint32_t kFnFont2dOrthoSetup       = 0x8000BD8Cu;
inline constexpr uint32_t kFnFontGlyphExtract       = 0x8000BF7Cu;
inline constexpr uint32_t kFnFontTexAndVtxSetup     = 0x8000C1C8u;

// Verified Dolphin SDK targets
inline constexpr uint32_t kSdkCMtxPerspective       = 0x801C87D8u;
inline constexpr uint32_t kSdkCMtxLightPerspective  = 0x801C8664u;
inline constexpr uint32_t kSdkCMtxOrtho             = 0x801C88A8u;

// Verified .rodata float constants (re_anchors_batch01.json)
inline constexpr uint32_t kAddrPerspAspectMain      = 0x801F6880u; // 1.3333334f (4:3)
inline constexpr uint32_t kAddrPerspZNear           = 0x801F6884u; // 1.0f
inline constexpr uint32_t kAddrPerspZFar            = 0x801F6888u; // 100000.0f

inline constexpr uint32_t kAddrLightScaleS          = 0x8020DD10u; // 0.5f
inline constexpr uint32_t kAddrLightAspect          = 0x8020DD18u; // 1.3333334f (4:3)
inline constexpr uint32_t kAddrLightScaleT          = 0x8020DD1Cu; // -0.5f

inline constexpr uint32_t kAddrFontOrthoTopLeft     = 0x801F6D3Cu; // 0.0f
inline constexpr uint32_t kAddrFontOrthoBottom      = 0x801F6D40u; // 448.0f
inline constexpr uint32_t kAddrFontOrthoRight       = 0x801F6D44u; // 512.0f
inline constexpr uint32_t kAddrFontOrthoZFar        = 0x801F6D48u; // -100.0f
inline constexpr uint32_t kAddrFontTexMtxScale      = 0x801F6D60u; // 10.666667f (256/24)
inline constexpr uint32_t kAddrFontTexMtxScaleZ     = 0x801F6D64u; // 1.0f
inline constexpr uint32_t kAddrFontGlyphHalfAdv     = 0x8020DBD8u; // 0.5f

// Verified built-in font BSS tables
inline constexpr uint32_t kAddrProgGlyphPtrTable    = 0x8030CC38u;
inline constexpr uint32_t kAddrProgGlyphWidthTable  = 0x8030CC60u;

// Verified default values
inline constexpr float    kDefaultAspect4x3         = 4.0f / 3.0f;
inline constexpr float    kDefaultPerspZNear        = 1.0f;
inline constexpr float    kDefaultPerspZFar         = 100000.0f;
inline constexpr float    kDefaultLightScaleS       = 0.5f;
inline constexpr float    kDefaultLightScaleT       = -0.5f;
inline constexpr float    kDefaultFontLogicalW      = 512.0f;
inline constexpr float    kDefaultFontLogicalH      = 448.0f;
inline constexpr float    kDefaultFontZNear         = 0.0f;
inline constexpr float    kDefaultFontZFar          = -100.0f;
inline constexpr float    kDefaultFontTexScale      = 256.0f / 24.0f;
inline constexpr uint32_t kFontQuadWidthPx          = 12u;
inline constexpr uint32_t kFontQuadHeightPx         = 24u;
inline constexpr uint32_t kFontTexelCellPx          = 24u;
inline constexpr uint32_t kFontTexCoordFracBits     = 8u;

} // namespace camera_widescreen_anchors

struct LiftCameraWidescreenConfig {
    GxAspectPreset aspect_preset            = GxAspectPreset::Widescreen16x9;
    float          custom_aspect            = kGxAspect16x9;
    float          default_fovy_deg         = 45.0f;
    bool           enable_widescreen_3d     = true;
    bool           widen_light_perspective  = true;
    bool           center_2d_font_ortho     = true;
    float          font_logical_width       = camera_widescreen_anchors::kDefaultFontLogicalW;
    float          font_logical_height      = camera_widescreen_anchors::kDefaultFontLogicalH;
};

struct LiftFontOrthoBounds {
    float left_x   = 0.0f;
    float right_x  = camera_widescreen_anchors::kDefaultFontLogicalW;
    float top_y    = 0.0f;
    float bottom_y = camera_widescreen_anchors::kDefaultFontLogicalH;
    float z_near   = camera_widescreen_anchors::kDefaultFontZNear;
    float z_far    = camera_widescreen_anchors::kDefaultFontZFar;
    float safe_ndc_left  = -1.0f;
    float safe_ndc_right = 1.0f;
};

struct LiftFontGlyphMetrics {
    uint32_t glyph_index         = 0u;
    uint32_t glyph_ptr_va        = 0u;
    uint32_t logical_width_px    = camera_widescreen_anchors::kFontQuadWidthPx;
    uint32_t logical_height_px   = camera_widescreen_anchors::kFontQuadHeightPx;
    float    advance_x_px        = 12.0f;
    float    tex_scale_xy        = camera_widescreen_anchors::kDefaultFontTexScale;
    float    tex_scale_z         = 1.0f;
    int16_t  s16_tex_u_max       = 0;
    int16_t  s16_tex_v_max       = 0;
};

struct LiftCameraWidescreenStats {
    uint64_t persp_3d_calls       = 0ull;
    uint64_t light_persp_calls    = 0ull;
    uint64_t font_ortho_calls     = 0ull;
    uint64_t font_glyph_calls     = 0ull;
    uint64_t font_tex_vtx_calls   = 0ull;
    uint64_t aspect_const_writes  = 0ull;
};

class VjLiftGameCameraWidescreen {
public:
    explicit VjLiftGameCameraWidescreen(
        const LiftCameraWidescreenConfig& cfg = LiftCameraWidescreenConfig{}
    ) noexcept;

    void configure(const LiftCameraWidescreenConfig& cfg) noexcept;
    void set_aspect_preset(GxAspectPreset preset, float custom_aspect = kGxAspect16x9) noexcept;
    void reset_stats() noexcept;

    [[nodiscard]] const LiftCameraWidescreenConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] float target_aspect() const noexcept;

    // Seeds verified GVFJ08 .rodata float constants in MEM1 (4:3 base or current target aspect).
    bool seed_verified_rodata_constants(vj::runtime::Memory& mem, bool apply_target_aspect = true);

    // Patches 0x801F6880 (3D camera aspect) and 0x8020DD18 (light perspective aspect) in MEM1.
    bool sync_aspect_constants_to_mem1(vj::runtime::Memory& mem);

    // Pure math builders matching Dolphin SDK C_MTXPerspective, C_MTXLightPerspective, C_MTXOrtho.
    [[nodiscard]] static BeMtx44 build_dolphin_perspective(
        float fovy_deg,
        float aspect,
        float z_near,
        float z_far
    ) noexcept;

    [[nodiscard]] static BeMtx34 build_dolphin_light_perspective(
        float fovy_deg,
        float aspect,
        float scale_s,
        float scale_t,
        float trans_s = 0.5f,
        float trans_t = 0.5f
    ) noexcept;

    [[nodiscard]] static BeMtx44 build_dolphin_ortho(
        float top_y,
        float bottom_y,
        float left_x,
        float right_x,
        float z_near,
        float z_far
    ) noexcept;

    [[nodiscard]] LiftFontOrthoBounds compute_font_ortho_bounds() const noexcept;

    // Lifted hook 0x80003E6C: Primary 3D camera perspective builder.
    // Updates 0x801F6880/0x8020DD18, reads/writes g_sys+0x1B8C (fovy) and g_sys+0x1A3C (BeMtx44).
    // If out_mtx_va != 0, also writes the big-endian BeMtx44 to out_mtx_va.
    bool lift_primary_3d_perspective(
        vj::runtime::Memory& mem,
        float fovy_override_deg = 0.0f,
        uint32_t out_mtx_va = 0u
    );

    // Lifted hook 0x801A8D68: Projected light texture perspective builder.
    // Reads 0x8020DD18/0x8020DD10/0x8020DD1C + g_sys+0x1B8C and writes BeMtx34 to out_mtx_va (if non-zero).
    bool lift_light_texture_perspective(
        vj::runtime::Memory& mem,
        uint32_t out_mtx_va = 0u
    );

    // Lifted hook 0x8000BD8C: Built-in font 2D ortho projection setup.
    // Preserves centered 4:3 safe-zone ortho bounds across 4:3 / 16:9 / 21:9 in MEM1 BeMtx44.
    bool lift_font_2d_ortho_setup(
        vj::runtime::Memory& mem,
        uint32_t out_mtx_va = 0u
    );

    // Lifted hook 0x8000BF7C: Built-in font glyph extraction helper.
    // Reads glyph ptr/width from 0x8030CC38 / 0x8030CC60 and half-advance from 0x8020DBD8.
    bool lift_font_glyph_extract(
        vj::runtime::Memory& mem,
        uint32_t glyph_index,
        LiftFontGlyphMetrics& out_metrics
    );

    // Lifted hook 0x8000C1C8: Built-in font texture matrix & vertex setup helper.
    // Reads 0x801F6D60 / 0x801F6D64 and writes tex-scale BeMtx34 to out_tex_mtx_va (if non-zero).
    bool lift_font_tex_and_vtx_setup(
        vj::runtime::Memory& mem,
        uint32_t glyph_index,
        uint32_t out_tex_mtx_va = 0u
    );

    // Registers verified .text entry-point hooks into DecompDispatchRegistry.
    // Dispatch user_ctx must point to a LiftCameraDispatchCtx struct.
    [[nodiscard]] bool register_hooks(DecompDispatchRegistry& registry, bool allow_override = false);

    [[nodiscard]] const BeMtx44& last_3d_proj_mtx() const noexcept { return last_3d_proj_; }
    [[nodiscard]] const BeMtx34& last_light_proj_mtx() const noexcept { return last_light_proj_; }
    [[nodiscard]] const BeMtx44& last_font_ortho_mtx() const noexcept { return last_font_ortho_; }
    [[nodiscard]] const BeMtx34& last_font_tex_mtx() const noexcept { return last_font_tex_mtx_; }
    [[nodiscard]] const LiftFontGlyphMetrics& last_glyph_metrics() const noexcept { return last_glyph_; }
    [[nodiscard]] const LiftCameraWidescreenStats& stats() const noexcept { return stats_; }

private:
    LiftCameraWidescreenConfig cfg_{};
    LiftCameraWidescreenStats  stats_{};
    BeMtx44                    last_3d_proj_{};
    BeMtx34                    last_light_proj_{};
    BeMtx44                    last_font_ortho_{};
    BeMtx34                    last_font_tex_mtx_{};
    LiftFontGlyphMetrics       last_glyph_{};
};

// Context passed as void* user_ctx to DecompDispatchRegistry::dispatch()
struct LiftCameraDispatchCtx {
    VjLiftGameCameraWidescreen* lifter = nullptr;
    vj::runtime::Memory*        memory = nullptr;
};

} // namespace vj::decompiled
