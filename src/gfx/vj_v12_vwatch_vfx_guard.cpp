#include "vj_v12_vwatch_vfx_guard.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vj {

namespace {

[[nodiscard]] inline uint8_t compute_luma_u8(uint8_t r, uint8_t g, uint8_t b) noexcept {
    const uint32_t acc = static_cast<uint32_t>(r) * 77u
                       + static_cast<uint32_t>(g) * 150u
                       + static_cast<uint32_t>(b) * 29u;
    return static_cast<uint8_t>(acc >> 8u);
}

[[nodiscard]] inline bool is_128_ia8_spotlight(const VjV12DrawPassDesc& desc) noexcept {
    return desc.is_ortho && desc.blended && !desc.depth_test_enabled
        && !desc.is_hud_element && !desc.subtractive_blend
        && desc.gx_tex_format == kVjV12GxTexFmtIA8
        && desc.texture_width == 128u
        && desc.texture_height == 128u;
}

[[nodiscard]] inline bool is_fullscreen_like_ortho(const VjV12DrawPassDesc& desc) noexcept {
    const float span_x = desc.max_nx - desc.min_nx;
    const float span_y = desc.max_ny - desc.min_ny;
    return desc.is_ortho && desc.blended && !desc.depth_test_enabled
        && span_x >= 1.60f && span_y >= 0.10f;
}

} // namespace

VjV12VWatchMode VjV12VWatchVfxGuard::classify_vwatch_mode(const VjV12DrawPassDesc& desc) noexcept {
    if ((desc.vfx_bitmask & kVjV12BitVfxZoom) != 0u) {
        return VjV12VWatchMode::ZoomIn;
    }
    if ((desc.vfx_bitmask & kVjV12BitVfxSlow) != 0u) {
        return VjV12VWatchMode::Slow;
    }
    if ((desc.vfx_bitmask & kVjV12BitVfxMach) != 0u) {
        return VjV12VWatchMode::MachSpeed;
    }
    return VjV12VWatchMode::None;
}

VjV12ExpansionParams VjV12VWatchVfxGuard::compute_expansion(
    const VjV12DrawPassDesc& desc,
    VjV12AspectPreset aspect_preset,
    VjV12RenderBackend backend) noexcept {
    VjV12ExpansionParams out{};
    out.mode = classify_vwatch_mode(desc);
    out.backend = backend;
    out.target_aspect = resolve_aspect_ratio(aspect_preset);
    out.aspect_scale_x = (std::max)(1.0f, out.target_aspect / kVjV12BaseAspect43);
    out.expanded_min_nx = desc.min_nx;
    out.expanded_max_nx = desc.max_nx;
    out.expanded_min_ny = desc.min_ny;
    out.expanded_max_ny = desc.max_ny;
    out.preserve_43_hud_scale = true;
    out.preserve_cel_outline = true;

    // Never stretch 4:3 HUD icons regardless of active V-Watch mode
    if (desc.is_hud_element || out.aspect_scale_x == 1.0f) {
        out.expand_to_full_width = false;
        out.preserve_43_hud_scale = true;
        return out;
    }

    // Subtractive cel-outline passes must remain crisp and unbroken
    if (desc.subtractive_blend) {
        out.expand_to_full_width = is_fullscreen_like_ortho(desc);
        if (out.expand_to_full_width) {
            out.expanded_min_nx = -1.0f;
            out.expanded_max_nx = 1.0f;
        }
        out.preserve_cel_outline = true;
        return out;
    }

    if (out.mode == VjV12VWatchMode::Slow) {
        if (is_fullscreen_like_ortho(desc)) {
            out.expand_to_full_width = true;
            out.expanded_min_nx = -1.0f;
            out.expanded_max_nx = 1.0f;
            out.uv_scale_x = out.aspect_scale_x;
            out.uv_offset_x = 0.5f * (1.0f - out.aspect_scale_x);
            out.sepia_tint_strength = 0.65f;
            out.sprocket_band_height_ndc = 0.14f;
        }
        return out;
    }

    if (out.mode == VjV12VWatchMode::MachSpeed) {
        if (is_fullscreen_like_ortho(desc)) {
            out.expand_to_full_width = true;
            out.expanded_min_nx = -1.0f;
            out.expanded_max_nx = 1.0f;
            out.afterimage_spread_scale = out.aspect_scale_x;
            out.speedline_edge_extension = (out.aspect_scale_x - 1.0f) * 0.5f;
            out.uv_scale_x = 1.0f;
            out.uv_offset_x = 0.0f;
        }
        return out;
    }

    if (out.mode == VjV12VWatchMode::ZoomIn) {
        const bool spotlight = is_128_ia8_spotlight(desc);
        out.is_zoom_ia8_spotlight = spotlight;
        if (is_fullscreen_like_ortho(desc) || spotlight) {
            out.expand_to_full_width = true;
            out.expanded_min_nx = -1.0f;
            out.expanded_max_nx = 1.0f;
            out.expanded_min_ny = -1.0f;
            out.expanded_max_ny = 1.0f;
            // Expand centered radial vignette UV coordinates so sidebars remain fully masked
            out.uv_scale_x = out.aspect_scale_x;
            out.uv_offset_x = 0.5f * (1.0f - out.aspect_scale_x);
            out.vignette_inner_radius = 0.36f;
            out.vignette_outer_radius = 0.92f;
            out.preserve_cel_outline = true;
        }
        return out;
    }

    return out;
}

