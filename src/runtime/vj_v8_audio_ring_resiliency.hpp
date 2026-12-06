#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace vj {

// Lock-free SPSC stereo PCM ring-buffer & WASAPI underrun resiliency engine.
// Strictly zero <windows.h> in header.

inline constexpr size_t kVjV8AudioRingCapacityFrames = 8192u; // Power of 2 stereo frames
inline constexpr size_t kVjV8UnderrunFadeSamples     = 128u;
inline constexpr uint32_t kVjV8AxInputRateHz         = 32000u;
inline constexpr uint32_t kVjV8WasapiOutputRateHz    = 48000u;

struct VjV8AudioResiliencyStats {
    uint64_t frames_pushed_32k = 0ull;
    uint64_t frames_resampled_48k = 0ull;
    uint64_t frames_popped_48k = 0ull;
    uint64_t underrun_events = 0ull;
    uint64_t overrun_dropped_frames = 0ull;
    uint64_t limiter_engaged_samples = 0ull;
    float peak_output_abs = 0.0f;
};

class VjV8AudioRingResiliency {
public:
    VjV8AudioRingResiliency() noexcept = default;

    void reset() noexcept;

    // -1.5 dBFS (~0.841395f) soft-knee limiter guaranteeing |out| <= 0.999f (zero hard clipping).
    [[nodiscard]] static float soft_limit_minus_1_5_dbfs(float x, bool& engaged) noexcept;

    // Sets fractional drift nudge ratio from VjV7FramePacerSync (clamped to [0.995, 1.005]).
    void set_pacer_rate_ratio(double rate_ratio) noexcept;
    [[nodiscard]] double current_pacer_rate_ratio() const noexcept { return pacer_rate_ratio_; }

    // Producer (AX 32kHz): resamples stereo float frames to 48kHz and pushes into lock-free SPSC ring.
    [[nodiscard]] size_t push_ax_32khz_stereo(const float* interleaved_lr, size_t stereo_frames_32k) noexcept;

    // Consumer (WASAPI 48kHz): pops stereo float frames with 128-sample underrun fade-out/fade-in recovery.
    [[nodiscard]] size_t pop_wasapi_48khz_stereo(float* out_interleaved_lr, size_t requested_frames_48k) noexcept;

    [[nodiscard]] size_t available_frames() const noexcept;
    [[nodiscard]] const VjV8AudioResiliencyStats& stats() const noexcept { return stats_; }

private:
    static constexpr size_t kRingMask = kVjV8AudioRingCapacityFrames - 1u;
    static_assert((kVjV8AudioRingCapacityFrames & kRingMask) == 0u, "Ring capacity must be power of two");

    bool push_one_frame_48k(float left, float right) noexcept;

    std::array<float, kVjV8AudioRingCapacityFrames * 2u> ring_lr_{};
    std::atomic<size_t> write_idx_{0u};
    std::atomic<size_t> read_idx_{0u};

    double pacer_rate_ratio_ = 1.0;
    double frac_phase_ = 0.0;
    float prev_in_l_ = 0.0f;
    float prev_in_r_ = 0.0f;
    float last_out_l_ = 0.0f;
    float last_out_r_ = 0.0f;
    bool in_underrun_ = false;
    size_t fade_out_pos_ = 0u;
    size_t fade_in_remaining_ = 0u;
    VjV8AudioResiliencyStats stats_{};
};

} // namespace vj
