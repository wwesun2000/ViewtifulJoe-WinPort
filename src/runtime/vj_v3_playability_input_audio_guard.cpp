#include "vj_v3_playability_input_audio_guard.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {
namespace {

inline float vj_v3_clamp_f(float v, float lo, float hi) noexcept {
    if (!std::isfinite(v)) {
        return 0.0f;
    }
    return (std::clamp)(v, lo, hi);
}

inline int8_t vj_v3_norm_to_i8(float v, int8_t max_out) noexcept {
    const float clamped = vj_v3_clamp_f(v, -1.0f, 1.0f);
    const float scaled = std::round(clamped * static_cast<float>(max_out));
    const int iv = static_cast<int>(scaled);
    const int lim = static_cast<int>(max_out);
    return static_cast<int8_t>((std::clamp)(iv, -lim, lim));
}

inline int16_t vj_v3_float_to_i16(float s) noexcept {
    const float clamped = vj_v3_clamp_f(s, -1.0f, 1.0f);
    const float scaled = std::round(clamped * 32767.0f);
    const int iv = static_cast<int>(scaled);
    return static_cast<int16_t>((std::clamp)(iv, -32767, 32767));
}

} // namespace

// ---------------------------------------------------------------------------
// VjV3DodgeAxisFilter
// ---------------------------------------------------------------------------

VjV3DodgeAxisFilter::VjV3DodgeAxisFilter(const VjV3DodgeAxisConfig& config) noexcept
    : config_(config) {}

VjV3DodgeFilterOutput VjV3DodgeAxisFilter::filter_raw_i16(int16_t raw_x, int16_t raw_y) const noexcept {
    const float nx = (raw_x < 0)
        ? (static_cast<float>(raw_x) / 32768.0f)
        : (static_cast<float>(raw_x) / 32767.0f);
    const float ny = (raw_y < 0)
        ? (static_cast<float>(raw_y) / 32768.0f)
        : (static_cast<float>(raw_y) / 32767.0f);
    return filter_normalized(nx, ny);
}

VjV3DodgeFilterOutput VjV3DodgeAxisFilter::filter_normalized(float norm_x, float norm_y) const noexcept {
    VjV3DodgeFilterOutput out{};
    const float x = vj_v3_clamp_f(norm_x, -1.0f, 1.0f);
    const float y = vj_v3_clamp_f(norm_y, -1.0f, 1.0f);
    const float dz = vj_v3_clamp_f(config_.radial_deadzone, 0.0f, 0.90f);

    const float mag = std::sqrt(x * x + y * y);
    if (mag <= dz || mag <= 1e-6f) {
        out.inside_deadzone = true;
        return out;
    }

    out.inside_deadzone = false;
    const float rescaled_mag = (std::min)(1.0f, (mag - dz) / (1.0f - dz));
    const float ux = x / mag;
    const float uy = y / mag;
    float out_x = ux * rescaled_mag;
    float out_y = uy * rescaled_mag;

    const float abs_x = std::fabs(out_x);
    const float abs_y = std::fabs(out_y);

    // 1. Vertical dodge intent separation (prevents horizontal drift or unintended jump diagonal).
    if (abs_y >= config_.vertical_dodge_engage &&
        abs_x <= abs_y * config_.horizontal_suppress_cone_ratio) {
        out_x = 0.0f;
        out.horizontal_suppressed_for_dodge = true;
        out.dodge_intent = (out_y < 0.0f)
            ? VjV3DodgeIntent::DodgeHighDown
            : VjV3DodgeIntent::DodgeLowUp;
    } else if (abs_x >= 0.30f && abs_y <= abs_x * config_.horizontal_run_cardinal_cone_ratio) {
        // 2. Horizontal run cardinal snap (prevents accidental crouch/up-dodge while running).
        out_y = 0.0f;
        out.vertical_suppressed_for_run = true;
        out.dodge_intent = VjV3DodgeIntent::None;
    }

    out.stick_x = vj_v3_norm_to_i8(out_x, config_.max_axis_output);
    out.stick_y = vj_v3_norm_to_i8(out_y, config_.max_axis_output);
    return out;
}

// ---------------------------------------------------------------------------
// VjV3VfxTriggerCurve
// ---------------------------------------------------------------------------

VjV3VfxTriggerCurve::VjV3VfxTriggerCurve(const VjV3VfxTriggerConfig& config) noexcept {
    configure(config);
}

