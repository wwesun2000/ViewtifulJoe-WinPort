#include "vj_present_latency_monitor.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_impl((expr), #expr, __LINE__)

void test_target_hz_and_periods() {
    const double hz30_ntsc = vj::gfx::VjPresentLatencyMonitor::compute_target_hz(
        vj::gfx::PresentPacingMode::OriginalLock30Hz, true);
    const double hz30_exact = vj::gfx::VjPresentLatencyMonitor::compute_target_hz(
        vj::gfx::PresentPacingMode::OriginalLock30Hz, false);
    const double hz60_ntsc = vj::gfx::VjPresentLatencyMonitor::compute_target_hz(
        vj::gfx::PresentPacingMode::Interpolated60Hz, true);
    const double hz_pal = vj::gfx::VjPresentLatencyMonitor::compute_target_hz(
        vj::gfx::PresentPacingMode::Pal50Hz, false);
    const double hz_uncapped = vj::gfx::VjPresentLatencyMonitor::compute_target_hz(
        vj::gfx::PresentPacingMode::UnlockedUncapped, true);

    VJ_EXPECT(std::fabs(hz30_ntsc - 29.97002997) < 1e-4);
    VJ_EXPECT(std::fabs(hz30_exact - 30.0) < 1e-6);
    VJ_EXPECT(std::fabs(hz60_ntsc - 59.94005994) < 1e-4);
    VJ_EXPECT(std::fabs(hz_pal - 50.0) < 1e-6);
    VJ_EXPECT(hz_uncapped == 0.0);

    const int64_t p30 = vj::gfx::VjPresentLatencyMonitor::compute_target_period_ns(
        vj::gfx::PresentPacingMode::OriginalLock30Hz, true);
    const int64_t p60 = vj::gfx::VjPresentLatencyMonitor::compute_target_period_ns(
        vj::gfx::PresentPacingMode::Interpolated60Hz, true);
    const int64_t p_uncapped = vj::gfx::VjPresentLatencyMonitor::compute_target_period_ns(
        vj::gfx::PresentPacingMode::UnlockedUncapped, true);

    VJ_EXPECT(p30 > 33'360'000 && p30 < 33'370'000);
    VJ_EXPECT(p60 > 16'680'000 && p60 < 16'690'000);
    VJ_EXPECT(p_uncapped == 0);
}

void test_percentiles_and_histogram_buckets() {
    vj::gfx::PresentMonitorConfig cfg{};
    cfg.backend          = vj::gfx::PresentBackendKind::Direct3D11;
    cfg.pacing_mode      = vj::gfx::PresentPacingMode::Interpolated60Hz;
    cfg.ntsc_1001_divisor = true;
    cfg.window_capacity  = 100u;

    vj::gfx::VjPresentLatencyMonitor mon(cfg);

    // Record 95 steady 16.6ms frames, 4 mild spikes (22ms), and 1 severe stall (42ms)
    for (int i = 0; i < 95; ++i) {
        mon.record_frame_time_ms(16.6, 1.2);
    }
    for (int i = 0; i < 4; ++i) {
        mon.record_frame_time_ms(22.0, 2.5);
    }
    mon.record_frame_time_ms(42.0, 4.0);

    const auto h = mon.build_histogram();
    VJ_EXPECT(h.sample_count == 100u);
    VJ_EXPECT(h.total_frames == 100ull);
    VJ_EXPECT(h.dropped_frames == 1ull); // 42.0 > 16.683 * 1.5 (~25.02)
    VJ_EXPECT(std::fabs(h.p50_ms - 16.6) < 1e-3);
    VJ_EXPECT(h.p95_ms >= 16.6 && h.p95_ms <= 22.0);
    VJ_EXPECT(h.p99_ms >= 22.0 && h.p99_ms <= 42.0);
    VJ_EXPECT(h.high_ms == 42.0);
    VJ_EXPECT(h.buckets[2] == 95u); // 12..16.75ms
    VJ_EXPECT(h.buckets[4] == 4u);  // 20..33.4ms
    VJ_EXPECT(h.buckets[5] == 1u);  // 33.4..50ms
    VJ_EXPECT(h.effective_fps > 55.0 && h.effective_fps < 61.0);
}