VjV12SeamReport VjV12VWatchVfxGuard::verify_widescreen_seams_rgba8(
    const uint8_t* rgba8,
    uint32_t width,
    uint32_t height,
    VjV12AspectPreset aspect_preset,
    float max_allowed_delta) noexcept {
    VjV12SeamReport rep{};
    if (rgba8 == nullptr || width < 16u || height < 4u
        || width > std::numeric_limits<size_t>::max() / 4u / height
        || !std::isfinite(max_allowed_delta) || max_allowed_delta < 0.0f) {
        rep.left_seam_delta = 255.0f;
        rep.right_seam_delta = 255.0f;
        rep.max_seam_delta = 255.0f;
        rep.seam_ok = false;
        return rep;
    }

    const float target_aspect = resolve_aspect_ratio(aspect_preset);
    if (target_aspect <= kVjV12BaseAspect43 + 0.02f) {
        rep.seam_ok = true;
        return rep;
    }

    const double inner_w = static_cast<double>(width) * (kVjV12BaseAspect43 / target_aspect);
    const uint32_t left_x = (std::max)(
        1u, (std::min)(width - 2u, static_cast<uint32_t>(std::llround((width - inner_w) * 0.5))));
    const uint32_t right_x = (std::max)(
        1u, (std::min)(width - 2u, static_cast<uint32_t>(std::llround((width + inner_w) * 0.5))));

    auto column_delta = [&](uint32_t cx) noexcept -> float {
        double acc = 0.0;
        for (uint32_t y = 0u; y < height; ++y) {
            const size_t o1 = (static_cast<size_t>(y) * width + (cx - 1u)) * 4u;
            const size_t o2 = (static_cast<size_t>(y) * width + cx) * 4u;
            const int dr = std::abs(static_cast<int>(rgba8[o1]) - static_cast<int>(rgba8[o2]));
            const int dg = std::abs(static_cast<int>(rgba8[o1 + 1u]) - static_cast<int>(rgba8[o2 + 1u]));
            const int db = std::abs(static_cast<int>(rgba8[o1 + 2u]) - static_cast<int>(rgba8[o2 + 2u]));
            acc += static_cast<double>(dr + dg + db) / 3.0;
        }
        return static_cast<float>(acc / static_cast<double>(height));
    };

    rep.left_seam_delta = column_delta(left_x);
    rep.right_seam_delta = column_delta(right_x);
    rep.max_seam_delta = (std::max)(rep.left_seam_delta, rep.right_seam_delta);
    rep.seam_ok = rep.max_seam_delta <= max_allowed_delta;
    return rep;
}