void VjV3VfxTriggerCurve::configure(const VjV3VfxTriggerConfig& config) noexcept {
    config_ = config;
    if (config_.analog_saturation <= config_.analog_deadzone) {
        config_.analog_saturation = static_cast<uint8_t>((std::min)(255, static_cast<int>(config_.analog_deadzone) + 1));
    }
    if (config_.release_threshold >= config_.engage_threshold) {
        config_.release_threshold = (config_.engage_threshold > 10u)
            ? static_cast<uint8_t>(config_.engage_threshold - 10u)
            : 0u;
    }
    if (!std::isfinite(config_.curve_gamma) || config_.curve_gamma < 0.25f || config_.curve_gamma > 4.0f) {
        config_.curve_gamma = 1.35f;
    }
}

void VjV3VfxTriggerCurve::reset() noexcept {
    slow_l_engaged_ = false;
    mach_r_engaged_ = false;
}

uint8_t VjV3VfxTriggerCurve::shape_analog_value(uint8_t raw_value) const noexcept {
    if (raw_value <= config_.analog_deadzone) {
        return 0u;
    }
    if (raw_value >= config_.analog_saturation) {
        return 255u;
    }
    const float span = static_cast<float>(config_.analog_saturation - config_.analog_deadzone);
    const float t = static_cast<float>(raw_value - config_.analog_deadzone) / span;
    const float shaped = std::pow(vj_v3_clamp_f(t, 0.0f, 1.0f), config_.curve_gamma);
    const int iv = static_cast<int>(std::round(shaped * 255.0f));
    return static_cast<uint8_t>((std::clamp)(iv, 0, 255));
}

VjV3VfxTriggerOutput VjV3VfxTriggerCurve::evaluate(
    uint8_t raw_left_l,
    uint8_t raw_right_r,
    bool keyboard_slow_l,
    bool keyboard_mach_r
) noexcept {
    VjV3VfxTriggerOutput out{};

    const uint8_t shaped_l = keyboard_slow_l ? 255u : shape_analog_value(raw_left_l);
    const uint8_t shaped_r = keyboard_mach_r ? 255u : shape_analog_value(raw_right_r);

    // Schmitt-trigger hysteresis for Slow (L)
    if (keyboard_slow_l) {
        slow_l_engaged_ = true;
    } else if (!slow_l_engaged_) {
        if (shaped_l >= config_.engage_threshold) {
            slow_l_engaged_ = true;
        }
    } else {
        if (shaped_l <= config_.release_threshold) {
            slow_l_engaged_ = false;
        } else if (shaped_l < config_.engage_threshold) {
            out.hysteresis_held_l = true;
        }
    }

    // Schmitt-trigger hysteresis for Mach Speed (R)
    if (keyboard_mach_r) {
        mach_r_engaged_ = true;
    } else if (!mach_r_engaged_) {
        if (shaped_r >= config_.engage_threshold) {
            mach_r_engaged_ = true;
        }
    } else {
        if (shaped_r <= config_.release_threshold) {
            mach_r_engaged_ = false;
        } else if (shaped_r < config_.engage_threshold) {
            out.hysteresis_held_r = true;
        }
    }

    out.shaped_left_l = shaped_l;
    out.shaped_right_r = shaped_r;
    out.slow_l_digital = slow_l_engaged_;
    out.mach_r_digital = mach_r_engaged_;
    return out;
}

// ---------------------------------------------------------------------------
// VjV3AudioSoftLimiter
// ---------------------------------------------------------------------------

VjV3AudioSoftLimiter::VjV3AudioSoftLimiter(const VjV3AudioLimiterConfig& config) noexcept
    : config_(config) {
    config_.soft_knee_linear = vj_v3_clamp_f(config_.soft_knee_linear, 0.50f, 0.98f);
    config_.ceiling_linear = vj_v3_clamp_f(config_.ceiling_linear, config_.soft_knee_linear + 0.01f, 0.9999f);
    if (config_.underrun_ramp_samples == 0u) {
        config_.underrun_ramp_samples = kVjV3UnderrunRampSamples;
    }
    recovery_ramp_total_ = config_.underrun_ramp_samples;
}

void VjV3AudioSoftLimiter::reset() noexcept {
    stats_ = VjV3AudioLimiterStats{};
    last_out_l_ = 0.0f;
    last_out_r_ = 0.0f;
    recovery_ramp_remaining_ = 0u;
    recovery_ramp_total_ = config_.underrun_ramp_samples;
}