void test_mock_clock_pacing_and_vrr() {
    int64_t mock_now = 1'000'000'000;
    int64_t total_slept = 0;

    vj::gfx::PresentClockSource clk{};
    clk.now_ns = [&]() { return mock_now; };
    clk.sleep_ns = [&](int64_t ns) {
        total_slept += ns;
        mock_now += ns;
    };

    vj::gfx::PresentMonitorConfig cfg{};
    cfg.pacing_mode = vj::gfx::PresentPacingMode::OriginalLock30Hz;
    cfg.ntsc_1001_divisor = false; // exact 33.333333 ms
    cfg.vrr_enabled = false;

    vj::gfx::VjPresentLatencyMonitor mon(cfg, clk);
    const auto r0 = mon.end_frame_and_pace(0.5);
    VJ_EXPECT(r0.slept_ns == 0);

    // Frame rendered in 10ms -> should sleep ~23.333ms
    mock_now += 10'000'000;
    const auto r1 = mon.end_frame_and_pace(0.8);
    VJ_EXPECT(r1.slept_ns > 23'000'000 && r1.slept_ns < 23'500'000);
    VJ_EXPECT(std::fabs(r1.sample.frame_time_ms - 33.333333) < 0.05);
    VJ_EXPECT(!r1.sample.dropped);

    // Switch to VRR mode: 28ms frame on 60Hz target should NOT sleep and NOT be flagged dropped (under 2x)
    cfg.pacing_mode = vj::gfx::PresentPacingMode::Interpolated60Hz;
    cfg.vrr_enabled = true;
    mon.configure(cfg);
    total_slept = 0;
    (void)mon.end_frame_and_pace(0.2);
    mock_now += 28'000'000;
    const auto rvrr = mon.end_frame_and_pace(0.3);
    VJ_EXPECT(rvrr.slept_ns == 0);
    VJ_EXPECT(total_slept == 0);
    VJ_EXPECT(rvrr.sample.vrr_active);
    VJ_EXPECT(!rvrr.sample.dropped);

    // Severe VRR stall (40ms > 2x 16.683ms) SHOULD be flagged dropped
    mock_now += 40'000'000;
    const auto rstall = mon.end_frame_and_pace(0.4);
    VJ_EXPECT(rstall.sample.dropped);
}

void test_json_telemetry_export() {
    vj::gfx::PresentMonitorConfig cfg{};
    cfg.backend = vj::gfx::PresentBackendKind::Vulkan13;
    cfg.pacing_mode = vj::gfx::PresentPacingMode::Interpolated60Hz;
    cfg.waitable_max_latency = 2u;

    vj::gfx::VjPresentLatencyMonitor mon(cfg);
    mon.record_frame_time_ms(16.67, 1.0);
    mon.record_frame_time_ms(16.69, 1.1);

    const std::string json = mon.export_telemetry_json();
    VJ_EXPECT(json.find("\"backend\":\"vulkan13\"") != std::string::npos);
    VJ_EXPECT(json.find("\"pacing_mode\":\"interpolated_60hz\"") != std::string::npos);
    VJ_EXPECT(json.find("\"p50_ms\":") != std::string::npos);
    VJ_EXPECT(json.find("\"p95_ms\":") != std::string::npos);
    VJ_EXPECT(json.find("\"p99_ms\":") != std::string::npos);
    VJ_EXPECT(json.find("\"buckets\":[") != std::string::npos);
}

} // namespace

int main() {
    test_target_hz_and_periods();
    test_percentiles_and_histogram_buckets();
    test_mock_clock_pacing_and_vrr();
    test_json_telemetry_export();

    std::cout << "test_present_latency_monitor: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}
