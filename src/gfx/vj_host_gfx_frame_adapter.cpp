#include "gfx/vj_host_gfx_frame_adapter.hpp"

#include <algorithm>

namespace vj::gfx {

GxRenderCoordinatorConfig VjHostGfxFrameAdapter::make_coordinator_config(
    const GfxHostFrameConfig& cfg
) noexcept {
    GxRenderCoordinatorConfig out{};
    out.viewport_width = (cfg.surface_width > 0u) ? cfg.surface_width : 1920u;
    out.viewport_height = (cfg.surface_height > 0u) ? cfg.surface_height : 1080u;
    out.internal_scale = std::clamp<uint32_t>(
        cfg.internal_scale,
        VjUpscaleSharpnessFilter::kMinUpscaleFactor,
        VjUpscaleSharpnessFilter::kMaxUpscaleFactor
    );
    return out;
}

VjHostGfxFrameAdapter::VjHostGfxFrameAdapter(const GfxHostFrameConfig& cfg)
    : surface_width_((cfg.surface_width > 0u) ? cfg.surface_width : 1920u),
      surface_height_((cfg.surface_height > 0u) ? cfg.surface_height : 1080u),
      internal_scale_(std::clamp<uint32_t>(
          cfg.internal_scale,
          VjUpscaleSharpnessFilter::kMinUpscaleFactor,
          VjUpscaleSharpnessFilter::kMaxUpscaleFactor
      )),
      coordinator_(make_coordinator_config(cfg)),
      sharpness_filter_(cfg.sharpness),
      hdr_tonemap_(cfg.hdr_calibration) {
    ws_guard_.set_aspect_mode(cfg.aspect_mode);
    SharpRcasConfig sc = sharpness_filter_.config();
    sc.upscale_factor = internal_scale_;
    sharpness_filter_.set_config(sc);
}

void VjHostGfxFrameAdapter::reset() {
    coordinator_.reset();
    shadow_pass_.reset();
    motion_trail_.reset();
    color_lut_.reset();
    frame_index_ = 0ull;
    last_lut_target_ = ColorLutPreset::Normal;
}

void VjHostGfxFrameAdapter::set_display_mode(
    uint32_t surface_width,
    uint32_t surface_height,
    WsGuardAspectMode aspect_mode
) noexcept {
    if (surface_width > 0u) {
        surface_width_ = surface_width;
    }
    if (surface_height > 0u) {
        surface_height_ = surface_height;
    }
    ws_guard_.set_aspect_mode(aspect_mode);
    coordinator_.set_display_mode(surface_width_, surface_height_, coordinator_.aspect_preset());
}

void VjHostGfxFrameAdapter::set_internal_scale(uint32_t scale) noexcept {
    internal_scale_ = std::clamp<uint32_t>(
        scale,
        VjUpscaleSharpnessFilter::kMinUpscaleFactor,
        VjUpscaleSharpnessFilter::kMaxUpscaleFactor
    );
    coordinator_.set_internal_scale(internal_scale_);
    SharpRcasConfig sc = sharpness_filter_.config();
    sc.upscale_factor = internal_scale_;
    sharpness_filter_.set_config(sc);
}

void VjHostGfxFrameAdapter::set_sharpness_config(const SharpRcasConfig& cfg) noexcept {
    SharpRcasConfig normalized = cfg;
    normalized.upscale_factor = internal_scale_;
    sharpness_filter_.set_config(normalized);
}

void VjHostGfxFrameAdapter::set_hdr_calibration(const HdrToneCalibration& cal) noexcept {
    hdr_tonemap_.set_calibration(cal);
}

GfxPreparedFrame VjHostGfxFrameAdapter::prepare_frame(const GfxFramePrepareInput& input) {
    GfxPreparedFrame out{};
    ++frame_index_;

    const WsGuardAspectMode mode = ws_guard_.aspect_mode();
    const float target_aspect = VjWidescreenScissorGuard::target_aspect_ratio(mode);
    const float expand_factor = VjWidescreenScissorGuard::widescreen_expand_factor(mode);

    out.frame_index = frame_index_;
    out.surface_width = surface_width_;
    out.surface_height = surface_height_;
    out.internal_scale = internal_scale_;
    out.aspect_mode = mode;
    out.target_aspect_ratio = target_aspect;
    out.widescreen_expand_factor = expand_factor;

    // 1. Run GX pre-present coordinator (camera director, particles, post-process plan)
    GxPrePresentRequest gx_req{};
    gx_req.dt_sec = (input.dt_sec > 0.0f) ? input.dt_sec : (1.0f / 60.0f);
    out.gx_pre_present = coordinator_.prepare_pre_present_frame(gx_req);

    // 2. Widescreen 3D perspective vs 2D centered ortho vs 4:3 FMV scissor split
    out.proj_3d_kind = VjWidescreenScissorGuard::classify_projection(input.src_proj_3d);
    out.proj_2d_kind = VjWidescreenScissorGuard::classify_projection(input.src_proj_2d);
    out.adapted_proj_3d = ws_guard_.adapt_projection(input.src_proj_3d);
    out.adapted_proj_2d = ws_guard_.adapt_projection(input.src_proj_2d);
    out.hud_ortho = ws_guard_.compute_centered_hud_ortho();
    out.fmv_43_rect = VjWidescreenScissorGuard::compute_fmv_43_rect(surface_width_, surface_height_);
    out.scissor = ws_guard_.adapt_scissor_box(
        input.gc_scissor_640x480,
        surface_width_,
        surface_height_,
        input.is_fmv_active,
        input.is_2d_vfx_mask
    );
    out.fmv_43_locked = out.scissor.fmv_locked_43;

    // 3. Projected shadow / spotlight frustum parity guard
    out.shadow_light_mtx = shadow_pass_.build_light_perspective(input.shadow_frustum, target_aspect);

    // 4. Mach Speed crimson afterimage trail & Zoom radial speedlines
    motion_trail_.set_paused(input.motion_paused);
    motion_trail_.step_frame(input.vfx_mode, input.actor_world_x, input.actor_world_y);
    out.afterimage_ghosts = motion_trail_.active_ghosts();
    out.zoom_speedlines = motion_trail_.build_zoom_speedlines(
        input.vfx_mode,
        surface_width_,
        surface_height_,
        input.zoom_ray_count
    );

    // 5. 16x16x16 3D Color LUT & comic halftone grading transition
    if (input.lut_preset != last_lut_target_) {
        color_lut_.set_target_preset(input.lut_preset, input.lut_transition_frames);
        last_lut_target_ = input.lut_preset;
    }
    color_lut_.step_frame();
    out.color_lut_params = color_lut_.current_params();

    // 6. Pack 32-byte RCAS sharpness & 32-byte HDR/SDR tonemap GPU UBOs
    out.sharpness_ubo = sharpness_filter_.pack_gpu_ubo(surface_width_, surface_height_);
    out.hdr_tonemap_ubo = hdr_tonemap_.pack_gpu_ubo();
    out.active_hdr_space = hdr_tonemap_.active_output_space();
    out.hdr_fallback_used = hdr_tonemap_.is_hdr_fallback_active();

    return out;
}

bool VjHostGfxFrameAdapter::verify_cel_shader_hygiene(std::string& out_offending_token) const {
    return coordinator_.verify_cel_shader_hygiene(out_offending_token);
}

} // namespace vj::gfx
