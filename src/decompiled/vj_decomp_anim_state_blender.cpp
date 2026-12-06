#include "vj_decomp_anim_state_blender.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

void VjDecompAnimStateBlender::reset() noexcept {
    active_clip_        = {};
    prev_clip_          = {};
    current_frame_      = 0.0f;
    blend_weight_       = 1.0f;
    crossfade_duration_ = 0.0f;
    crossfade_elapsed_  = 0.0f;
    was_in_hit_window_  = false;
    tick_counter_       = 0ull;
    afterimage_ring_    = {};
    afterimage_head_    = 0u;
    afterimage_count_   = 0u;
    total_afterimages_  = 0ull;
}

void VjDecompAnimStateBlender::play_clip(
    const AnimBlendClip& clip,
    float crossfade_frames
) noexcept {
    prev_clip_          = active_clip_;
    active_clip_        = clip;
    if (active_clip_.duration_frames <= 0.0f) {
        active_clip_.duration_frames = 1.0f;
    }
    current_frame_      = 0.0f;
    was_in_hit_window_  = false;
    if (crossfade_frames > 0.0f) {
        crossfade_duration_ = crossfade_frames;
        crossfade_elapsed_  = 0.0f;
        blend_weight_       = 0.0f;
    } else {
        crossfade_duration_ = 0.0f;
        crossfade_elapsed_  = 0.0f;
        blend_weight_       = 1.0f;
    }
}

float VjDecompAnimStateBlender::scale_to_factor(AnimBlendVfxScale vfx_scale) noexcept {
    switch (vfx_scale) {
        case AnimBlendVfxScale::Slow:      return kSlowTimeScale;
        case AnimBlendVfxScale::MachSpeed: return kMachTimeScale;
        case AnimBlendVfxScale::Normal:
        default:                           return kNormalTimeScale;
    }
}

AnimBlendStepResult VjDecompAnimStateBlender::step_frame(
    AnimBlendVfxScale vfx_scale,
    float root_x,
    float root_y
) noexcept {
    tick_counter_ += 1ull;
    const float dt = scale_to_factor(vfx_scale);

    // Advance fractional clip timeline
    current_frame_ += dt;
    bool completed = false;
    if (current_frame_ >= active_clip_.duration_frames) {
        if (active_clip_.looping) {
            current_frame_ = std::fmod(current_frame_, active_clip_.duration_frames);
            was_in_hit_window_ = false;
        } else {
            current_frame_ = active_clip_.duration_frames;
            completed = true;
        }
    }

    // Advance crossfade weight strictly clamped to [0.0, 1.0]
    if (crossfade_duration_ > 0.0f && blend_weight_ < 1.0f) {
        crossfade_elapsed_ += dt;
        blend_weight_ = std::clamp<float>(crossfade_elapsed_ / crossfade_duration_, 0.0f, 1.0f);
    } else {
        blend_weight_ = 1.0f;
    }

    // Attack active-frame hit window evaluation
    const bool has_window = (active_clip_.hit_end_frame > active_clip_.hit_start_frame);
    const bool in_window = has_window &&
                           (current_frame_ >= active_clip_.hit_start_frame) &&
                           (current_frame_ <= active_clip_.hit_end_frame);
    const bool entered = in_window && !was_in_hit_window_;
    was_in_hit_window_ = in_window;

    // Decay existing afterimage alpha and push new snapshot during Mach Speed
    for (size_t i = 0u; i < afterimage_count_; ++i) {
        afterimage_ring_[i].alpha = std::max<float>(0.0f, afterimage_ring_[i].alpha - 0.12f);
    }

    bool pushed = false;
    if (vfx_scale == AnimBlendVfxScale::MachSpeed) {
        push_afterimage(root_x, root_y);
        pushed = true;
    }

    AnimBlendStepResult res{};
    res.active_clip_id     = active_clip_.clip_id;
    res.prev_clip_id       = prev_clip_.clip_id;
    res.current_frame      = current_frame_;
    res.blend_weight       = blend_weight_;
    res.effective_dt       = dt;
    res.in_hit_window      = in_window;
    res.hit_window_entered = entered;
    res.clip_completed     = completed;
    res.afterimage_pushed  = pushed;
    return res;
}

void VjDecompAnimStateBlender::push_afterimage(float root_x, float root_y) noexcept {
    AnimBlendPoseSnapshot snap{};
    snap.clip_id       = active_clip_.clip_id;
    snap.clip_frame    = current_frame_;
    snap.root_x        = root_x;
    snap.root_y        = root_y;
    snap.alpha         = 1.0f;
    snap.captured_tick = tick_counter_;

    afterimage_ring_[afterimage_head_] = snap;
    afterimage_head_ = (afterimage_head_ + 1u) % kAfterimageRingCapacity;
    if (afterimage_count_ < kAfterimageRingCapacity) {
        afterimage_count_ += 1u;
    }
    total_afterimages_ += 1ull;
}

std::vector<AnimBlendPoseSnapshot> VjDecompAnimStateBlender::afterimage_snapshots() const {
    std::vector<AnimBlendPoseSnapshot> out;
    out.reserve(afterimage_count_);
    if (afterimage_count_ == 0u) {
        return out;
    }
    const size_t oldest = (afterimage_count_ == kAfterimageRingCapacity) ? afterimage_head_ : 0u;
    for (size_t i = 0u; i < afterimage_count_; ++i) {
        out.push_back(afterimage_ring_[(oldest + i) % kAfterimageRingCapacity]);
    }
    return out;
}

} // namespace vj::decompiled
