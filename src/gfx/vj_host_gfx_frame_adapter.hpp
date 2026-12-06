#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified Vulkan & D3D11 Pre/Post Frame Render Adapter
// Coordinates VjGxRenderCoordinator, VjWidescreenScissorGuard,
// VjShadowProjectionPass, VjMotionBlurAfterimage, VjColorLutGrading,
// VjUpscaleSharpnessFilter, and VjDisplayHdrTonemap into one deterministic
// GfxPreparedFrame command payload.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include "gfx/vj_color_lut_grading.hpp"
#include "gfx/vj_display_hdr_tonemap.hpp"
#include "gfx/vj_gx_render_coordinator.hpp"
#include "gfx/vj_motion_blur_afterimage.hpp"
#include "gfx/vj_shadow_projection_pass.hpp"
#include "gfx/vj_upscale_sharpness_filter.hpp"
#include "gfx/vj_widescreen_scissor_guard.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vj::gfx {

struct GfxHostFrameConfig {
    uint32_t           surface_width   = 1920u;
    uint32_t           surface_height  = 1080u;
    uint32_t           internal_scale  = 2u;
    WsGuardAspectMode  aspect_mode     = WsGuardAspectMode::Widescreen169;
    SharpRcasConfig    sharpness{};
    HdrToneCalibration hdr_calibration{};
};

struct GfxFramePrepareInput {
    float              dt_sec                = 1.0f / 60.0f;
    bool               is_fmv_active         = false;
    bool               is_2d_vfx_mask        = false;
    bool               motion_paused         = false;
    WsGuardMtx44       src_proj_3d{};
    WsGuardMtx44       src_proj_2d{};
    WsGuardRect        gc_scissor_640x480{0u, 0u, 640u, 480u};
    ShadowProjFrustum  shadow_frustum{};
    MotionTrailVfxMode vfx_mode              = MotionTrailVfxMode::Normal;
    ColorLutPreset     lut_preset            = ColorLutPreset::Normal;
    float              lut_transition_frames = 4.0f;
    float              actor_world_x         = 0.0f;
    float              actor_world_y         = 0.0f;
    uint32_t           zoom_ray_count        = 16u;
};

struct GfxPreparedFrame {
    uint64_t                             frame_index              = 0ull;
    uint32_t                             surface_width            = 1920u;
    uint32_t                             surface_height           = 1080u;
    uint32_t                             internal_scale           = 2u;
    WsGuardAspectMode                    aspect_mode              = WsGuardAspectMode::Widescreen169;
    float                                target_aspect_ratio      = 16.0f / 9.0f;
    float                                widescreen_expand_factor = 4.0f / 3.0f;
    bool                                 fmv_43_locked            = false;
    GxPrePresentPacket                   gx_pre_present{};
    WsGuardProjectionKind                proj_3d_kind             = WsGuardProjectionKind::Unknown;
    WsGuardProjectionKind                proj_2d_kind             = WsGuardProjectionKind::Unknown;
    WsGuardMtx44                         adapted_proj_3d{};
    WsGuardMtx44                         adapted_proj_2d{};
    WsGuardOrthoBounds                   hud_ortho{};
    WsGuardRect                          fmv_43_rect{};
    WsGuardScissorResult                 scissor{};
    ShadowProjMtx3x4                     shadow_light_mtx{};
    std::vector<MotionTrailGhostSlot>    afterimage_ghosts{};
    std::vector<MotionTrailSpeedlineRay> zoom_speedlines{};
    ColorLutGradeParams                  color_lut_params{};
    SharpRcasGpuUbo                      sharpness_ubo{};
    HdrToneGpuUbo                        hdr_tonemap_ubo{};
    HdrToneOutputSpace                   active_hdr_space         = HdrToneOutputSpace::SdrSrgb;
    bool                                 hdr_fallback_used        = false;
};

class VjHostGfxFrameAdapter {
public:
    explicit VjHostGfxFrameAdapter(const GfxHostFrameConfig& cfg = GfxHostFrameConfig{});

    VjHostGfxFrameAdapter(const VjHostGfxFrameAdapter&) = delete;
    VjHostGfxFrameAdapter& operator=(const VjHostGfxFrameAdapter&) = delete;

    void reset();

    void set_display_mode(
        uint32_t surface_width,
        uint32_t surface_height,
        WsGuardAspectMode aspect_mode
    ) noexcept;

    void set_internal_scale(uint32_t scale) noexcept;
    void set_sharpness_config(const SharpRcasConfig& cfg) noexcept;
    void set_hdr_calibration(const HdrToneCalibration& cal) noexcept;

    // Coordinates all 7 graphics subsystems into one unified GfxPreparedFrame payload.
    [[nodiscard]] GfxPreparedFrame prepare_frame(const GfxFramePrepareInput& input);

    // Validates cel-outline shader hygiene via VjGxRenderCoordinator.
    [[nodiscard]] bool verify_cel_shader_hygiene(std::string& out_offending_token) const;

    // Subsystem accessors
    [[nodiscard]] VjGxRenderCoordinator& coordinator() noexcept { return coordinator_; }
    [[nodiscard]] const VjGxRenderCoordinator& coordinator() const noexcept { return coordinator_; }

    [[nodiscard]] VjWidescreenScissorGuard& widescreen_guard() noexcept { return ws_guard_; }
    [[nodiscard]] const VjWidescreenScissorGuard& widescreen_guard() const noexcept { return ws_guard_; }

    [[nodiscard]] VjShadowProjectionPass& shadow_pass() noexcept { return shadow_pass_; }
    [[nodiscard]] const VjShadowProjectionPass& shadow_pass() const noexcept { return shadow_pass_; }

    [[nodiscard]] VjMotionBlurAfterimage& motion_trail() noexcept { return motion_trail_; }
    [[nodiscard]] const VjMotionBlurAfterimage& motion_trail() const noexcept { return motion_trail_; }

    [[nodiscard]] VjColorLutGrading& color_lut() noexcept { return color_lut_; }
    [[nodiscard]] const VjColorLutGrading& color_lut() const noexcept { return color_lut_; }

    [[nodiscard]] VjUpscaleSharpnessFilter& sharpness_filter() noexcept { return sharpness_filter_; }
    [[nodiscard]] const VjUpscaleSharpnessFilter& sharpness_filter() const noexcept { return sharpness_filter_; }

    [[nodiscard]] VjDisplayHdrTonemap& hdr_tonemap() noexcept { return hdr_tonemap_; }
    [[nodiscard]] const VjDisplayHdrTonemap& hdr_tonemap() const noexcept { return hdr_tonemap_; }

    [[nodiscard]] uint64_t frames_prepared() const noexcept { return frame_index_; }

private:
    static GxRenderCoordinatorConfig make_coordinator_config(const GfxHostFrameConfig& cfg) noexcept;

    uint32_t                 surface_width_  = 1920u;
    uint32_t                 surface_height_ = 1080u;
    uint32_t                 internal_scale_ = 2u;
    uint64_t                 frame_index_    = 0ull;
    ColorLutPreset           last_lut_target_ = ColorLutPreset::Normal;

    VjGxRenderCoordinator    coordinator_;
    VjWidescreenScissorGuard ws_guard_{};
    VjShadowProjectionPass   shadow_pass_{};
    VjMotionBlurAfterimage   motion_trail_{};
    VjColorLutGrading        color_lut_{};
    VjUpscaleSharpnessFilter sharpness_filter_;
    VjDisplayHdrTonemap      hdr_tonemap_;
};

} // namespace vj::gfx
