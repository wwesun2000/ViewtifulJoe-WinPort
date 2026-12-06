#pragma once

#include <cstdint>

namespace vj::decompiled {

enum class CameraAspectPreset : uint8_t {
    Standard4x3    = 0u,
    Widescreen16x9 = 1u,
    Ultrawide21x9  = 2u
};

struct ArenaCameraBounds {
    float left_x = -60.0f;
    float right_x = 60.0f;
    float floor_y = 0.0f;
    float ceiling_y = 24.0f;
    float edge_safe_margin = 0.5f;
};

struct CameraDirectorConfig {
    float normal_fovy_deg = 50.0f;
    float zoom_in_fovy_deg = 28.0f;
    float normal_distance_z = 18.0f;
    float zoom_in_distance_z = 12.0f;
    float look_ahead_distance = 3.5f;
    float velocity_lead_factor = 0.25f;
    float look_ahead_cap = 5.0f;
    float position_smoothing = 8.0f;
    float fov_smoothing = 12.0f;
    float shake_decay_per_frame = 0.84f;
    float shake_amplitude_cap = 1.25f;
    float fixed_dt_seconds = 1.0f / 60.0f;
    CameraAspectPreset aspect_preset = CameraAspectPreset::Widescreen16x9;
};

struct CameraFrameInput {
    float player_x = 0.0f;
    float player_y = 2.0f;
    float player_vel_x = 0.0f;
    int8_t facing_dir = 1; // +1 right, -1 left
    bool zoom_in_active = false;
    bool has_enemy_focus = false;
    float enemy_focus_x = 0.0f;
};

struct CameraFrameOutput {
    uint64_t frame_index = 0u;
    float camera_x = 0.0f;
    float camera_y = 0.0f;
    float camera_z = 18.0f;
    float fovy_deg = 50.0f;
    float aspect_ratio = 16.0f / 9.0f;
    float half_visible_width = 0.0f;
    float half_visible_height = 0.0f;
    float visible_left_x = 0.0f;
    float visible_right_x = 0.0f;
    float shake_offset_x = 0.0f;
    float shake_offset_y = 0.0f;
    float spotlight_vignette = 0.0f;
    bool clamped_left = false;
    bool clamped_right = false;
    bool ultrawide_center_locked = false;
    bool in_hit_stop = false;
};

[[nodiscard]] float camera_aspect_ratio_value(CameraAspectPreset preset) noexcept;
[[nodiscard]] float compute_half_visible_height(float fovy_deg, float distance_z) noexcept;
[[nodiscard]] float compute_half_visible_width(float fovy_deg, float distance_z, float aspect_ratio) noexcept;

class CameraDirectorModel {
public:
    CameraDirectorModel() noexcept;
    CameraDirectorModel(const CameraDirectorConfig& config, const ArenaCameraBounds& bounds) noexcept;

    void reset(float initial_x = 0.0f, float initial_y = 2.0f) noexcept;
    void set_aspect_preset(CameraAspectPreset preset) noexcept;
    void set_arena_bounds(const ArenaCameraBounds& bounds) noexcept;
    void trigger_hit_stop_shake(float amplitude, uint32_t hit_stop_frames) noexcept;

    [[nodiscard]] CameraFrameOutput step_frame(const CameraFrameInput& input) noexcept;

    [[nodiscard]] const CameraDirectorConfig& config() const noexcept { return config_; }
    [[nodiscard]] const ArenaCameraBounds& bounds() const noexcept { return bounds_; }
    [[nodiscard]] float current_fovy_deg() const noexcept { return current_fovy_deg_; }
    [[nodiscard]] float current_shake_amplitude() const noexcept { return shake_amplitude_; }
    [[nodiscard]] uint32_t hit_stop_frames_remaining() const noexcept { return hit_stop_frames_remaining_; }
    [[nodiscard]] uint64_t frame_count() const noexcept { return frame_count_; }

private:
    CameraDirectorConfig config_{};
    ArenaCameraBounds bounds_{};
    float base_x_ = 0.0f;
    float base_y_ = 2.0f;
    float current_distance_z_ = 18.0f;
    float current_fovy_deg_ = 50.0f;
    float current_look_ahead_ = 0.0f;
    float shake_amplitude_ = 0.0f;
    uint32_t hit_stop_frames_remaining_ = 0u;
    uint64_t frame_count_ = 0u;
};

} // namespace vj::decompiled
