#pragma once

// ============================================================================
// Viewtiful Joe WinPort — 3D Perspective Widescreen Hijacker vs 2D/FMV Ortho
// Safe-Zone Isolator (Static-Recompiled GX Projection Hook Model)
// Distinguishes 3D camera frustum (g_sys+0x1A3C / +0x1B8C), 4:3 FMV pillarbox,
// fullscreen VFX film-reel quads, and centered 2D HUD across 4:3/16:9/21:9.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <array>
#include <cstdint>

namespace vj::decompiled {

inline constexpr float kGxBaseAspect4x3  = 4.0f / 3.0f;
inline constexpr float kGxAspect16x9     = 16.0f / 9.0f;
inline constexpr float kGxAspect21x9     = 21.0f / 9.0f;

using GxMtx44 = std::array<std::array<float, 4>, 4>;

enum class GxAspectPreset : uint8_t {
    Native4x3      = 0u,
    Widescreen16x9 = 1u,
    Ultrawide21x9  = 2u,
    Custom         = 3u
};

enum class GxMatrixPassKind : uint8_t {
    Camera3DPerspective = 0u,
    Fmv4x3Pillarbox     = 1u,
    VfxFullscreenQuad   = 2u,
    Centered2DHudOrtho  = 3u,
    PassthroughUnknown  = 4u
};

struct GxMatrixHookConfig {
    GxAspectPreset aspect_preset          = GxAspectPreset::Widescreen16x9;
    float          custom_aspect          = kGxAspect16x9;
    float          base_aspect            = kGxBaseAspect4x3;
    bool           enable_widescreen_3d   = true;
    bool           pillarbox_fmv_4x3      = true;
    bool           expand_vfx_fullscreen  = true;
    bool           center_2d_hud_safe_zone = true;
    float          hud_safe_margin_ndc    = 0.04f;
};

struct GxMatrixCallContext {
    uint32_t g_sys_vfx_bitmask     = 0u;   // Mirrors verified g_sys+0x0AB8
    float    g_sys_camera_fovy_deg = 45.0f; // Mirrors verified g_sys+0x1B8C
    bool     is_fmv_active         = false;
    bool     is_vfx_overlay_draw   = false;
    bool     is_hud_draw           = false;
    float    viewport_w            = 640.0f;
    float    viewport_h            = 480.0f;
};

struct GxMatrixHookResult {
    GxMatrixPassKind classified_pass   = GxMatrixPassKind::PassthroughUnknown;
    GxMtx44          output_mtx{};
    float            effective_aspect  = kGxBaseAspect4x3;
    float            horizontal_scale  = 1.0f;
    bool             widened_3d        = false;
    bool             pillarboxed_4x3   = false;
    bool             expanded_vfx_full = false;
};

struct HudSafeRectNdc {
    float left_ndc   = -1.0f;
    float right_ndc  = 1.0f;
    float top_ndc    = 1.0f;
    float bottom_ndc = -1.0f;
};

struct GxMatrixHookStats {
    uint64_t perspective_3d_widened  = 0ull;
    uint64_t fmv_pillarboxed         = 0ull;
    uint64_t vfx_fullscreen_expanded = 0ull;
    uint64_t hud_2d_centered         = 0ull;
    uint64_t passthrough_calls       = 0ull;
};

class VjDecompGxMatrixHooks {
public:
    // Verified g_sys offsets from re_anchors_phase4_gameplay.json
    static constexpr uint32_t kGSysOffVfxBitmask      = 0x0AB8u;
    static constexpr uint32_t kGSysOffCached3dProjMtx = 0x1A3Cu;
    static constexpr uint32_t kGSysOffCameraFovyDeg   = 0x1B8Cu;

    explicit VjDecompGxMatrixHooks(const GxMatrixHookConfig& cfg = GxMatrixHookConfig{}) noexcept;

    void configure(const GxMatrixHookConfig& cfg) noexcept;
    void reset_stats() noexcept;

    [[nodiscard]] const GxMatrixHookConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] float target_aspect() const noexcept;

    [[nodiscard]] static bool is_perspective_signature(const GxMtx44& m) noexcept;
    [[nodiscard]] static bool is_ortho_signature(const GxMtx44& m) noexcept;

    // Intercepts a GXSetProjection matrix and routes it to 3D widescreen hijack,
    // 4:3 FMV pillarbox, fullscreen VFX expansion, or centered 2D HUD ortho isolation.
    [[nodiscard]] GxMatrixHookResult intercept_projection(
        const GxMtx44& input_mtx,
        const GxMatrixCallContext& ctx
    ) noexcept;

    // Computes centered 4:3 safe-zone NDC bounds for 2D HUD / subtitle overlays.
    [[nodiscard]] HudSafeRectNdc compute_hud_safe_rect_ndc() const noexcept;

    // Clamps an arbitrary NDC (x, y) coordinate into the centered 4:3 HUD safe zone.
    void clamp_point_to_hud_safe_zone(float& io_ndc_x, float& io_ndc_y) const noexcept;

    [[nodiscard]] const GxMatrixHookStats& stats() const noexcept { return stats_; }
    [[nodiscard]] const GxMtx44& last_cached_3d_proj_mtx() const noexcept { return last_3d_proj_; }
    [[nodiscard]] float last_camera_fovy_deg() const noexcept { return last_fovy_deg_; }

private:
    GxMatrixHookConfig cfg_{};
    GxMatrixHookStats  stats_{};
    GxMtx44            last_3d_proj_{};
    float              last_fovy_deg_ = 45.0f;
};

} // namespace vj::decompiled
