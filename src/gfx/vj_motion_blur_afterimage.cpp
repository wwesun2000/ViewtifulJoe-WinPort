#include "vj_motion_blur_afterimage.hpp"

#include <algorithm>
#include <cmath>

namespace vj::gfx {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

} // namespace

void VjMotionBlurAfterimage::reset() noexcept {
    ring_            = {};
    write_head_      = 0u;
    tick_            = 0ull;
    ghosts_spawned_  = 0ull;
    ghosts_expired_  = 0ull;
    speedline_phase_ = 0.0f;
    paused_          = false;
}

void VjMotionBlurAfterimage::step_frame(
    MotionTrailVfxMode mode,
    float actor_x,
    float actor_y
) noexcept {
    if (paused_) {
        return; // Pause retains exact ghost alpha & speedline phase
    }

    tick_ += 1ull;
    const float decay = (mode == MotionTrailVfxMode::Slow) ? kDecayRateSlow : kDecayRateNormal;

    for (auto& slot : ring_) {
        if (!slot.active) {
            continue;
        }
        slot.alpha -= decay;
        if (slot.alpha <= 0.0f) {
            slot.active = false;
            slot.alpha  = 0.0f;
            ghosts_expired_ += 1ull;
        }
    }

    if (mode == MotionTrailVfxMode::MachSpeed || mode == MotionTrailVfxMode::MachZoom) {
        spawn_crimson_ghost(actor_x, actor_y);
    }

    if (mode == MotionTrailVfxMode::ZoomIn || mode == MotionTrailVfxMode::MachZoom) {
        const float phase_step = (mode == MotionTrailVfxMode::MachZoom) ? 0.25f : 0.12f;
        speedline_phase_ = std::fmod(speedline_phase_ + phase_step, kTwoPi);
    }
}

void VjMotionBlurAfterimage::spawn_crimson_ghost(float actor_x, float actor_y) noexcept {
    MotionTrailGhostSlot slot{};
    slot.active    = true;
    slot.world_x   = actor_x;
    slot.world_y   = actor_y;
    slot.alpha     = 0.85f;
    slot.tint_r    = 1.0f;
    slot.tint_g    = 0.18f;
    slot.tint_b    = 0.12f;
    slot.born_tick = tick_;

    ring_[write_head_] = slot;
    write_head_ = (write_head_ + 1u) % kGhostRingCapacity;
    ghosts_spawned_ += 1ull;
}

std::vector<MotionTrailGhostSlot> VjMotionBlurAfterimage::active_ghosts() const {
    std::vector<MotionTrailGhostSlot> out;
    out.reserve(kGhostRingCapacity);
    for (size_t i = 0u; i < kGhostRingCapacity; ++i) {
        const auto& slot = ring_[(write_head_ + i) % kGhostRingCapacity];
        if (slot.active) {
            out.push_back(slot);
        }
    }
    return out;
}

std::vector<MotionTrailSpeedlineRay> VjMotionBlurAfterimage::build_zoom_speedlines(
    MotionTrailVfxMode mode,
    uint32_t viewport_w,
    uint32_t viewport_h,
    uint32_t ray_count
) const {
    std::vector<MotionTrailSpeedlineRay> rays;
    if ((mode != MotionTrailVfxMode::ZoomIn && mode != MotionTrailVfxMode::MachZoom) ||
        viewport_w == 0u || viewport_h == 0u || ray_count == 0u) {
        return rays;
    }

    const float aspect = static_cast<float>(viewport_w) / static_cast<float>(viewport_h);
    const float inv_aspect = 1.0f / std::max<float>(0.25f, aspect);
    const float inner_r = 0.52f;
    const float outer_r = 1.35f;

    rays.reserve(ray_count);
    for (uint32_t i = 0u; i < ray_count; ++i) {
        const float angle = speedline_phase_ + (kTwoPi * static_cast<float>(i)) / static_cast<float>(ray_count);
        const float ca = std::cos(angle);
        const float sa = std::sin(angle);

        // Compensate horizontal NDC by inv_aspect so screen-space radial circle stays symmetric
        MotionTrailSpeedlineRay ray{};
        ray.inner_ndc_x = ca * inner_r * inv_aspect;
        ray.inner_ndc_y = sa * inner_r;
        ray.outer_ndc_x = ca * outer_r * inv_aspect;
        ray.outer_ndc_y = sa * outer_r;
        ray.alpha       = (mode == MotionTrailVfxMode::MachZoom) ? 0.95f : 0.78f;
        rays.push_back(ray);
    }
    return rays;
}

MotionTrailStats VjMotionBlurAfterimage::stats() const noexcept {
    size_t active_cnt = 0u;
    for (const auto& s : ring_) {
        if (s.active) {
            active_cnt += 1u;
        }
    }
    MotionTrailStats st{};
    st.active_ghost_count = active_cnt;
    st.ghosts_spawned     = ghosts_spawned_;
    st.ghosts_expired     = ghosts_expired_;
    st.speedline_phase    = speedline_phase_;
    st.paused             = paused_;
    return st;
}

} // namespace vj::gfx
