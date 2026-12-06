#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vj::runtime {

// -1.5 dBFS linear threshold: 10^(-1.5 / 20) = 0.84139514f
inline constexpr float kVjV3SoftKneeThresholdLinear = 0.84139514f;
inline constexpr uint32_t kVjV3UnderrunRampSamples = 128u;
inline constexpr uint32_t kVjV3AxSubframeStereoFrames = 160u;

enum class VjV3DodgeIntent : uint8_t {
    None = 0u,
    DodgeHighDown = 1u, // VJ01/06: duck underneath high skull attack (stick_y < 0)
    DodgeLowUp = 2u     // VJ02/06: hop over low skull sweep (stick_y > 0)
};

struct VjV3DodgeAxisConfig {
    float radial_deadzone = 0.16f;
    float vertical_dodge_engage = 0.55f;
    float horizontal_suppress_cone_ratio = 0.42f; // |x| <= ratio * |y| snaps X to 0 during vertical dodge
    float horizontal_run_cardinal_cone_ratio = 0.28f; // |y| <= ratio * |x| snaps Y to 0 during horizontal run
    int8_t max_axis_output = 127;
};

struct VjV3DodgeFilterOutput {
    int8_t stick_x = 0;
    int8_t stick_y = 0;
    VjV3DodgeIntent dodge_intent = VjV3DodgeIntent::None;
    bool horizontal_suppressed_for_dodge = false;
    bool vertical_suppressed_for_run = false;
    bool inside_deadzone = true;
};

class VjV3DodgeAxisFilter {
public:
    explicit VjV3DodgeAxisFilter(const VjV3DodgeAxisConfig& config = VjV3DodgeAxisConfig{}) noexcept;

    [[nodiscard]] const VjV3DodgeAxisConfig& config() const noexcept { return config_; }
    void configure(const VjV3DodgeAxisConfig& config) noexcept { config_ = config; }

    [[nodiscard]] VjV3DodgeFilterOutput filter_raw_i16(int16_t raw_x, int16_t raw_y) const noexcept;
    [[nodiscard]] VjV3DodgeFilterOutput filter_normalized(float norm_x, float norm_y) const noexcept;

private:
    VjV3DodgeAxisConfig config_{};
};

struct VjV3VfxTriggerConfig {
    uint8_t analog_deadzone = 18u;
    uint8_t analog_saturation = 240u;
    uint8_t engage_threshold = 160u;  // Schmitt-trigger high threshold (Slow L / Mach R on)
    uint8_t release_threshold = 110u; // Schmitt-trigger low threshold (Slow L / Mach R off)
    float curve_gamma = 1.35f;        // Progressive shaping exponent
};

struct VjV3VfxTriggerOutput {
    uint8_t shaped_left_l = 0u;
    uint8_t shaped_right_r = 0u;
    bool slow_l_digital = false;
    bool mach_r_digital = false;
    bool hysteresis_held_l = false;
    bool hysteresis_held_r = false;
};

class VjV3VfxTriggerCurve {
public:
    explicit VjV3VfxTriggerCurve(const VjV3VfxTriggerConfig& config = VjV3VfxTriggerConfig{}) noexcept;

    [[nodiscard]] const VjV3VfxTriggerConfig& config() const noexcept { return config_; }
    void configure(const VjV3VfxTriggerConfig& config) noexcept;
    void reset() noexcept;

    [[nodiscard]] uint8_t shape_analog_value(uint8_t raw_value) const noexcept;

    // Evaluates analog triggers + optional keyboard digital overrides with hysteresis.
    [[nodiscard]] VjV3VfxTriggerOutput evaluate(
        uint8_t raw_left_l,
        uint8_t raw_right_r,
        bool keyboard_slow_l = false,
        bool keyboard_mach_r = false
    ) noexcept;

    [[nodiscard]] bool is_slow_l_engaged() const noexcept { return slow_l_engaged_; }
    [[nodiscard]] bool is_mach_r_engaged() const noexcept { return mach_r_engaged_; }

private:
    VjV3VfxTriggerConfig config_{};
    bool slow_l_engaged_ = false;
    bool mach_r_engaged_ = false;
};

struct VjV3AudioLimiterConfig {
    float soft_knee_linear = kVjV3SoftKneeThresholdLinear; // -1.5 dBFS default
    float ceiling_linear = 0.995f;
    uint32_t underrun_ramp_samples = kVjV3UnderrunRampSamples; // 128 samples default
};

