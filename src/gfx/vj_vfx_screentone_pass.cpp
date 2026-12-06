#include "vj_vfx_screentone_pass.hpp"

#include <algorithm>
#include <cmath>

namespace vj::gfx {

void VjVfxScreentonePass::reset() noexcept {
    uniforms_           = VfxToneUniforms{};
    ghosts_.fill(VfxToneAfterimageGhost{});
    ghost_write_cursor_ = 0u;
    frame_index_        = 0u;
}

float VjVfxScreentonePass::approach(float current, float target, float max_step) noexcept {
    if (current < target) {
        return std::min<float>(target, current + max_step);
    }
    return std::max<float>(target, current - max_step);
}

VfxToneUniforms VjVfxScreentonePass::step_frame(const VfxToneInputFlags& flags, float delta_sec) noexcept {
    const float dt   = (delta_sec > 0.0f) ? delta_sec : (1.0f / 60.0f);
    const float rate = 6.0f * dt; // Smooth ~166ms transition
    ++frame_index_;

    const bool eff_slow = flags.slow_active && !flags.burnout_active;
    const bool eff_mach = flags.mach_speed_active && !flags.burnout_active;
    const bool eff_zoom = flags.zoom_active && !flags.burnout_active;

    uniforms_.slow_weight   = approach(uniforms_.slow_weight, eff_slow ? 1.0f : 0.0f, rate);
    uniforms_.mach_weight   = approach(uniforms_.mach_weight, eff_mach ? 1.0f : 0.0f, rate);
    uniforms_.zoom_weight   = approach(uniforms_.zoom_weight, eff_zoom ? 1.0f : 0.0f, rate);
    uniforms_.burnout_desat = approach(uniforms_.burnout_desat, flags.burnout_active ? 1.0f : 0.0f, 4.0f * dt);

    // Vignette & halftone screentone parameters
    uniforms_.vignette_strength    = std::clamp<float>(0.45f * uniforms_.slow_weight + 0.25f * uniforms_.zoom_weight, 0.0f, 0.85f);
    uniforms_.halftone_dot_density = 48.0f * uniforms_.zoom_weight;
    uniforms_.letterbox_frac       = 0.11f * uniforms_.zoom_weight;

    // Color grade tint (Slow = cool indigo/sepia, Mach = fiery orange-red, blended smoothly)
    float tr = 1.0f;
    float tg = 1.0f;
    float tb = 1.0f;
    if (uniforms_.slow_weight > 0.0f) {
        tr = tr * (1.0f - uniforms_.slow_weight) + 0.78f * uniforms_.slow_weight;
        tg = tg * (1.0f - uniforms_.slow_weight) + 0.82f * uniforms_.slow_weight;
        tb = tb * (1.0f - uniforms_.slow_weight) + 1.08f * uniforms_.slow_weight;
    }
    if (uniforms_.mach_weight > 0.0f) {
        tr = tr * (1.0f - uniforms_.mach_weight) + 1.20f * uniforms_.mach_weight;
        tg = tg * (1.0f - uniforms_.mach_weight) + 0.72f * uniforms_.mach_weight;
        tb = tb * (1.0f - uniforms_.mach_weight) + 0.45f * uniforms_.mach_weight;
    }
    uniforms_.tint_r = tr;
    uniforms_.tint_g = tg;
    uniforms_.tint_b = tb;

    // Film sprocket vertical scroll speed slows down in Slow, accelerates in Mach Speed
    const float scroll_speed = eff_mach ? 3.0f : (eff_slow ? 0.35f : 1.0f);
    uniforms_.sprocket_scroll_v = std::fmod(uniforms_.sprocket_scroll_v + scroll_speed * dt, 1.0f);

    // Decay existing afterimage ring buffer slots
    uint32_t live_ghosts = 0u;
    for (auto& g : ghosts_) {
        if (g.active) {
            g.opacity = std::max<float>(0.0f, g.opacity - 3.5f * dt);
            if (g.opacity <= 0.001f) {
                g.active  = false;
                g.opacity = 0.0f;
            } else {
                ++live_ghosts;
            }
        }
    }

    // Emit new fiery afterimage ghost while Mach Speed is active
    if (eff_mach) {
        auto& slot   = ghosts_[ghost_write_cursor_];
        const bool was_active = slot.active;
        slot.active  = true;
        slot.pos_x   = flags.hero_pos_x;
        slot.pos_y   = flags.hero_pos_y;
        slot.opacity = 0.85f;
        slot.tint_r  = 1.0f;
        slot.tint_g  = 0.35f;
        slot.tint_b  = 0.10f;
        if (!was_active) {
            ++live_ghosts;
        }
        ghost_write_cursor_ = (ghost_write_cursor_ + 1u) % kVfxToneAfterimageSlots;
    }

    uniforms_.active_ghost_count = live_ghosts;
    uniforms_.afterimage_alpha   = (live_ghosts > 0u) ? 0.75f : 0.0f;
    uniforms_.active_flag_bits =
        (eff_slow ? 0x01u : 0u) |
        (eff_mach ? 0x02u : 0u) |
        (eff_zoom ? 0x04u : 0u) |
        (flags.burnout_active ? 0x08u : 0u);
    uniforms_.frame_index = frame_index_;
    return uniforms_;
}

VfxToneSprocketLayout VjVfxScreentonePass::compute_sprocket_layout(
    uint32_t surface_w,
    uint32_t surface_h
) const noexcept {
    VfxToneSprocketLayout lay{};
    lay.surface_width  = surface_w;
    lay.surface_height = surface_h;
    if (surface_w == 0u || surface_h == 0u) {
        return lay;
    }

    // Film-strip sprockets sit safely along the left/right edges (scale proportionally on 16:9 / 21:9)
    const uint32_t strip_w = std::max<uint32_t>(24u, static_cast<uint32_t>(std::lround(static_cast<float>(surface_h) * 0.055f)));
    if (uniforms_.slow_weight > 0.01f) {
        lay.left_strip_width  = strip_w;
        lay.right_strip_width = strip_w;
        lay.right_strip_x     = (surface_w > strip_w) ? (surface_w - strip_w) : 0u;
        lay.sprocket_holes_y  = std::max<uint32_t>(6u, surface_h / 90u);
    }

    // Zoom In adds dramatic top/bottom cinema letterbox bars
    if (uniforms_.letterbox_frac > 0.001f) {
        const uint32_t bar_h   = static_cast<uint32_t>(std::lround(static_cast<float>(surface_h) * uniforms_.letterbox_frac));
        lay.top_letterbox_h    = bar_h;
        lay.bottom_letterbox_h = bar_h;
    }
    return lay;
}

std::array<float, 3u> VjVfxScreentonePass::evaluate_pixel_rgb(float r, float g, float b) const noexcept {
    const float tr = std::clamp<float>(r * uniforms_.tint_r, 0.0f, 1.0f);
    const float tg = std::clamp<float>(g * uniforms_.tint_g, 0.0f, 1.0f);
    const float tb = std::clamp<float>(b * uniforms_.tint_b, 0.0f, 1.0f);

    const float luma = 0.299f * tr + 0.587f * tg + 0.114f * tb;
    const float d    = uniforms_.burnout_desat;
    return {
        tr * (1.0f - d) + luma * d,
        tg * (1.0f - d) + luma * d,
        tb * (1.0f - d) + luma * d
    };
}

} // namespace vj::gfx
