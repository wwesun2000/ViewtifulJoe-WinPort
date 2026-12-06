#include "vj_decomp_camera_director.hpp"

#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kPi = 3.14159265358979323846f;

float clamp_float(float v, float lo, float hi) noexcept {
    if (v < lo) {
        return lo;
    }
    if (v > hi) {
        return hi;
    }
    return v;
}

float smooth_lerp(float current, float target, float rate, float dt) noexcept {
    const float alpha = clamp_float(1.0f - std::exp(-rate * dt), 0.0f, 1.0f);
    return current + (target - current) * alpha;
}

} // namespace

float camera_aspect_ratio_value(CameraAspectPreset preset) noexcept {
    switch (preset) {
        case CameraAspectPreset::Standard4x3:    return 4.0f / 3.0f;
        case CameraAspectPreset::Widescreen16x9: return 16.0f / 9.0f;
        case CameraAspectPreset::Ultrawide21x9:  return 21.0f / 9.0f;
    }
    return 16.0f / 9.0f;
}

float compute_half_visible_height(float fovy_deg, float distance_z) noexcept {
    const float safe_fovy = clamp_float(fovy_deg, 5.0f, 140.0f);
    const float safe_dist = (distance_z > 0.1f) ? distance_z : 0.1f;
    const float half_rad = (safe_fovy * 0.5f) * (kPi / 180.0f);
    return safe_dist * std::tan(half_rad);
}

float compute_half_visible_width(float fovy_deg, float distance_z, float aspect_ratio) noexcept {
    const float safe_aspect = (aspect_ratio > 0.25f) ? aspect_ratio : 0.25f;
    return compute_half_visible_height(fovy_deg, distance_z) * safe_aspect;
}

CameraDirectorModel::CameraDirectorModel() noexcept
    : config_{},
      bounds_{},
      current_distance_z_(config_.normal_distance_z),
      current_fovy_deg_(config_.normal_fovy_deg) {}

CameraDirectorModel::CameraDirectorModel(
    const CameraDirectorConfig& config,
    const ArenaCameraBounds& bounds) noexcept
    : config_(config),
      bounds_(bounds),
      current_distance_z_(config.normal_distance_z),
      current_fovy_deg_(config.normal_fovy_deg) {}

void CameraDirectorModel::reset(float initial_x, float initial_y) noexcept {
    base_x_ = initial_x;
    base_y_ = initial_y;
    current_distance_z_ = config_.normal_distance_z;
    current_fovy_deg_ = config_.normal_fovy_deg;
    current_look_ahead_ = 0.0f;
    shake_amplitude_ = 0.0f;
    hit_stop_frames_remaining_ = 0u;
    frame_count_ = 0u;
}

void CameraDirectorModel::set_aspect_preset(CameraAspectPreset preset) noexcept {
    config_.aspect_preset = preset;
}

void CameraDirectorModel::set_arena_bounds(const ArenaCameraBounds& bounds) noexcept {
    bounds_ = bounds;
}

void CameraDirectorModel::trigger_hit_stop_shake(float amplitude, uint32_t hit_stop_frames) noexcept {
    const float clamped_amp = clamp_float(amplitude, 0.0f, config_.shake_amplitude_cap);
    if (clamped_amp > shake_amplitude_) {
        shake_amplitude_ = clamped_amp;
    }
    if (hit_stop_frames > hit_stop_frames_remaining_) {
        hit_stop_frames_remaining_ = hit_stop_frames;
    }
}

