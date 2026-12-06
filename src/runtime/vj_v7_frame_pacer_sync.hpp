#pragma once

#include <cstdint>
#include <functional>

namespace vj {

// Strictly zero <windows.h> in header. Optional QPC/Sleep isolated inside .cpp under #ifdef _WIN32.

enum class VjV7RefreshTarget : uint8_t {
    Ntsc59_94Hz = 0u,
    Exact60_00Hz = 1u
};

enum class VjV7TimeDilationMode : uint8_t {
    Normal = 0u,
    SlowMo = 1u,
    MachSpeed = 2u
};

struct VjV7FramePacerConfig {
    VjV7RefreshTarget refresh_target = VjV7RefreshTarget::Ntsc59_94Hz;
    uint32_t audio_sample_rate_hz = 48000u;
    uint32_t audio_target_fill_frames = 1600u; // ~33.3 ms WASAPI target buffer
    int64_t spin_guard_us = 1200;              // Hybrid sleep+spin threshold (1.2 ms)
    double pi_kp = 0.000015;                   // Proportional audio drift gain
    double pi_ki = 0.0000005;                  // Integral audio drift gain
    double max_rate_adjust_ratio = 0.005;      // +/-0.5% max pitch-safe resample skew
};

struct VjV7ClockInterface {
    std::function<int64_t()> now_us;
    std::function<void(int64_t)> sleep_us;
};

struct VjV7PacerStepResult {
    uint64_t frame_index = 0ull;
    int64_t frame_deadline_us = 0;
    int64_t slept_us = 0;
    int64_t spun_us = 0;
    int64_t lateness_us = 0;
    bool missed_deadline = false;
    double effective_audio_rate_ratio = 1.0;
    double effective_sim_time_scale = 1.0;
};

struct VjV7PacerStats {
    uint64_t total_frames = 0ull;
    uint64_t missed_deadlines = 0ull;
    int64_t max_lateness_us = 0;
    double min_audio_rate_ratio = 1.0;
    double max_audio_rate_ratio = 1.0;
};

class VjV7FramePacerSync {
public:
    explicit VjV7FramePacerSync(
        const VjV7FramePacerConfig& config = VjV7FramePacerConfig{},
        VjV7ClockInterface clock = {}
    );

    void reset() noexcept;
    [[nodiscard]] const VjV7PacerStats& stats() const noexcept { return stats_; }
    [[nodiscard]] int64_t nominal_frame_period_us() const noexcept;

    // Executes one frame pacing deadline wait + PI audio drift compensation step.
    [[nodiscard]] VjV7PacerStepResult pace_frame(
        uint32_t current_audio_fill_frames,
        VjV7TimeDilationMode dilation = VjV7TimeDilationMode::Normal
    );

private:
    static VjV7ClockInterface make_default_clock();

    VjV7FramePacerConfig config_{};
    VjV7ClockInterface clock_{};
    bool started_ = false;
    int64_t next_deadline_us_ = 0;
    double pi_integral_ = 0.0;
    VjV7PacerStats stats_{};
};

} // namespace vj
