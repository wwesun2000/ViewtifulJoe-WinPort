#include "vj_v6_active_vfx_compositor.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace vj {

VjV6ActiveVfxCompositor::VjV6ActiveVfxCompositor(const VjV6ActiveVfxConfig& config) noexcept {
    configure(config);
}

void VjV6ActiveVfxCompositor::configure(const VjV6ActiveVfxConfig& config) noexcept {
    config_ = config;
    if (config_.render_width == 0u) config_.render_width = 1920u;
    if (config_.render_height == 0u) config_.render_height = 1080u;
    if (!std::isfinite(config_.blend_rate_per_sec) || config_.blend_rate_per_sec <= 0.0f) {
        config_.blend_rate_per_sec = 8.0f;
    }
}

void VjV6ActiveVfxCompositor::reset() noexcept {
    slow_weight_ = 0.0f;
    mach_weight_ = 0.0f;
    zoom_weight_ = 0.0f;
    elapsed_time_ = 0.0f;
}

float VjV6ActiveVfxCompositor::approach(float current, float target, float max_delta) noexcept {
    if (current < target) {
        return std::min(current + max_delta, target);
    }
    return std::max(current - max_delta, target);
}

VjV6VfxPriorityMode VjV6ActiveVfxCompositor::resolve_priority_mode(uint32_t vfx_bitmask) noexcept {
    const bool slow = (vfx_bitmask & kVjV6VfxBitSlow) != 0u;
    const bool mach = (vfx_bitmask & kVjV6VfxBitMachSpeed) != 0u;
    const bool zoom = (vfx_bitmask & kVjV6VfxBitZoomIn) != 0u;

    // Slow takes precedence over Mach when both bits are simultaneously asserted in guest state.
    if (slow && zoom) return VjV6VfxPriorityMode::SlowPlusZoom;
    if (mach && zoom) return VjV6VfxPriorityMode::MachPlusZoom;
    if (slow) return VjV6VfxPriorityMode::SlowOnly;
    if (mach) return VjV6VfxPriorityMode::MachOnly;
    if (zoom) return VjV6VfxPriorityMode::ZoomOnly;
    return VjV6VfxPriorityMode::None;
}