VjV12OutlineReport VjV12VWatchVfxGuard::verify_cel_outline_continuity_rgba8(
    const uint8_t* rgba8,
    uint32_t width,
    uint32_t height,
    uint8_t dark_luma_threshold,
    float min_continuity_ratio) noexcept {
    VjV12OutlineReport rep{};
    if (rgba8 == nullptr || width < 3u || height < 3u
        || width > std::numeric_limits<size_t>::max() / 4u / height
        || static_cast<uint64_t>(width - 2u) * (height - 2u) > std::numeric_limits<uint32_t>::max()
        || !std::isfinite(min_continuity_ratio) || min_continuity_ratio < 0.0f || min_continuity_ratio > 1.0f) {
        return rep;
    }

    auto is_dark = [&](uint32_t x, uint32_t y) noexcept -> bool {
        const size_t off = (static_cast<size_t>(y) * width + x) * 4u;
        return compute_luma_u8(rgba8[off], rgba8[off + 1u], rgba8[off + 2u]) <= dark_luma_threshold;
    };

    uint32_t connected = 0u;
    bool has_light_pixel = false;
    for (uint32_t y = 1u; y + 1u < height; ++y) {
        for (uint32_t x = 1u; x + 1u < width; ++x) {
            if (!is_dark(x, y)) {
                has_light_pixel = true;
                continue;
            }
            ++rep.outline_pixel_count;
            uint32_t neighbors = 0u;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) {
                        continue;
                    }
                    const uint32_t nx = static_cast<uint32_t>(static_cast<int64_t>(x) + dx);
                    const uint32_t ny = static_cast<uint32_t>(static_cast<int64_t>(y) + dy);
                    if (is_dark(nx, ny)) {
                        ++neighbors;
                    }
                }
            }
            if (neighbors >= 2u) {
                ++connected;
            } else {
                ++rep.broken_segment_count;
            }
        }
    }

    if (rep.outline_pixel_count > 0u) {
        rep.continuity_ratio = static_cast<float>(connected) / static_cast<float>(rep.outline_pixel_count);
        rep.outline_ok = has_light_pixel && rep.continuity_ratio >= min_continuity_ratio;
    }
    return rep;
}

VjV12ParityReport VjV12VWatchVfxGuard::compare_backend_parity(
    const VjV12ExpansionParams& vulkan_params,
    const VjV12ExpansionParams& d3d11_params,
    float tolerance) noexcept {
    VjV12ParityReport rep{};
    rep.flags_identical = (vulkan_params.mode == d3d11_params.mode)
                       && (vulkan_params.expand_to_full_width == d3d11_params.expand_to_full_width)
                       && (vulkan_params.preserve_43_hud_scale == d3d11_params.preserve_43_hud_scale)
                       && (vulkan_params.preserve_cel_outline == d3d11_params.preserve_cel_outline)
                       && (vulkan_params.is_zoom_ia8_spotlight == d3d11_params.is_zoom_ia8_spotlight);

    const float deltas[] = {
        std::fabs(vulkan_params.target_aspect - d3d11_params.target_aspect),
        std::fabs(vulkan_params.aspect_scale_x - d3d11_params.aspect_scale_x),
        std::fabs(vulkan_params.expanded_min_nx - d3d11_params.expanded_min_nx),
        std::fabs(vulkan_params.expanded_max_nx - d3d11_params.expanded_max_nx),
        std::fabs(vulkan_params.expanded_min_ny - d3d11_params.expanded_min_ny),
        std::fabs(vulkan_params.expanded_max_ny - d3d11_params.expanded_max_ny),
        std::fabs(vulkan_params.uv_scale_x - d3d11_params.uv_scale_x),
        std::fabs(vulkan_params.uv_scale_y - d3d11_params.uv_scale_y),
        std::fabs(vulkan_params.uv_offset_x - d3d11_params.uv_offset_x),
        std::fabs(vulkan_params.uv_offset_y - d3d11_params.uv_offset_y),
        std::fabs(vulkan_params.sepia_tint_strength - d3d11_params.sepia_tint_strength),
        std::fabs(vulkan_params.sprocket_band_height_ndc - d3d11_params.sprocket_band_height_ndc),
        std::fabs(vulkan_params.afterimage_spread_scale - d3d11_params.afterimage_spread_scale),
        std::fabs(vulkan_params.speedline_edge_extension - d3d11_params.speedline_edge_extension),
        std::fabs(vulkan_params.vignette_inner_radius - d3d11_params.vignette_inner_radius),
        std::fabs(vulkan_params.vignette_outer_radius - d3d11_params.vignette_outer_radius)
    };
    float max_d = 0.0f;
    for (float d : deltas) {
        if (!std::isfinite(d)) {
            rep.max_param_delta = std::numeric_limits<float>::infinity();
            return rep;
        }
        max_d = (std::max)(max_d, d);
    }
    rep.max_param_delta = max_d;
    rep.parity_ok = rep.flags_identical && std::isfinite(tolerance) && max_d <= tolerance;
    return rep;
}

} // namespace vj
