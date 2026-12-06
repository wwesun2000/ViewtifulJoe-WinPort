#include "vj_prod_widescreen_fx_compositor.hpp"

#include <algorithm>
#include <cmath>

namespace vj::gfx {

ProdWsProjectionKind VjProdWidescreenFxCompositor::classify_projection(const ProdWsMtx44& mtx) noexcept {
    const float m32 = mtx.m[3][2];
    const float m33 = mtx.m[3][3];
    if (std::fabs(m33) < 1e-4f && std::fabs(m32) > 0.5f) {
        return ProdWsProjectionKind::Perspective3D;
    }
    if (std::fabs(m33 - 1.0f) < 1e-3f && std::fabs(m32) < 1e-4f) {
        return ProdWsProjectionKind::Ortho2D;
    }
    return ProdWsProjectionKind::Unknown;
}

ProdWsMtx44 VjProdWidescreenFxCompositor::adapt_projection(const ProdWsMtx44& src_proj) const noexcept {
    ProdWsMtx44 out = src_proj;
    const float expand = expand_factor_for(preset_);
    if (std::fabs(expand - 1.0f) < 1e-5f) {
        return out;
    }

    const ProdWsProjectionKind kind = classify_projection(src_proj);
    if (kind == ProdWsProjectionKind::Perspective3D) {
        out.m[0][0] = src_proj.m[0][0] / expand;
        return out;
    }
    if (kind == ProdWsProjectionKind::Ortho2D) {
        // Widen symmetric clip bounds around center so 2D HUD [0..640] remains unstretched and centered.
        out.m[0][0] = src_proj.m[0][0] / expand;
        out.m[0][3] = src_proj.m[0][3] / expand;
        return out;
    }
    return out;
}

ProdWsOrthoBounds VjProdWidescreenFxCompositor::compute_centered_hud_ortho() const noexcept {
    ProdWsOrthoBounds b{};
    const float expand       = expand_factor_for(preset_);
    const float virtual_w    = kBaseHudWidth * expand;
    const float side_margin  = (virtual_w - kBaseHudWidth) * 0.5f;
    b.left                   = -side_margin;
    b.right                  = kBaseHudWidth + side_margin;
    b.top                    = 0.0f;
    b.bottom                 = kBaseHudHeight;
    b.hud_pixel_aspect_ratio = 1.0f;
    return b;
}

ProdWsFmvExclusionZone VjProdWidescreenFxCompositor::compute_fmv_43_exclusion_zone(
    uint32_t surface_w,
    uint32_t surface_h
) noexcept {
    const uint32_t w = (std::max)(1u, surface_w);
    const uint32_t h = (std::max)(1u, surface_h);
    ProdWsFmvExclusionZone z{};

    const float target_aspect = static_cast<float>(w) / static_cast<float>(h);
    if (target_aspect > kBaseAspect43 + 1e-4f) {
        const uint32_t active_w = (std::min)(w, static_cast<uint32_t>(std::lround(static_cast<float>(h) * kBaseAspect43)));
        const uint32_t left_w   = (w - active_w) / 2u;
        const uint32_t right_x  = left_w + active_w;
        const uint32_t right_w  = (w > right_x) ? (w - right_x) : 0u;

        z.active_43_rect            = ProdWsRect{left_w, 0u, active_w, h};
        z.left_pillarbox_exclusion  = ProdWsRect{0u, 0u, left_w, h};
        z.right_pillarbox_exclusion = ProdWsRect{right_x, 0u, right_w, h};
        z.has_exclusion_zones       = (left_w > 0u || right_w > 0u);
    } else if (target_aspect < kBaseAspect43 - 1e-4f) {
        const uint32_t active_h = (std::min)(h, static_cast<uint32_t>(std::lround(static_cast<float>(w) / kBaseAspect43)));
        const uint32_t top_h    = (h - active_h) / 2u;
        z.active_43_rect        = ProdWsRect{0u, top_h, w, active_h};
        z.has_exclusion_zones   = false;
    } else {
        z.active_43_rect        = ProdWsRect{0u, 0u, w, h};
        z.has_exclusion_zones   = false;
    }
    return z;
}

ProdWsScissorClampResult VjProdWidescreenFxCompositor::adapt_scissor_rect(
    const ProdWsRect& gc_scissor_640x480,
    uint32_t surface_w,
    uint32_t surface_h,
    bool is_fmv_active,
    bool is_2d_vfx_mask
) const noexcept {
    const uint32_t sw = (std::max)(1u, surface_w);
    const uint32_t sh = (std::max)(1u, surface_h);

    const uint32_t gc_x0 = (std::min)(640u, gc_scissor_640x480.x);
    const uint32_t gc_y0 = (std::min)(480u, gc_scissor_640x480.y);
    const uint32_t gc_x1 = (std::min)(640u, gc_x0 + gc_scissor_640x480.width);
    const uint32_t gc_y1 = (std::min)(480u, gc_y0 + gc_scissor_640x480.height);

    ProdWsScissorClampResult res{};
    res.fmv_43_locked = is_fmv_active;

    const bool lock_to_43 = is_fmv_active || (preset_ == ProdWsAspectPreset::Classic43);
    if (lock_to_43) {
        const auto fmv = compute_fmv_43_exclusion_zone(sw, sh);
        res.pillarbox_active = fmv.has_exclusion_zones;
        const float sx = static_cast<float>(fmv.active_43_rect.width) / kBaseHudWidth;
        const float sy = static_cast<float>(fmv.active_43_rect.height) / kBaseHudHeight;

        const uint32_t x0 = fmv.active_43_rect.x + static_cast<uint32_t>(std::floor(static_cast<float>(gc_x0) * sx));
        const uint32_t y0 = fmv.active_43_rect.y + static_cast<uint32_t>(std::floor(static_cast<float>(gc_y0) * sy));
        const uint32_t x1 = fmv.active_43_rect.x + static_cast<uint32_t>(std::lround(static_cast<float>(gc_x1) * sx));
        const uint32_t y1 = fmv.active_43_rect.y + static_cast<uint32_t>(std::lround(static_cast<float>(gc_y1) * sy));

        const uint32_t max_x = fmv.active_43_rect.x + fmv.active_43_rect.width;
        const uint32_t max_y = fmv.active_43_rect.y + fmv.active_43_rect.height;
        const uint32_t cx0 = (std::min)(x0, max_x);
        const uint32_t cy0 = (std::min)(y0, max_y);
        const uint32_t cx1 = (std::min)((std::max)(cx0, x1), max_x);
        const uint32_t cy1 = (std::min)((std::max)(cy0, y1), max_y);
        res.clamped_rect = ProdWsRect{cx0, cy0, cx1 - cx0, cy1 - cy0};
        return res;
    }

    // Full-screen 2D VFX mask spans the entire widescreen surface to avoid side seams.
    if (is_2d_vfx_mask && gc_x0 == 0u && gc_x1 == 640u) {
        const float sy = static_cast<float>(sh) / kBaseHudHeight;
        const uint32_t y0 = static_cast<uint32_t>(std::floor(static_cast<float>(gc_y0) * sy));
        const uint32_t y1 = (std::min)(sh, static_cast<uint32_t>(std::lround(static_cast<float>(gc_y1) * sy)));
        res.clamped_rect = ProdWsRect{0u, y0, sw, (y1 > y0) ? (y1 - y0) : 0u};
        res.pillarbox_active = false;
        return res;
    }

    // Standard widescreen 3D/HUD scissor: scale proportionally across full target width/height.
    const float sx = static_cast<float>(sw) / kBaseHudWidth;
    const float sy = static_cast<float>(sh) / kBaseHudHeight;
    const uint32_t x0 = (std::min)(sw, static_cast<uint32_t>(std::floor(static_cast<float>(gc_x0) * sx)));
    const uint32_t y0 = (std::min)(sh, static_cast<uint32_t>(std::floor(static_cast<float>(gc_y0) * sy)));
    const uint32_t x1 = (std::min)(sw, static_cast<uint32_t>(std::lround(static_cast<float>(gc_x1) * sx)));
    const uint32_t y1 = (std::min)(sh, static_cast<uint32_t>(std::lround(static_cast<float>(gc_y1) * sy)));
    res.clamped_rect = ProdWsRect{x0, y0, (x1 > x0) ? (x1 - x0) : 0u, (y1 > y0) ? (y1 - y0) : 0u};
    res.pillarbox_active = false;
    return res;
}

ProdWsVfxSprocketClamp VjProdWidescreenFxCompositor::compute_vfx_sprocket_clamp(
    uint32_t vfx_bitmask,
    float slow_intensity,
    float zoom_intensity,
    uint32_t surface_w,
    uint32_t surface_h
) const noexcept {
    ProdWsVfxSprocketClamp out{};
    out.active_vfx_bits = vfx_bitmask;
    out.slow_active     = (vfx_bitmask & kVfxFlagSlow) != 0u;
    out.mach_active     = (vfx_bitmask & kVfxFlagMach) != 0u;
    out.zoom_active     = (vfx_bitmask & kVfxFlagZoom) != 0u;

    const float slow_w = (std::max)(0.0f, (std::min)(1.0f, slow_intensity));
    const float zoom_w = (std::max)(0.0f, (std::min)(1.0f, zoom_intensity));
    const float aspect = target_aspect_ratio(preset_);
    const float expand = expand_factor_for(preset_);

    out.ndc_min_x            = -1.0f;
    out.ndc_max_x            = 1.0f;
    out.sprocket_uv_repeat_x = 8.0f * expand;

    float raw_band = 0.0f;
    if (out.slow_active) {
        raw_band = (std::max)(raw_band, 0.11f * slow_w);
    }
    if (out.zoom_active) {
        raw_band = (std::max)(raw_band, 0.14f * zoom_w);
    }
    out.sprocket_band_height = (std::max)(0.0f, (std::min)(0.25f, raw_band));

    const uint32_t sw = (std::max)(1u, surface_w);
    const uint32_t sh = (std::max)(1u, surface_h);
    out.top_band_px    = static_cast<uint32_t>(std::lround(static_cast<float>(sh) * out.sprocket_band_height));
    out.bottom_band_px = out.top_band_px;

    if (out.slow_active || out.mach_active) {
        const uint32_t strip = (std::max)(8u, (std::min)(sw / 12u, static_cast<uint32_t>(std::lround(static_cast<float>(sw) * 0.035f))));
        out.left_strip_px  = strip;
        out.right_strip_px = strip;
    }

    if (out.zoom_active) {
        // Aspect-compensated spotlight keeps comic circle round across 4:3, 16:9, and 21:9.
        out.zoom_spotlight_rad_y = 0.42f * (1.0f - 0.15f * zoom_w);
        out.zoom_spotlight_rad_x = out.zoom_spotlight_rad_y / aspect;
    }
    return out;
}

ProdWsCelStrokeParams VjProdWidescreenFxCompositor::compute_cel_stroke_params(
    uint32_t internal_scale,
    float base_ink_px
) const noexcept {
    ProdWsCelStrokeParams p{};
    p.clamped_scale     = (std::max)(kMinScale, (std::min)(kMaxScale, internal_scale));
    p.base_thickness_px = (std::max)(0.5f, (std::min)(8.0f, base_ink_px));

    const float base_w = (preset_ == ProdWsAspectPreset::Classic43) ? 640.0f
                       : ((preset_ == ProdWsAspectPreset::Ultrawide219) ? 1120.0f : 854.0f);
    p.target_width           = static_cast<uint32_t>(std::lround(base_w)) * p.clamped_scale;
    p.target_height          = 480u * p.clamped_scale;
    p.scaled_thickness_px    = p.base_thickness_px * static_cast<float>(p.clamped_scale);
    p.normalized_thickness_y = p.scaled_thickness_px / static_cast<float>(p.target_height);
    p.sobel_step_u           = p.scaled_thickness_px / static_cast<float>(p.target_width);
    p.sobel_step_v           = p.scaled_thickness_px / static_cast<float>(p.target_height);
    return p;
}

std::array<float, 12u> VjProdWidescreenFxCompositor::guard_shadow_light_matrix(
    const std::array<float, 12u>& widened_mtx34,
    bool is_world_shadow,
    ProdWsAspectPreset preset
) noexcept {
    std::array<float, 12u> out = widened_mtx34;
    if (!is_world_shadow) {
        return out;
    }
    const float expand = expand_factor_for(preset);
    out[0] = widened_mtx34[0] * expand;
    return out;
}

ProdWsCompositorOutput VjProdWidescreenFxCompositor::compose(const ProdWsCompositorInput& input) const noexcept {
    ProdWsCompositorOutput out{};
    out.aspect_preset       = preset_;
    out.target_aspect_ratio = target_aspect_ratio(preset_);
    out.expand_factor       = expand_factor_for(preset_);
    out.proj_3d_kind        = classify_projection(input.src_proj_3d);
    out.proj_2d_kind        = classify_projection(input.src_proj_2d);
    out.adapted_proj_3d     = adapt_projection(input.src_proj_3d);
    out.adapted_proj_2d     = adapt_projection(input.src_proj_2d);
    out.hud_ortho           = compute_centered_hud_ortho();
    out.fmv_zone            = compute_fmv_43_exclusion_zone(input.surface_width, input.surface_height);
    out.scissor             = adapt_scissor_rect(
        input.gc_scissor_640x480,
        input.surface_width,
        input.surface_height,
        input.is_fmv_active,
        input.is_2d_vfx_mask);
    out.vfx_sprockets       = compute_vfx_sprocket_clamp(
        input.vfx_bitmask,
        input.slow_intensity,
        input.zoom_intensity,
        input.surface_width,
        input.surface_height);
    out.cel_stroke          = compute_cel_stroke_params(input.internal_scale, input.base_cel_ink_px);
    return out;
}

} // namespace vj::gfx