VjV6ActiveVfxFrameOutput VjV6ActiveVfxCompositor::synthesize_frame(
    uint32_t vfx_bitmask,
    float dt_seconds,
    uint64_t frame_index,
    VjV6VfxBackend backend
) noexcept {
    const float safe_dt = (std::isfinite(dt_seconds) && dt_seconds >= 0.0f) ? std::min(dt_seconds, 0.25f) : 0.0f;
    elapsed_time_ += safe_dt;

    const VjV6VfxPriorityMode mode = resolve_priority_mode(vfx_bitmask);
    const float target_slow = (mode == VjV6VfxPriorityMode::SlowOnly || mode == VjV6VfxPriorityMode::SlowPlusZoom) ? 1.0f : 0.0f;
    const float target_mach = (mode == VjV6VfxPriorityMode::MachOnly || mode == VjV6VfxPriorityMode::MachPlusZoom) ? 1.0f : 0.0f;
    const float target_zoom = (mode == VjV6VfxPriorityMode::ZoomOnly || mode == VjV6VfxPriorityMode::SlowPlusZoom || mode == VjV6VfxPriorityMode::MachPlusZoom) ? 1.0f : 0.0f;

    const float step = config_.blend_rate_per_sec * safe_dt;
    slow_weight_ = approach(slow_weight_, target_slow, step);
    mach_weight_ = approach(mach_weight_, target_mach, step);
    zoom_weight_ = approach(zoom_weight_, target_zoom, step);

    const float aspect = static_cast<float>(config_.render_width) / static_cast<float>(config_.render_height);

    VjV6ActiveVfxFrameOutput out{};
    out.shadow_mode_active = config_.shadow_mode;
    out.backend = backend;
    out.priority_mode = mode;

    // Full-width viewport & scissor guarantee 0 pillar seams at 16:9 / 21:9
    out.viewport_scissor.vp_x = 0.0f;
    out.viewport_scissor.vp_y = 0.0f;
    out.viewport_scissor.vp_w = static_cast<float>(config_.render_width);
    out.viewport_scissor.vp_h = static_cast<float>(config_.render_height);
    out.viewport_scissor.scissor_x = 0u;
    out.viewport_scissor.scissor_y = 0u;
    out.viewport_scissor.scissor_w = config_.render_width;
    out.viewport_scissor.scissor_h = config_.render_height;
    out.viewport_scissor.covers_full_widescreen = true;

    // Row 0 & 1: Slow sepia + full-width sprocket strip + seamless grain
    out.uniforms.slow_sepia_rgb_weight[0] = 1.06f;
    out.uniforms.slow_sepia_rgb_weight[1] = 0.89f;
    out.uniforms.slow_sepia_rgb_weight[2] = 0.62f;
    out.uniforms.slow_sepia_rgb_weight[3] = slow_weight_;

    out.uniforms.slow_film_params[0] = config_.slow_strip_height_norm * slow_weight_;
    out.uniforms.slow_film_params[1] = config_.slow_grain_max_intensity * slow_weight_;
    out.uniforms.slow_film_params[2] = static_cast<float>(frame_index % 4096ull) * 0.61803398f;
    out.uniforms.slow_film_params[3] = aspect;

    // Row 2 & 3: Mach Speed 4-tap afterimage decay + radial speedline stretch
    out.uniforms.mach_trail_weights[0] = 0.50f * mach_weight_;
    out.uniforms.mach_trail_weights[1] = 0.28f * mach_weight_;
    out.uniforms.mach_trail_weights[2] = 0.14f * mach_weight_;
    out.uniforms.mach_trail_weights[3] = 0.08f * mach_weight_;

    out.uniforms.mach_speedline_params[0] = mach_weight_;
    out.uniforms.mach_speedline_params[1] = 0.35f * mach_weight_;
    out.uniforms.mach_speedline_params[2] = 0.5f;
    out.uniforms.mach_speedline_params[3] = 0.5f;

    // Row 4: Zoom-In circular spotlight iris (aspect-corrected so circle never stretches into ellipse)
    const float radius = 1.0f - (1.0f - config_.zoom_iris_target_radius) * zoom_weight_;
    out.uniforms.zoom_spotlight_params[0] = zoom_weight_;
    out.uniforms.zoom_spotlight_params[1] = radius;
    out.uniforms.zoom_spotlight_params[2] = config_.zoom_feather;
    out.uniforms.zoom_spotlight_params[3] = aspect;

    // Row 5: Metadata
    out.uniforms.meta_params[0] = static_cast<float>(vfx_bitmask & 0xFFFFu);
    out.uniforms.meta_params[1] = static_cast<float>(static_cast<uint8_t>(mode));
    out.uniforms.meta_params[2] = elapsed_time_;
    out.uniforms.meta_params[3] = 1.0f;

    return out;
}

VjV6VfxUniformParityResult VjV6ActiveVfxCompositor::compare_vulkan_d3d11(
    const VjV6ActiveVfxFrameOutput& vk,
    const VjV6ActiveVfxFrameOutput& d3d,
    float epsilon
) {
    VjV6VfxUniformParityResult res{};
    float max_diff = 0.0f;
    auto check4 = [&](const float a[4], const float b[4]) {
        for (size_t i = 0u; i < 4u; ++i) {
            const float d = std::fabs(a[i] - b[i]);
            if (d > max_diff) max_diff = d;
        }
    };
    check4(vk.uniforms.slow_sepia_rgb_weight, d3d.uniforms.slow_sepia_rgb_weight);
    check4(vk.uniforms.slow_film_params, d3d.uniforms.slow_film_params);
    check4(vk.uniforms.mach_trail_weights, d3d.uniforms.mach_trail_weights);
    check4(vk.uniforms.mach_speedline_params, d3d.uniforms.mach_speedline_params);
    check4(vk.uniforms.zoom_spotlight_params, d3d.uniforms.zoom_spotlight_params);
    check4(vk.uniforms.meta_params, d3d.uniforms.meta_params);

    const bool vp_match =
        (vk.viewport_scissor.scissor_w == d3d.viewport_scissor.scissor_w) &&
        (vk.viewport_scissor.scissor_h == d3d.viewport_scissor.scissor_h) &&
        (vk.priority_mode == d3d.priority_mode);

    res.max_abs_diff = max_diff;
    res.parity_passed = vp_match && (max_diff <= epsilon);
    std::ostringstream os;
    os << (res.parity_passed ? "PASS" : "FAIL") << " max_abs_diff=" << max_diff;
    res.summary = os.str();
    return res;
}

} // namespace vj
