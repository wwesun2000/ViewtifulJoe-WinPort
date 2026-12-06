#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

struct StereoFrame {
    float left  = 0.0f;
    float right = 0.0f;
};

// ============================================================================
// 1. Streaming 4-Tap Catmull-Rom Cubic Stereo Resampler (32kHz -> 44.1/48/96kHz)
// ============================================================================

class StereoCatmullRomResampler {
public:
    StereoCatmullRomResampler(uint32_t input_rate_hz = 32000u, uint32_t output_rate_hz = 48000u) noexcept;

    void configure(uint32_t input_rate_hz, uint32_t output_rate_hz) noexcept;
    void reset() noexcept;

    // Resamples interleaved stereo frames; preserves exact streaming phase & 4-tap history across calls.
    std::vector<StereoFrame> process(std::span<const StereoFrame> input);

    [[nodiscard]] static float catmull_rom_4tap(float y0, float y1, float y2, float y3, float t) noexcept;

    [[nodiscard]] uint32_t input_rate_hz() const noexcept { return input_rate_hz_; }
    [[nodiscard]] uint32_t output_rate_hz() const noexcept { return output_rate_hz_; }
    [[nodiscard]] double step_ratio() const noexcept { return step_ratio_; }

private:
    uint32_t                   input_rate_hz_  = 32000u;
    uint32_t                   output_rate_hz_ = 48000u;
    double                     step_ratio_     = 32000.0 / 48000.0;
    double                     phase_          = 0.0;
    bool                       primed_         = false;
    std::array<StereoFrame, 4> history_{};
};

// ============================================================================
// 2. Multi-Tap Schroeder Reverb + Stereo Chorus AUX-B Effect Chain
// ============================================================================

struct AuxBConfig {
    uint32_t sample_rate_hz   = 48000u;
    float    reverb_wet       = 0.25f;
    float    reverb_room_size = 0.78f; // Comb feedback [0.1, 0.94]
    float    reverb_damping   = 0.25f; // High-frequency lowpass damping [0.0, 0.8]
    float    chorus_wet       = 0.20f;
    float    chorus_rate_hz   = 0.85f;
    float    chorus_depth_ms  = 2.2f;
    float    chorus_base_ms   = 7.0f;
};

class AuxBEffectChain {
public:
    explicit AuxBEffectChain(AuxBConfig cfg = {});

    void configure(const AuxBConfig& cfg);
    void reset();

    void process_in_place(std::span<StereoFrame> frames);
    [[nodiscard]] const AuxBConfig& config() const noexcept { return cfg_; }

private:
    struct CombFilter {
        std::vector<float> buf{};
        size_t             idx   = 0u;
        float              store = 0.0f;

        void init(size_t delay_samples);
        void clear();
        float process(float x, float feedback, float damp) noexcept;
    };

    struct AllPassFilter {
        std::vector<float> buf{};
        size_t             idx = 0u;

        void init(size_t delay_samples);
        void clear();
        float process(float x, float gain) noexcept;
    };

    AuxBConfig                   cfg_{};
    std::array<CombFilter, 4>    comb_l_{};
    std::array<CombFilter, 4>    comb_r_{};
    std::array<AllPassFilter, 2> ap_l_{};
    std::array<AllPassFilter, 2> ap_r_{};

    std::vector<float>           chorus_buf_l_{};
    std::vector<float>           chorus_buf_r_{};
    size_t                       chorus_write_idx_ = 0u;
    double                       chorus_lfo_phase_ = 0.0;
};

// ============================================================================
// 3. Soft-Clipping Peak Limiter (Anti-Clipping Headroom Guard)
// ============================================================================

struct SoftLimiterConfig {
    uint32_t sample_rate_hz = 48000u;
    float    threshold      = 0.85f; // Soft knee onset
    float    ceiling        = 0.98f; // Hard asymptotic peak ceiling (strictly <= 1.0)
    float    attack_ms      = 0.5f;
    float    release_ms     = 60.0f;
};

class SoftPeakLimiter {
public:
    explicit SoftPeakLimiter(SoftLimiterConfig cfg = {}) noexcept;

    void configure(const SoftLimiterConfig& cfg) noexcept;
    void reset() noexcept;

    void process_in_place(std::span<StereoFrame> frames) noexcept;
    [[nodiscard]] float current_gain_reduction() const noexcept { return current_gain_; }
    [[nodiscard]] float peak_observed() const noexcept { return peak_observed_; }

private:
    float soft_clip_sample(float x) const noexcept;

    SoftLimiterConfig cfg_{};
    float             attack_coeff_  = 0.0f;
    float             release_coeff_ = 0.0f;
    float             env_           = 0.0f;
    float             current_gain_  = 1.0f;
    float             peak_observed_ = 0.0f;
};

} // namespace vj::runtime
