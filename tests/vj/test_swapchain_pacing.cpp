#include "vj_swapchain_pacing.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

struct VirtualClockState {
    int64_t now_ns        = 1000000000LL;
    int64_t spin_step_ns  = 50000LL; // 50 us per spin poll
    uint64_t sleep_calls  = 0u;
    uint64_t now_calls    = 0u;

    vj::gfx::PacingClock make_clock() {
        vj::gfx::PacingClock clk{};
        clk.now_ns = [this]() -> int64_t {
            ++now_calls;
            // Advance slightly on spin polls when spinning
            if (in_spin) {
                now_ns += spin_step_ns;
            }
            return now_ns;
        };
        clk.sleep_for_ns = [this](int64_t ns) {
            ++sleep_calls;
            now_ns += ns;
            in_spin = true;
        };
        return clk;
    }

    bool in_spin = false;
};

void test_refresh_cadence_and_hybrid_sleep_spin() {
    using namespace vj::gfx;

    VJ_CHECK(std::abs(VjSwapchainPacer::refresh_hz_for_target(PacingTarget::GcNtsc5994) - (60000.0 / 1001.0)) < 1e-6);
    VJ_CHECK(std::abs(VjSwapchainPacer::refresh_hz_for_target(PacingTarget::GcPal50) - 50.0) < 1e-6);
    VJ_CHECK(VjSwapchainPacer::period_ns_for_target(PacingTarget::Pc120) == 8333333);
    VJ_CHECK(VjSwapchainPacer::period_ns_for_target(PacingTarget::Pc144) == 6944444);

    VirtualClockState vclk{};
    PacingConfig cfg{};
    cfg.target           = PacingTarget::GcNtsc5994;
    cfg.spin_headroom_ns = 1500000; // 1.5 ms
    cfg.histogram_window = 64u;

    VjSwapchainPacer pacer(cfg, vclk.make_clock());

    // Frame 0 anchors the clock
    const auto f0 = pacer.pace_next_frame();
    VJ_CHECK(!f0.missed_deadline && f0.frame_time_ns == pacer.target_period_ns());

    // Simulate 10 frames of 5ms CPU/GPU work -> hybrid sleep (~10.18ms) + spin (~1.5ms)
    for (int i = 0; i < 10; ++i) {
        vclk.in_spin = false;
        vclk.now_ns += 5000000; // 5 ms render work
        const auto outcome = pacer.pace_next_frame();
        VJ_CHECK(!outcome.missed_deadline);
        VJ_CHECK(outcome.slept_ns > 9000000);
        VJ_CHECK(outcome.spun_ns >= 1400000);
        VJ_CHECK(std::abs(outcome.jitter_ns) <= 100000); // within 0.1 ms of 59.94Hz cadence
    }
    VJ_CHECK(vclk.sleep_calls == 10u);

    // Simulate a heavy 45ms hitch -> must flag missed_deadline and re-anchor cleanly
    vclk.in_spin = false;
    vclk.now_ns += 45000000;
    const auto hitch = pacer.pace_next_frame();
    VJ_CHECK(hitch.missed_deadline);
    VJ_CHECK(hitch.frame_time_ns == 45000000);

    const auto hist = pacer.compute_histogram();
    VJ_CHECK(hist.sample_count == 12u);
    VJ_CHECK(hist.missed_deadline_count == 1u);
    VJ_CHECK(hist.p50_ms > 16.5 && hist.p50_ms < 16.9);
    VJ_CHECK(hist.max_ms >= 44.9);
    VJ_CHECK(hist.ms_buckets[3] >= 10u); // 16-17ms bucket
    VJ_CHECK(hist.ms_buckets[6] == 1u);  // >=33ms hitch bucket
}

void test_sliding_window_percentiles_p50_p95_p99() {
    using namespace vj::gfx;

    PacingConfig cfg{};
    cfg.target           = PacingTarget::Pc120;
    cfg.histogram_window = 100u;
    VjSwapchainPacer pacer(cfg);

    // Inject 100 deterministic samples: 1ms..100ms
    for (int i = 1; i <= 100; ++i) {
        pacer.record_frame_time_ns(static_cast<int64_t>(i) * 1000000LL, i > 8);
    }
    const auto h = pacer.compute_histogram();
    VJ_CHECK(h.sample_count == 100u);
    VJ_CHECK(std::abs(h.min_ms - 1.0) < 1e-6);
    VJ_CHECK(std::abs(h.max_ms - 100.0) < 1e-6);
    VJ_CHECK(std::abs(h.p50_ms - 50.5) < 1e-6);
    VJ_CHECK(std::abs(h.p95_ms - 95.05) < 1e-4);
    VJ_CHECK(std::abs(h.p99_ms - 99.01) < 1e-4);
    VJ_CHECK(h.effective_fps > 19.0 && h.effective_fps < 20.5);
}

} // namespace

int main() {
    test_refresh_cadence_and_hybrid_sleep_spin();
    test_sliding_window_percentiles_p50_p95_p99();

    std::cout << "test_swapchain_pacing: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