float VjV3AudioSoftLimiter::soft_limit_sample(
    float x,
    bool* out_limited,
    bool* out_sanitized
) const noexcept {
    if (out_limited) {
        *out_limited = false;
    }
    if (out_sanitized) {
        *out_sanitized = false;
    }
    if (!std::isfinite(x)) {
        if (out_sanitized) {
            *out_sanitized = true;
        }
        return 0.0f;
    }
    const float ax = std::fabs(x);
    if (ax <= config_.soft_knee_linear) {
        return x;
    }
    if (out_limited) {
        *out_limited = true;
    }
    const float headroom = config_.ceiling_linear - config_.soft_knee_linear;
    const float excess = ax - config_.soft_knee_linear;
    const float compressed = config_.soft_knee_linear + headroom * std::tanh(excess / headroom);
    return (x < 0.0f) ? -compressed : compressed;
}

void VjV3AudioSoftLimiter::process_stereo_float(float* interleaved_stereo, size_t frame_count) noexcept {
    if (!interleaved_stereo || frame_count == 0u) {
        return;
    }
    for (size_t i = 0u; i < frame_count; ++i) {
        float gain = 1.0f;
        if (recovery_ramp_remaining_ > 0u) {
            const uint32_t done = recovery_ramp_total_ - recovery_ramp_remaining_;
            gain = static_cast<float>(done + 1u) / static_cast<float>(recovery_ramp_total_);
            --recovery_ramp_remaining_;
        }

        for (size_t ch = 0u; ch < 2u; ++ch) {
            const size_t idx = i * 2u + ch;
            const float in_val = interleaved_stereo[idx];
            if (std::isfinite(in_val)) {
                stats_.peak_input_abs = (std::max)(stats_.peak_input_abs, std::fabs(in_val));
            }
            bool limited = false;
            bool sanitized = false;
            const float out_val = soft_limit_sample(in_val, &limited, &sanitized) * gain;
            if (limited) {
                ++stats_.samples_soft_limited;
            }
            if (sanitized) {
                ++stats_.non_finite_sanitized;
            }
            interleaved_stereo[idx] = out_val;
            stats_.peak_output_abs = (std::max)(stats_.peak_output_abs, std::fabs(out_val));
        }
        last_out_l_ = interleaved_stereo[i * 2u];
        last_out_r_ = interleaved_stereo[i * 2u + 1u];
        ++stats_.stereo_frames_processed;
    }
}

void VjV3AudioSoftLimiter::process_stereo_int16(int16_t* interleaved_stereo, size_t frame_count) noexcept {
    if (!interleaved_stereo || frame_count == 0u) {
        return;
    }
    constexpr float kInv32768 = 1.0f / 32768.0f;
    for (size_t i = 0u; i < frame_count; ++i) {
        float gain = 1.0f;
        if (recovery_ramp_remaining_ > 0u) {
            const uint32_t done = recovery_ramp_total_ - recovery_ramp_remaining_;
            gain = static_cast<float>(done + 1u) / static_cast<float>(recovery_ramp_total_);
            --recovery_ramp_remaining_;
        }

        for (size_t ch = 0u; ch < 2u; ++ch) {
            const size_t idx = i * 2u + ch;
            const float in_val = static_cast<float>(interleaved_stereo[idx]) * kInv32768;
            stats_.peak_input_abs = (std::max)(stats_.peak_input_abs, std::fabs(in_val));
            bool limited = false;
            const float out_val = soft_limit_sample(in_val, &limited, nullptr) * gain;
            if (limited) {
                ++stats_.samples_soft_limited;
            }
            interleaved_stereo[idx] = vj_v3_float_to_i16(out_val);
            stats_.peak_output_abs = (std::max)(stats_.peak_output_abs, std::fabs(out_val));
        }
        last_out_l_ = static_cast<float>(interleaved_stereo[i * 2u]) * kInv32768;
        last_out_r_ = static_cast<float>(interleaved_stereo[i * 2u + 1u]) * kInv32768;
        ++stats_.stereo_frames_processed;
    }
}

void VjV3AudioSoftLimiter::generate_underrun_fade_out_float(
    float* out_interleaved_stereo,
    size_t frame_count
) noexcept {
    if (!out_interleaved_stereo || frame_count == 0u) {
        return;
    }
    const size_t ramp_len = (std::min)(frame_count, static_cast<size_t>(config_.underrun_ramp_samples));
    const float start_l = last_out_l_;
    const float start_r = last_out_r_;
    for (size_t i = 0u; i < frame_count; ++i) {
        float scale = 0.0f;
        if (i < ramp_len && ramp_len > 0u) {
            scale = 1.0f - (static_cast<float>(i + 1u) / static_cast<float>(ramp_len));
        }
        out_interleaved_stereo[i * 2u] = start_l * scale;
        out_interleaved_stereo[i * 2u + 1u] = start_r * scale;
    }
    last_out_l_ = 0.0f;
    last_out_r_ = 0.0f;
    recovery_ramp_total_ = config_.underrun_ramp_samples;
    recovery_ramp_remaining_ = config_.underrun_ramp_samples;
    ++stats_.underrun_ramps_triggered;
}

