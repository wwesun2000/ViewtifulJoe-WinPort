#include "vj_vfx_film_overlay.hpp"

#include <algorithm>
#include <cmath>

namespace vj::gfx {

namespace {

inline float clamp01(float v) noexcept {
    return std::clamp(v, 0.0f, 1.0f);
}

VfxQuad make_ndc_quad(
    VfxQuadLayer layer,
    float x0,
    float y0,
    float x1,
    float y1,
    float u0,
    float v0,
    float u1,
    float v1,
    const std::array<float, 4>& rgba,
    bool additive
) noexcept {
    VfxQuad q{};
    q.layer          = layer;
    q.additive_blend = additive;
    // TL, TR, BL, BR in NDC (Y+ up: y1 is top, y0 is bottom)
    q.verts[0] = VfxVertex{ x0, y1, u0, v0, rgba };
    q.verts[1] = VfxVertex{ x1, y1, u1, v0, rgba };
    q.verts[2] = VfxVertex{ x0, y0, u0, v1, rgba };
    q.verts[3] = VfxVertex{ x1, y0, u1, v1, rgba };
    return q;
}

} // namespace

float VfxViewport::aspect_ratio() const noexcept {
    switch (mode) {
        case VfxAspectMode::Ratio4x3:  return kBaseAspect4x3;
        case VfxAspectMode::Ratio16x9: return kBaseAspect16x9;
        case VfxAspectMode::Ratio21x9: return kBaseAspect21x9;
        case VfxAspectMode::Custom:
            if (height == 0u) {
                return kBaseAspect4x3;
            }
            return std::max(0.5f, static_cast<float>(width) / static_cast<float>(height));
    }
    return kBaseAspect4x3;
}

VfxOverlayPlan VjVfxFilmOverlayComposer::compose(const VfxOverlayInput& input) {
    VfxOverlayPlan plan{};
    plan.active_vfx_bits = input.vfx_bitmask & (kVfxBitSlow | kVfxBitMachSpeed | kVfxBitZoom);

    const float aspect       = input.viewport.aspect_ratio();
    const float aspect_scale = std::max(1.0f, aspect / kBaseAspect4x3);

    plan.grade.active_aspect = aspect;
    plan.grade.zoom_focus_x  = clamp01(input.zoom_focus_x);
    plan.grade.zoom_focus_y  = clamp01(input.zoom_focus_y);

    const bool has_slow = (plan.active_vfx_bits & kVfxBitSlow) != 0u;
    const bool has_mach = (plan.active_vfx_bits & kVfxBitMachSpeed) != 0u;
    const bool has_zoom = (plan.active_vfx_bits & kVfxBitZoom) != 0u;

    if (!has_slow && !has_mach && !has_zoom) {
        return plan;
    }

    const float w_slow = has_slow ? clamp01(input.slow_intensity) : 0.0f;
    const float w_mach = has_mach ? clamp01(input.mach_intensity) : 0.0f;
    const float w_zoom = has_zoom ? clamp01(input.zoom_intensity) : 0.0f;

    // 1. Slow Motion: vintage sepia grade, film grain, vignette, and full-width cinescope sprocket bands
    if (has_slow && w_slow > 0.0f) {
        plan.grade.sepia_weight         = 0.65f * w_slow;
        plan.grade.vignette_strength    = std::max(plan.grade.vignette_strength, 0.42f * w_slow);
        plan.grade.film_grain_amount    = 0.14f * w_slow;
        plan.grade.sprocket_band_height = 0.09f * w_slow;
        plan.grade.sprocket_uv_repeat_x = 8.0f * aspect_scale;
        plan.grade.sprocket_scroll_u    = std::fmod(static_cast<float>(input.frame_counter) * 0.025f, 1.0f);
        plan.grade.primary_tint_rgba    = { 0.96f, 0.84f, 0.62f, 0.35f * w_slow };

        // Fullscreen tint quad guaranteed to span exact NDC [-1, +1] with zero side gaps
        plan.quads.push_back(make_ndc_quad(
            VfxQuadLayer::FullscreenTint,
            -1.0f, -1.0f, 1.0f, 1.0f,
            0.0f, 0.0f, aspect_scale, 1.0f,
            plan.grade.primary_tint_rgba,
            false
        ));

        const float band_ndc = 2.0f * plan.grade.sprocket_band_height;
        const float u0       = plan.grade.sprocket_scroll_u;
        const float u1       = u0 + plan.grade.sprocket_uv_repeat_x;
        const std::array<float, 4> band_col{ 0.06f, 0.05f, 0.04f, 0.92f * w_slow };

        plan.quads.push_back(make_ndc_quad(
            VfxQuadLayer::FilmSprocketTop,
            -1.0f, 1.0f - band_ndc, 1.0f, 1.0f,
            u0, 0.0f, u1, 1.0f,
            band_col,
            false
        ));
        plan.quads.push_back(make_ndc_quad(
            VfxQuadLayer::FilmSprocketBottom,
            -1.0f, -1.0f, 1.0f, -1.0f + band_ndc,
            u0, 0.0f, u1, 1.0f,
            band_col,
            false
        ));
    }

    // 2. Mach Speed: warm fiery afterimage tint + radial/horizontal comic speedlines across full width
    if (has_mach && w_mach > 0.0f) {
        plan.grade.warm_afterimage_weight = 0.58f * w_mach;
        plan.grade.speedline_density      = 12.0f * aspect_scale;
        const std::array<float, 4> mach_tint{ 1.0f, 0.48f, 0.14f, 0.32f * w_mach };
        if (!has_slow) {
            plan.grade.primary_tint_rgba = mach_tint;
        }
        plan.quads.push_back(make_ndc_quad(
            VfxQuadLayer::MachSpeedLines,
            -1.0f, -1.0f, 1.0f, 1.0f,
            0.0f, 0.0f, aspect_scale, 1.0f,
            mach_tint,
            true
        ));
    }

    // 3. Zoom In: aspect-compensated circular comic spotlight + full-width outer dark vignette
    if (has_zoom && w_zoom > 0.0f) {
        plan.grade.vignette_strength  = std::max(plan.grade.vignette_strength, 0.60f * w_zoom);
        plan.grade.spotlight_radius_y = 0.42f;
        // Compensate horizontal NDC radius by aspect ratio so spotlight stays circular on 16:9 / 21:9
        plan.grade.spotlight_radius_x = plan.grade.spotlight_radius_y / aspect;

        const std::array<float, 4> zoom_col{ 0.05f, 0.04f, 0.08f, 0.55f * w_zoom };
        plan.quads.push_back(make_ndc_quad(
            VfxQuadLayer::ZoomSpotlightMask,
            -1.0f, -1.0f, 1.0f, 1.0f,
            0.0f, 0.0f, aspect_scale, 1.0f,
            zoom_col,
            false
        ));
    }

    // Verify full NDC horizontal coverage invariant
    float min_x = 1.0f;
    float max_x = -1.0f;
    for (const auto& q : plan.quads) {
        for (const auto& v : q.verts) {
            min_x = std::min(min_x, v.ndc_x);
            max_x = std::max(max_x, v.ndc_x);
        }
    }
    plan.min_covered_ndc_x     = min_x;
    plan.max_covered_ndc_x     = max_x;
    plan.covers_full_ndc_width = (!plan.quads.empty() && min_x <= -1.0f && max_x >= 1.0f);
    return plan;
}

std::array<float, 4> VjVfxFilmOverlayComposer::evaluate_pixel_rgba(
    const VfxOverlayPlan& plan,
    float sx,
    float sy,
    const std::array<float, 3>& scene_rgb
) noexcept {
    const float px = clamp01(sx);
    const float py = clamp01(sy);

    float r = clamp01(scene_rgb[0]);
    float g = clamp01(scene_rgb[1]);
    float b = clamp01(scene_rgb[2]);

    if (plan.active_vfx_bits == kVfxBitNone) {
        return { r, g, b, 1.0f };
    }

    // Sepia film grade (Slow)
    if (plan.grade.sepia_weight > 0.0f) {
        const float sr = clamp01(0.393f * r + 0.769f * g + 0.189f * b);
        const float sg = clamp01(0.349f * r + 0.686f * g + 0.168f * b);
        const float sb = clamp01(0.272f * r + 0.534f * g + 0.131f * b);
        const float w  = plan.grade.sepia_weight;
        r = r + (sr - r) * w;
        g = g + (sg - g) * w;
        b = b + (sb - b) * w;
    }

    // Warm fiery afterimage (Mach Speed)
    if (plan.grade.warm_afterimage_weight > 0.0f) {
        const float w = plan.grade.warm_afterimage_weight;
        r = clamp01(r + 0.35f * w);
        g = clamp01(g + 0.14f * w);
        b = clamp01(b * (1.0f - 0.25f * w));
    }

    // Zoom spotlight & radial vignette (aspect-compensated circular distance)
    if (plan.grade.vignette_strength > 0.0f) {
        const float dx = (px - plan.grade.zoom_focus_x) * plan.grade.active_aspect;
        const float dy = (py - plan.grade.zoom_focus_y);
        const float dist = std::sqrt(dx * dx + dy * dy);
        const float inner = (plan.grade.spotlight_radius_y > 0.0f) ? plan.grade.spotlight_radius_y : 0.35f;
        const float falloff = clamp01((dist - inner) / 0.65f);
        const float darken  = 1.0f - (plan.grade.vignette_strength * falloff);
        r *= darken;
        g *= darken;
        b *= darken;
    }

    // Top/bottom film sprocket letterbox bands (full-width across all aspect ratios)
    if (plan.grade.sprocket_band_height > 0.0f) {
        if (py < plan.grade.sprocket_band_height || py > (1.0f - plan.grade.sprocket_band_height)) {
            r *= 0.12f;
            g *= 0.10f;
            b *= 0.08f;
        }
    }

    return { clamp01(r), clamp01(g), clamp01(b), 1.0f };
}

} // namespace vj::gfx
