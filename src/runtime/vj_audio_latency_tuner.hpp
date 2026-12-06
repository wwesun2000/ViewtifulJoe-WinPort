#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room WASAPI Dynamic Audio Latency Tuner &
// Time-Scale Jitter Smoother (5ms..40ms Ring Watermark Controller)
// Standalone C++20; uses distinct AudLat* identifiers.
// ============================================================================

#include <cstdint>

namespace vj::runtime {

struct AudLatConfig {
    uint32_t sample_rate_hz = 48000u;
    float min_target_ms = 5.0f;
    float max_target_ms = 40.0f;
    float preferred_target_ms = 12.0f;
    float underrun_boost_ms = 4.0f;
    float vfx_transition_guard_ms = 4.0f;
    float relax_step_ms = 0.25f;
    uint32_t stable_frames_before_relax = 60u;
    float max_rate_skew = 0.015f; // +/- 1.5 percent pitch-safe dynamic rate skew
};

struct AudLatFrameFeedback {
    float current_buffered_ms = 12.0f;
    float frame_time_ms = 16.667f;
    bool had_underrun = false;
    bool had_overrun = false;
};

struct AudLatDecision {
    float target_watermark_ms = 12.0f;
    uint32_t target_watermark_frames = 576u;
    float rate_adjust_ratio = 1.0f; // 1.0 = nominal, >1.0 = consume faster, <1.0 = consume slower
    float jitter_ema_ms = 0.0f;
    bool vfx_guard_active = false;
};

struct AudLatStats {
    uint64_t total_updates = 0ull;
    uint64_t total_underruns = 0ull;
    uint64_t total_overruns = 0ull;
    uint32_t consecutive_stable_frames = 0u;
    float current_target_ms = 12.0f;
    float jitter_ema_ms = 0.0f;
};

class VjAudioLatencyTuner {
public:
    explicit VjAudioLatencyTuner(AudLatConfig cfg = AudLatConfig{}) noexcept;

    void reset() noexcept;
    void configure(const AudLatConfig& cfg) noexcept;

    // Temporarily widens target watermark headroom during VFX Slow/Mach transitions.
    void notify_vfx_transition(uint32_t guard_frames = 20u) noexcept;

    [[nodiscard]] AudLatDecision update(const AudLatFrameFeedback& fb) noexcept;

    [[nodiscard]] uint32_t ms_to_frames(float ms) const noexcept;
    [[nodiscard]] const AudLatConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] AudLatStats stats() const noexcept;

private:
    AudLatConfig cfg_{};
    float target_ms_ = 12.0f;
    float jitter_ema_ms_ = 0.0f;
    float prev_frame_ms_ = 16.667f;
    bool has_prev_frame_ = false;
    uint32_t vfx_guard_remaining_ = 0u;

    uint64_t total_updates_ = 0ull;
    uint64_t total_underruns_ = 0ull;
    uint64_t total_overruns_ = 0ull;
    uint32_t stable_streak_ = 0u;
};

} // namespace vj::runtime