void VjV3AudioSoftLimiter::generate_underrun_fade_out_int16(
    int16_t* out_interleaved_stereo,
    size_t frame_count
) noexcept {
    if (!out_interleaved_stereo || frame_count == 0u) {
        return;
    }
    const size_t ramp_len = (std::min)(frame_count, static_cast<size_t>(config_.underrun_ramp_samples));
    const float start_l = last_out_l_;
    const float start_r = last_out_r_;
    for (size_t i = 0u; i < frame_count; ++i) {
        float scale = 0.0f;
        if (i < ramp_len && ramp_len > 0u) {
            scale = 1.0f - (static_cast<float>(i + 1u) / static_cast<float>(ramp_len));
        }
        out_interleaved_stereo[i * 2u] = vj_v3_float_to_i16(start_l * scale);
        out_interleaved_stereo[i * 2u + 1u] = vj_v3_float_to_i16(start_r * scale);
    }
    last_out_l_ = 0.0f;
    last_out_r_ = 0.0f;
    recovery_ramp_total_ = config_.underrun_ramp_samples;
    recovery_ramp_remaining_ = config_.underrun_ramp_samples;
    ++stats_.underrun_ramps_triggered;
}

// ---------------------------------------------------------------------------
// VjV3PlayabilityInputAudioGuard
// ---------------------------------------------------------------------------

VjV3PlayabilityInputAudioGuard::VjV3PlayabilityInputAudioGuard(const VjV3GuardConfig& config) noexcept
    : config_(config),
      dodge_filter_(config.dodge_cfg),
      trigger_curve_(config.trigger_cfg),
      audio_limiter_(config.audio_cfg) {}

void VjV3PlayabilityInputAudioGuard::reset() noexcept {
    trigger_curve_.reset();
    audio_limiter_.reset();
}

VjV3GuardTelemetrySnapshot VjV3PlayabilityInputAudioGuard::process_frame(
    int16_t raw_stick_x,
    int16_t raw_stick_y,
    uint8_t raw_trigger_l,
    uint8_t raw_trigger_r,
    bool key_slow_l,
    bool key_mach_r,
    int16_t* stereo_pcm,
    size_t stereo_frame_count,
    bool audio_underrun_detected
) noexcept {
    VjV3GuardTelemetrySnapshot snap{};
    snap.shadow_mode_active = config_.shadow_observation_only;
    snap.dodge_output = dodge_filter_.filter_raw_i16(raw_stick_x, raw_stick_y);
    snap.trigger_output = trigger_curve_.evaluate(raw_trigger_l, raw_trigger_r, key_slow_l, key_mach_r);

    if (stereo_pcm != nullptr && stereo_frame_count > 0u) {
        if (config_.shadow_observation_only) {
            // Read-Only Shadow Mode: inspect on a small scratch buffer without mutating caller PCM.
            std::array<int16_t, kVjV3AxSubframeStereoFrames * 2u> scratch{};
            size_t processed = 0u;
            while (processed < stereo_frame_count) {
                const size_t chunk = (std::min)(
                    static_cast<size_t>(kVjV3AxSubframeStereoFrames),
                    stereo_frame_count - processed
                );
                for (size_t i = 0u; i < chunk * 2u; ++i) {
                    scratch[i] = stereo_pcm[processed * 2u + i];
                }
                if (audio_underrun_detected) {
                    audio_limiter_.generate_underrun_fade_out_int16(scratch.data(), chunk);
                } else {
                    audio_limiter_.process_stereo_int16(scratch.data(), chunk);
                }
                processed += chunk;
            }
        } else {
            if (audio_underrun_detected) {
                audio_limiter_.generate_underrun_fade_out_int16(stereo_pcm, stereo_frame_count);
            } else {
                audio_limiter_.process_stereo_int16(stereo_pcm, stereo_frame_count);
            }
        }
    }

    snap.audio_stats = audio_limiter_.stats();
    return snap;
}

} // namespace vj::runtime