struct VjV3AudioLimiterStats {
    uint64_t stereo_frames_processed = 0ull;
    uint64_t samples_soft_limited = 0ull;
    uint64_t non_finite_sanitized = 0ull;
    uint64_t underrun_ramps_triggered = 0ull;
    float peak_input_abs = 0.0f;
    float peak_output_abs = 0.0f;
};

class VjV3AudioSoftLimiter {
public:
    explicit VjV3AudioSoftLimiter(const VjV3AudioLimiterConfig& config = VjV3AudioLimiterConfig{}) noexcept;

    [[nodiscard]] const VjV3AudioLimiterConfig& config() const noexcept { return config_; }
    [[nodiscard]] const VjV3AudioLimiterStats& stats() const noexcept { return stats_; }
    void reset() noexcept;

    // Pure sample soft-clipping transfer function: strictly linear below soft_knee_linear,
    // smooth tanh knee compression above soft_knee_linear bounded below ceiling_linear.
    [[nodiscard]] float soft_limit_sample(float x, bool* out_limited = nullptr, bool* out_sanitized = nullptr) const noexcept;

    // Processes interleaved stereo float32 PCM in-place (frame_count stereo pairs = 2 * frame_count floats).
    void process_stereo_float(float* interleaved_stereo, size_t frame_count) noexcept;

    // Processes interleaved stereo int16 PCM in-place (frame_count stereo pairs = 2 * frame_count int16s).
    void process_stereo_int16(int16_t* interleaved_stereo, size_t frame_count) noexcept;

    // Generates a click-free 128-sample ramp-down from the last output sample to 0.0 on AX underrun,
    // and arms automatic 128-sample ramp-up when valid audio resumes.
    void generate_underrun_fade_out_int16(int16_t* out_interleaved_stereo, size_t frame_count) noexcept;
    void generate_underrun_fade_out_float(float* out_interleaved_stereo, size_t frame_count) noexcept;

    [[nodiscard]] bool is_recovery_ramp_armed() const noexcept { return recovery_ramp_remaining_ > 0u; }

private:
    VjV3AudioLimiterConfig config_{};
    VjV3AudioLimiterStats stats_{};
    float last_out_l_ = 0.0f;
    float last_out_r_ = 0.0f;
    uint32_t recovery_ramp_remaining_ = 0u;
    uint32_t recovery_ramp_total_ = kVjV3UnderrunRampSamples;
};

struct VjV3GuardConfig {
    // Default Read-Only Shadow Mode per HOST_RUNTIME_SAFETY.
    bool shadow_observation_only = true;
    VjV3DodgeAxisConfig dodge_cfg{};
    VjV3VfxTriggerConfig trigger_cfg{};
    VjV3AudioLimiterConfig audio_cfg{};
};

struct VjV3GuardTelemetrySnapshot {
    bool shadow_mode_active = true;
    VjV3DodgeFilterOutput dodge_output{};
    VjV3VfxTriggerOutput trigger_output{};
    VjV3AudioLimiterStats audio_stats{};
};

class VjV3PlayabilityInputAudioGuard {
public:
    explicit VjV3PlayabilityInputAudioGuard(const VjV3GuardConfig& config = VjV3GuardConfig{}) noexcept;

    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_observation_only; }
    [[nodiscard]] const VjV3GuardConfig& config() const noexcept { return config_; }
    void reset() noexcept;

    // Evaluates input + audio guard. In default Read-Only Shadow Mode, caller buffers
    // are strictly observed and NEVER mutated. When shadow_observation_only == false,
    // stereo_pcm is soft-limited in-place and output stick/triggers are returned in telemetry.
    [[nodiscard]] VjV3GuardTelemetrySnapshot process_frame(
        int16_t raw_stick_x,
        int16_t raw_stick_y,
        uint8_t raw_trigger_l,
        uint8_t raw_trigger_r,
        bool key_slow_l,
        bool key_mach_r,
        int16_t* stereo_pcm,
        size_t stereo_frame_count,
        bool audio_underrun_detected = false
    ) noexcept;

private:
    VjV3GuardConfig config_{};
    VjV3DodgeAxisFilter dodge_filter_{};
    VjV3VfxTriggerCurve trigger_curve_{};
    VjV3AudioSoftLimiter audio_limiter_{};
};

} // namespace vj::runtime