CameraFrameOutput CameraDirectorModel::step_frame(const CameraFrameInput& input) noexcept {
    CameraFrameOutput out{};
    ++frame_count_;
    out.frame_index = frame_count_;

    const float dt = config_.fixed_dt_seconds;
    const float aspect = camera_aspect_ratio_value(config_.aspect_preset);

    // 1. Hit-stop freeze gate vs. smooth arena tracking & Zoom-In FOV tightening
    if (hit_stop_frames_remaining_ > 0u) {
        out.in_hit_stop = true;
        --hit_stop_frames_remaining_;
    } else {
        const float target_fovy = input.zoom_in_active ? config_.zoom_in_fovy_deg : config_.normal_fovy_deg;
        const float target_dist = input.zoom_in_active ? config_.zoom_in_distance_z : config_.normal_distance_z;
        current_fovy_deg_ = smooth_lerp(current_fovy_deg_, target_fovy, config_.fov_smoothing, dt);
        current_distance_z_ = smooth_lerp(current_distance_z_, target_dist, config_.fov_smoothing, dt);

        const float facing_sign = (input.facing_dir < 0) ? -1.0f : 1.0f;
        float desired_lead = facing_sign * config_.look_ahead_distance +
                             input.player_vel_x * config_.velocity_lead_factor;
        if (input.zoom_in_active) {
            desired_lead *= 0.35f; // tighten spotlight framing around Joe during Zoom-In
        }
        desired_lead = clamp_float(desired_lead, -config_.look_ahead_cap, config_.look_ahead_cap);
        current_look_ahead_ = smooth_lerp(current_look_ahead_, desired_lead, config_.position_smoothing, dt);

        float target_x = input.player_x + current_look_ahead_;
        if (input.has_enemy_focus && !input.zoom_in_active) {
            target_x = 0.70f * target_x + 0.30f * input.enemy_focus_x;
        }
        const float target_y = clamp_float(input.player_y, bounds_.floor_y, bounds_.ceiling_y);

        base_x_ = smooth_lerp(base_x_, target_x, config_.position_smoothing, dt);
        base_y_ = smooth_lerp(base_y_, target_y, config_.position_smoothing, dt);
    }

    // 2. Compute frustum footprint & 16:9 / 21:9 horizontal world-clamp safeguards
    const float half_h = compute_half_visible_height(current_fovy_deg_, current_distance_z_);
    const float half_w = half_h * aspect;
    const float safe_margin = (bounds_.edge_safe_margin > 0.0f) ? bounds_.edge_safe_margin : 0.0f;

    const float min_center_x = bounds_.left_x + half_w + safe_margin;
    const float max_center_x = bounds_.right_x - half_w - safe_margin;

    float clamped_x = base_x_;
    if (min_center_x >= max_center_x) {
        clamped_x = 0.5f * (bounds_.left_x + bounds_.right_x);
        out.ultrawide_center_locked = true;
    } else {
        if (clamped_x < min_center_x) {
            clamped_x = min_center_x;
            out.clamped_left = true;
        } else if (clamped_x > max_center_x) {
            clamped_x = max_center_x;
            out.clamped_right = true;
        }
    }
    base_x_ = clamped_x;

    // 3. Deterministic hit-stop shake offset & exponential decay
    float shake_x = 0.0f;
    float shake_y = 0.0f;
    if (shake_amplitude_ > 1e-4f) {
        const float phase = static_cast<float>(frame_count_) * 1.91f;
        shake_x = shake_amplitude_ * std::sin(phase);
        shake_y = shake_amplitude_ * std::cos(phase * 1.37f) * 0.65f;
        if (!out.in_hit_stop) {
            shake_amplitude_ *= config_.shake_decay_per_frame;
            if (shake_amplitude_ <= 1e-4f) {
                shake_amplitude_ = 0.0f;
            }
        }
    }

    // Keep shake within hard arena boundaries when arena is wider than viewport
    float final_x = clamped_x + shake_x;
    if (!out.ultrawide_center_locked) {
        const float hard_min_x = bounds_.left_x + half_w;
        const float hard_max_x = bounds_.right_x - half_w;
        final_x = clamp_float(final_x, hard_min_x, hard_max_x);
        shake_x = final_x - clamped_x;
    }

    const float fov_span = config_.normal_fovy_deg - config_.zoom_in_fovy_deg;
    float vignette = 0.0f;
    if (fov_span > 1e-3f) {
        vignette = clamp_float((config_.normal_fovy_deg - current_fovy_deg_) / fov_span, 0.0f, 1.0f);
    }

    out.camera_x = final_x;
    out.camera_y = base_y_ + shake_y;
    out.camera_z = current_distance_z_;
    out.fovy_deg = current_fovy_deg_;
    out.aspect_ratio = aspect;
    out.half_visible_width = half_w;
    out.half_visible_height = half_h;
    out.visible_left_x = final_x - half_w;
    out.visible_right_x = final_x + half_w;
    out.shake_offset_x = shake_x;
    out.shake_offset_y = shake_y;
    out.spotlight_vignette = vignette;
    return out;
}

} // namespace vj::decompiled
