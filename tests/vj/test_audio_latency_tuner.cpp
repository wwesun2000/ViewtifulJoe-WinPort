#include "runtime/vj_audio_latency_tuner.hpp"

#include <cmath>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_underrun_overrun_clamping_and_convergence() {
    using namespace vj::runtime;
    AudLatConfig cfg{};
    cfg.sample_rate_hz = 48000u;
    cfg.min_target_ms = 5.0f;
    cfg.max_target_ms = 40.0f;
    cfg.preferred_target_ms = 12.0f;
    cfg.underrun_boost_ms = 6.0f;
    cfg.relax_step_ms = 0.5f;
    cfg.stable_frames_before_relax = 5u;

    VjAudioLatencyTuner tuner(cfg);
    CHECK(tuner.ms_to_frames(10.0f) == 480u);
    CHECK(std::fabs(tuner.stats().current_target_ms - 12.0f) < 1e-4f);

    // Repeated underrun spikes raise watermark and clamp strictly at max_target_ms (40ms)
    AudLatDecision d{};
    for (int i = 0; i < 8; ++i) {
        d = tuner.update(AudLatFrameFeedback{2.0f, 33.3f, true, false});
    }
    CHECK(std::fabs(d.target_watermark_ms - 40.0f) < 1e-4f);
    CHECK(d.target_watermark_frames == 1920u);
    CHECK(d.rate_adjust_ratio < 1.0f); // low buffer -> slow down consumption
    CHECK(d.rate_adjust_ratio >= 1.0f - cfg.max_rate_skew - 1e-5f);
    CHECK(tuner.stats().total_underruns == 8ull);
    CHECK(tuner.stats().consecutive_stable_frames == 0u);

    // Sustained stable 60fps playback converges watermark smoothly back down toward preferred 12ms
    for (int i = 0; i < 80; ++i) {
        d = tuner.update(AudLatFrameFeedback{d.target_watermark_ms, 16.667f, false, false});
    }
    CHECK(d.target_watermark_ms < 20.0f);
    CHECK(d.target_watermark_ms >= 12.0f);
    CHECK(tuner.stats().consecutive_stable_frames == 80u);

    // Overrun spikes lower watermark and clamp strictly at min_target_ms (5ms)
    for (int i = 0; i < 40; ++i) {
        d = tuner.update(AudLatFrameFeedback{50.0f, 16.667f, false, true});
    }
    CHECK(std::fabs(d.target_watermark_ms - 5.0f) < 1e-4f);
    CHECK(d.target_watermark_frames == 240u);
    CHECK(d.rate_adjust_ratio > 1.0f); // high buffer -> speed up consumption
    CHECK(d.rate_adjust_ratio <= 1.0f + cfg.max_rate_skew + 1e-5f);
    CHECK(tuner.stats().total_overruns == 40ull);

    // VFX transition guard temporarily adds headroom (+4ms) and expires after N frames
    tuner.reset();
    CHECK(std::fabs(tuner.stats().current_target_ms - 12.0f) < 1e-4f);
    tuner.notify_vfx_transition(3u);
    auto g1 = tuner.update(AudLatFrameFeedback{12.0f, 16.667f, false, false});
    CHECK(g1.vfx_guard_active);
    CHECK(std::fabs(g1.target_watermark_ms - 16.0f) < 1e-4f);
    auto g2 = tuner.update(AudLatFrameFeedback{16.0f, 16.667f, false, false});
    auto g3 = tuner.update(AudLatFrameFeedback{16.0f, 16.667f, false, false});
    CHECK(g2.vfx_guard_active && g3.vfx_guard_active);
    auto g4 = tuner.update(AudLatFrameFeedback{12.0f, 16.667f, false, false});
    CHECK(!g4.vfx_guard_active);
    CHECK(std::fabs(g4.target_watermark_ms - 12.0f) < 1e-4f);

    // Frame jitter EMA rises under alternating 16ms/33ms frame drops
    (void)tuner.update(AudLatFrameFeedback{12.0f, 33.333f, false, false});
    auto gj = tuner.update(AudLatFrameFeedback{12.0f, 16.667f, false, false});
    CHECK(gj.jitter_ema_ms > 2.0f);
    CHECK(tuner.stats().total_updates == 6ull);
}

} // namespace

int main() {
    test_underrun_overrun_clamping_and_convergence();

    std::cout << "VjAudioLatencyTuner tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
