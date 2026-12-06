#include "vj_v7_frame_pacer_sync.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace vj {

VjV7ClockInterface VjV7FramePacerSync::make_default_clock() {
    VjV7ClockInterface clk{};
    clk.now_us = []() -> int64_t {
#ifdef _WIN32
        LARGE_INTEGER freq{}, counter{};
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&counter);
        return (counter.QuadPart * 1000000LL) / std::max<LONGLONG>(1LL, freq.QuadPart);
#else
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return std::chrono::duration_cast<std::chrono::microseconds>(now).count();
#endif
    };
    clk.sleep_us = [](int64_t us) {
        if (us <= 0) return;
#ifdef _WIN32
        const DWORD ms = static_cast<DWORD>(std::max<int64_t>(1LL, us / 1000LL));
        Sleep(ms);
#else
        std::this_thread::sleep_for(std::chrono::microseconds(us));
#endif
    };
    return clk;
}

VjV7FramePacerSync::VjV7FramePacerSync(const VjV7FramePacerConfig& config, VjV7ClockInterface clock)
    : config_(config), clock_(std::move(clock)) {
    if (!clock_.now_us || !clock_.sleep_us) {
        clock_ = make_default_clock();
    }
}

void VjV7FramePacerSync::reset() noexcept {
    started_ = false;
    next_deadline_us_ = 0;
    pi_integral_ = 0.0;
    stats_ = {};
}

int64_t VjV7FramePacerSync::nominal_frame_period_us() const noexcept {
    // 59.94 Hz = 16683 us; 60.00 Hz = 16667 us
    return (config_.refresh_target == VjV7RefreshTarget::Ntsc59_94Hz) ? 16683LL : 16667LL;
}

VjV7PacerStepResult VjV7FramePacerSync::pace_frame(
    uint32_t current_audio_fill_frames,
    VjV7TimeDilationMode dilation
) {
    const int64_t period = nominal_frame_period_us();
    int64_t now = clock_.now_us();
    if (!started_) {
        started_ = true;
        next_deadline_us_ = now + period;
    }

    VjV7PacerStepResult res{};
    res.frame_index = stats_.total_frames;
    res.frame_deadline_us = next_deadline_us_;

    // Hybrid sleep + spin wait until deadline
    if (now < next_deadline_us_) {
        const int64_t remaining = next_deadline_us_ - now;
        if (remaining > config_.spin_guard_us) {
            const int64_t sleep_budget = remaining - config_.spin_guard_us;
            clock_.sleep_us(sleep_budget);
            res.slept_us = sleep_budget;
            now = clock_.now_us();
        }
        const int64_t spin_start = now;
        while (now < next_deadline_us_) {
            now = clock_.now_us();
            if (now == spin_start) {
                // Guard against non-advancing mock clock during spin
                clock_.sleep_us(next_deadline_us_ - now);
                now = clock_.now_us();
                break;
            }
        }
        res.spun_us = std::max<int64_t>(0LL, now - spin_start);
    }

    res.lateness_us = std::max<int64_t>(0LL, now - next_deadline_us_);
    res.missed_deadline = (res.lateness_us > period / 4);

    // Advance next deadline without drift accumulation; resync if severely behind
    if (now > next_deadline_us_ + period * 2) {
        next_deadline_us_ = now + period;
    } else {
        next_deadline_us_ += period;
    }

    // PI-controller audio buffer fill-level drift compensator
    const double error = static_cast<double>(config_.audio_target_fill_frames) -
                         static_cast<double>(current_audio_fill_frames);
    pi_integral_ = std::clamp(pi_integral_ + error, -50000.0, 50000.0);
    const double adjust = std::clamp(
        config_.pi_kp * error + config_.pi_ki * pi_integral_,
        -config_.max_rate_adjust_ratio,
        config_.max_rate_adjust_ratio
    );
    res.effective_audio_rate_ratio = 1.0 + adjust;

    res.effective_sim_time_scale =
        (dilation == VjV7TimeDilationMode::SlowMo) ? 0.5 :
        (dilation == VjV7TimeDilationMode::MachSpeed) ? 1.5 : 1.0;

    ++stats_.total_frames;
    if (res.missed_deadline) ++stats_.missed_deadlines;
    stats_.max_lateness_us = std::max(stats_.max_lateness_us, res.lateness_us);
    stats_.min_audio_rate_ratio = std::min(stats_.min_audio_rate_ratio, res.effective_audio_rate_ratio);
    stats_.max_audio_rate_ratio = std::max(stats_.max_audio_rate_ratio, res.effective_audio_rate_ratio);
    return res;
}

} // namespace vj
