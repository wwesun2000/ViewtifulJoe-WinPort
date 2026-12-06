#include "../../src/runtime/vj_v7_frame_pacer_sync.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace vj;

    // Deterministic simulated clock: zero real sleeps, 30-minute soak (108,000 frames)
    int64_t sim_now_us = 1000000LL;
    VjV7ClockInterface sim_clock{};
    sim_clock.now_us = [&sim_now_us]() -> int64_t { return sim_now_us; };
    sim_clock.sleep_us = [&sim_now_us](int64_t us) { sim_now_us += us; };

    VjV7FramePacerConfig cfg{};
    cfg.refresh_target = VjV7RefreshTarget::Exact60_00Hz;
    VjV7FramePacerSync pacer(cfg, sim_clock);

    double fill = static_cast<double>(cfg.audio_target_fill_frames);
    constexpr uint64_t kSoakFrames = 108000ull; // 30 minutes @ 60 FPS
    for (uint64_t i = 0ull; i < kSoakFrames; ++i) {
        // Simulate 4ms CPU/GPU work per frame
        sim_now_us += 4000LL;
        const auto mode = (i % 600ull < 60ull) ? VjV7TimeDilationMode::SlowMo
                        : (i % 600ull < 120ull) ? VjV7TimeDilationMode::MachSpeed
                        : VjV7TimeDilationMode::Normal;
        const auto step = pacer.pace_frame(static_cast<uint32_t>(std::max(0.0, fill)), mode);
        assert(!step.missed_deadline);
        assert(step.effective_audio_rate_ratio >= 1.0 - cfg.max_rate_adjust_ratio - 1e-9);
        assert(step.effective_audio_rate_ratio <= 1.0 + cfg.max_rate_adjust_ratio + 1e-9);
        // Simulate slight +0.1% host audio clock drift compensated by PI controller
        fill = fill + (800.0 * step.effective_audio_rate_ratio) - 800.8;
    }

    assert(pacer.stats().total_frames == kSoakFrames);
    assert(pacer.stats().missed_deadlines == 0ull);
    assert(std::fabs(fill - static_cast<double>(cfg.audio_target_fill_frames)) < 400.0);

    std::cout << "[PASS] test_v7_frame_pacer_sync (108,000-frame 30-min simulated soak)\n";
    return 0;
}
