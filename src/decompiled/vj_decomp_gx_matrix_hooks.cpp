#include "vj_decomp_gx_matrix_hooks.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

VjDecompGxMatrixHooks::VjDecompGxMatrixHooks(const GxMatrixHookConfig& cfg) noexcept {
    configure(cfg);
}

void VjDecompGxMatrixHooks::configure(const GxMatrixHookConfig& cfg) noexcept {
    cfg_ = cfg;
    if (cfg_.base_aspect <= 0.1f) {
        cfg_.base_aspect = kGxBaseAspect4x3;
    }
    if (cfg_.custom_aspect <= 0.1f) {
        cfg_.custom_aspect = kGxAspect16x9;
    }
    cfg_.hud_safe_margin_ndc = std::clamp(cfg_.hud_safe_margin_ndc, 0.0f, 0.45f);
}

void VjDecompGxMatrixHooks::reset_stats() noexcept {
    stats_ = GxMatrixHookStats{};
}

float VjDecompGxMatrixHooks::target_aspect() const noexcept {
    switch (cfg_.aspect_preset) {
        case GxAspectPreset::Native4x3:      return kGxBaseAspect4x3;
        case GxAspectPreset::Widescreen16x9: return kGxAspect16x9;
        case GxAspectPreset::Ultrawide21x9:  return kGxAspect21x9;
        case GxAspectPreset::Custom:
        default:                             return cfg_.custom_aspect;
    }
}

bool VjDecompGxMatrixHooks::is_perspective_signature(const GxMtx44& m) noexcept {
    return (std::fabs(m[3][2]) > 1e-6f) && (std::fabs(m[3][3]) < 1e-6f);
}

bool VjDecompGxMatrixHooks::is_ortho_signature(const GxMtx44& m) noexcept {
    return (std::fabs(m[3][2]) < 1e-6f) && (std::fabs(m[3][3] - 1.0f) < 1e-5f);
}

GxMatrixHookResult VjDecompGxMatrixHooks::intercept_projection(
    const GxMtx44& input_mtx,
    const GxMatrixCallContext& ctx
) noexcept {
    GxMatrixHookResult res{};
    res.output_mtx = input_mtx;

    const float tgt_aspect = target_aspect();
    const float ratio_scale = (tgt_aspect > 1e-6f) ? (cfg_.base_aspect / tgt_aspect) : 1.0f;
    const bool is_wider = (tgt_aspect > cfg_.base_aspect + 1e-4f);

    // 1. FMV 4:3 Pillarbox isolation (takes priority over generic ortho/3D)
    if (ctx.is_fmv_active) {
        res.classified_pass = GxMatrixPassKind::Fmv4x3Pillarbox;
        res.effective_aspect = cfg_.base_aspect;
        if (cfg_.pillarbox_fmv_4x3 && is_wider) {
            res.output_mtx[0][0] *= ratio_scale;
            res.output_mtx[0][3] *= ratio_scale;
            res.horizontal_scale = ratio_scale;
            res.pillarboxed_4x3 = true;
            ++stats_.fmv_pillarboxed;
        } else {
            ++stats_.passthrough_calls;
        }
        return res;
    }

    // 2. Fullscreen VFX film-reel / Slow / Mach / Zoom overlay quad
    if (ctx.is_vfx_overlay_draw) {
        res.classified_pass = GxMatrixPassKind::VfxFullscreenQuad;
        res.effective_aspect = tgt_aspect;
        res.horizontal_scale = 1.0f;
        res.expanded_vfx_full = cfg_.expand_vfx_fullscreen;
        if (cfg_.expand_vfx_fullscreen) {
            ++stats_.vfx_fullscreen_expanded;
        } else {
            ++stats_.passthrough_calls;
        }
        return res;
    }

    // 3. 3D Perspective Camera Frustum (g_sys+0x1A3C cached_3d_proj_mtx, +0x1B8C camera_fovy_deg)
    if (is_perspective_signature(input_mtx)) {
        res.classified_pass = GxMatrixPassKind::Camera3DPerspective;
        last_3d_proj_ = input_mtx;
        if (std::isfinite(ctx.g_sys_camera_fovy_deg) && ctx.g_sys_camera_fovy_deg > 1.0f) {
            last_fovy_deg_ = ctx.g_sys_camera_fovy_deg;
        }
        if (cfg_.enable_widescreen_3d && is_wider) {
            res.output_mtx[0][0] *= ratio_scale;
            res.output_mtx[0][2] *= ratio_scale;
            res.effective_aspect = tgt_aspect;
            res.horizontal_scale = ratio_scale;
            res.widened_3d = true;
            ++stats_.perspective_3d_widened;
        } else {
            res.effective_aspect = cfg_.base_aspect;
            ++stats_.passthrough_calls;
        }
        return res;
    }

    // 4. Centered 2D HUD / Comic UI Orthographic Pass
    if (is_ortho_signature(input_mtx) || ctx.is_hud_draw) {
        res.classified_pass = GxMatrixPassKind::Centered2DHudOrtho;
        res.effective_aspect = cfg_.base_aspect;
        if (cfg_.center_2d_hud_safe_zone && is_wider) {
            res.output_mtx[0][0] *= ratio_scale;
            res.output_mtx[0][3] *= ratio_scale;
            res.horizontal_scale = ratio_scale;
            res.pillarboxed_4x3 = true;
            ++stats_.hud_2d_centered;
        } else {
            ++stats_.passthrough_calls;
        }
        return res;
    }

    res.classified_pass = GxMatrixPassKind::PassthroughUnknown;
    res.effective_aspect = tgt_aspect;
    ++stats_.passthrough_calls;
    return res;
}

HudSafeRectNdc VjDecompGxMatrixHooks::compute_hud_safe_rect_ndc() const noexcept {
    const float tgt_aspect = target_aspect();
    const float half_w = (tgt_aspect > cfg_.base_aspect)
                             ? (cfg_.base_aspect / tgt_aspect)
                             : 1.0f;
    const float margin_x = std::min(cfg_.hud_safe_margin_ndc, half_w * 0.5f);
    const float margin_y = std::min(cfg_.hud_safe_margin_ndc, 0.5f);

    HudSafeRectNdc rect{};
    rect.left_ndc = -half_w + margin_x;
    rect.right_ndc = half_w - margin_x;
    rect.top_ndc = 1.0f - margin_y;
    rect.bottom_ndc = -1.0f + margin_y;
    return rect;
}

void VjDecompGxMatrixHooks::clamp_point_to_hud_safe_zone(float& io_ndc_x, float& io_ndc_y) const noexcept {
    const HudSafeRectNdc rect = compute_hud_safe_rect_ndc();
    io_ndc_x = std::clamp(io_ndc_x, rect.left_ndc, rect.right_ndc);
    io_ndc_y = std::clamp(io_ndc_y, rect.bottom_ndc, rect.top_ndc);
}

} // namespace vj::decompiled
