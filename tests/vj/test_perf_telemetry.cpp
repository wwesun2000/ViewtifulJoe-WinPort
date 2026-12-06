#include "vj_perf_telemetry.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check_impl((expr), #expr, __LINE__)

bool approx(double a, double b, double eps = 1e-3) {
    return std::fabs(a - b) <= eps;
}

void test_empty_and_single_sample() {
    using namespace vj::runtime;
    VjPerfTelemetry tel;

    const PerfTelemetrySummary empty = tel.summarize();
    CHECK(empty.total_frames_recorded == 0ull);
    CHECK(empty.window_sample_count == 0u);
    CHECK(!empty.ring_wrapped);
    CHECK(approx(empty.avg_fps, 0.0));

    PerfFrameSample s;
    s.frame_index       = 1ull;
    s.frame_duration_ms = 16.0;
    s.ppc_insns         = 800000ull; // 50 MIPS at 16ms
    s.gx_draw_calls     = 120u;
    s.gx_triangles      = 15000u;
    s.dvd_reads         = 2u;
    s.dvd_bytes_read    = 65536ull;
    s.active_ax_voices  = 18u;
    tel.record_frame(s);

    const PerfTelemetrySummary one = tel.summarize();
    CHECK(one.total_frames_recorded == 1ull);
    CHECK(one.window_sample_count == 1u);
    CHECK(!one.ring_wrapped);
    CHECK(approx(one.p50_frame_ms, 16.0));
    CHECK(approx(one.p95_frame_ms, 16.0));
    CHECK(approx(one.p99_frame_ms, 16.0));
    CHECK(approx(one.avg_fps, 62.5));
    CHECK(approx(one.ppc_mips, 50.0));
    CHECK(one.max_gx_draw_calls == 120u);
    CHECK(one.max_ax_voices == 18u);
}

void test_synthetic_percentiles_and_stutter() {
    using namespace vj::runtime;
    VjPerfTelemetry tel;

    // Push 101 synthetic frames with frame_duration_ms = 10.0, 10.2, ..., 30.0 (linear ramp)
    // With 101 samples: index 50 = 20.0ms (P50), index 95 = 29.0ms (P95), index 99 = 29.8ms (P99).
    for (uint32_t i = 0u; i <= 100u; ++i) {
        PerfFrameSample s;
        s.frame_index       = i + 1u;
        s.frame_duration_ms = 10.0 + 0.2 * static_cast<double>(i);
        s.ppc_insns         = 1000000ull;
        s.gx_draw_calls     = 100u + i;
        s.gx_triangles      = 10000u + i * 100u;
        s.dvd_reads         = (i % 10u == 0u) ? 1u : 0u;
        s.dvd_bytes_read    = (i % 10u == 0u) ? 32768ull : 0ull;
        s.active_ax_voices  = 16u + (i % 8u);
        tel.record_frame(s);
    }

    const PerfTelemetrySummary sum = tel.summarize();
    CHECK(sum.window_sample_count == 101u);
    CHECK(approx(sum.min_frame_ms, 10.0));
    CHECK(approx(sum.max_frame_ms, 30.0));
    CHECK(approx(sum.avg_frame_ms, 20.0));
    CHECK(approx(sum.p50_frame_ms, 20.0));
    CHECK(approx(sum.p95_frame_ms, 29.0));
    CHECK(approx(sum.p99_frame_ms, 29.8));
    CHECK(approx(sum.avg_fps, 50.0));
    CHECK(approx(sum.ppc_mips, 50.0)); // 1M insns per 20ms avg = 50 MIPS
    CHECK(sum.max_gx_draw_calls == 200u);
    CHECK(sum.max_gx_triangles == 20000u);
    CHECK(sum.window_dvd_reads == 11ull);
    CHECK(sum.max_ax_voices == 23u);
    CHECK(sum.frames_over_16_7ms == 67u); // i = 34..100 -> 16.8..30.0
    CHECK(sum.frames_over_33_3ms == 0u);

    const std::string json = VjPerfTelemetry::format_summary_json(sum);
    CHECK(json.find("\"ring_capacity\":600") != std::string::npos);
    CHECK(json.find("\"p50\":20.000") != std::string::npos);
    CHECK(json.find("\"p95\":29.000") != std::string::npos);
    CHECK(json.find("\"p99\":29.800") != std::string::npos);
    CHECK(json.find("\"mips\":50.000") != std::string::npos);
}

void test_ring_wrap_and_sanitization() {
    using namespace vj::runtime;
    VjPerfTelemetry tel;

    // First 600 frames: slow 40ms frames with 1 DVD read each
    for (uint32_t i = 0u; i < 600u; ++i) {
        PerfFrameSample s;
        s.frame_index       = i + 1u;
        s.frame_duration_ms = 40.0;
        s.ppc_insns         = 400000ull;
        s.dvd_reads         = 1u;
        s.dvd_bytes_read    = 1024ull;
        s.active_ax_voices  = 32u;
        tel.record_frame(s);
    }

    // Next 600 frames: fast 16.0ms frames overwriting the entire 600-frame ring
    for (uint32_t i = 0u; i < 600u; ++i) {
        PerfFrameSample s;
        s.frame_index       = 600u + i + 1u;
        s.frame_duration_ms = 16.0;
        s.ppc_insns         = 1600000ull; // 100 MIPS
        s.gx_draw_calls     = 80u;
        s.gx_triangles      = 8000u;
        s.dvd_reads         = 0u;
        s.dvd_bytes_read    = 0ull;
        s.active_ax_voices  = 12u;
        tel.record_frame(s);
    }

    const PerfTelemetrySummary wrapped = tel.summarize();
    CHECK(wrapped.total_frames_recorded == 1200ull);
    CHECK(wrapped.window_sample_count == 600u);
    CHECK(wrapped.ring_wrapped);
    CHECK(approx(wrapped.min_frame_ms, 16.0));
    CHECK(approx(wrapped.max_frame_ms, 16.0));
    CHECK(approx(wrapped.p99_frame_ms, 16.0));
    CHECK(approx(wrapped.ppc_mips, 100.0));
    CHECK(wrapped.window_dvd_reads == 0ull);
    CHECK(wrapped.cumulative_dvd_reads == 600ull);
    CHECK(wrapped.cumulative_dvd_bytes == 600ull * 1024ull);
    CHECK(wrapped.max_ax_voices == 12u);

    const auto win = tel.snapshot_window();
    CHECK(win.size() == 600u);
    CHECK(win.front().frame_index == 601ull);
    CHECK(win.back().frame_index == 1200ull);

    // Non-finite / negative frame_duration_ms sanitized to 0.0
    tel.reset();
    PerfFrameSample bad;
    bad.frame_index       = 1ull;
    bad.frame_duration_ms = std::numeric_limits<double>::quiet_NaN();
    tel.record_frame(bad);
    PerfFrameSample neg;
    neg.frame_index       = 2ull;
    neg.frame_duration_ms = -5.0;
    tel.record_frame(neg);

    const PerfTelemetrySummary after_bad = tel.summarize();
    CHECK(after_bad.window_sample_count == 2u);
    CHECK(approx(after_bad.max_frame_ms, 0.0));
    CHECK(approx(after_bad.min_frame_ms, 0.0));
}

} // namespace

int main() {
    test_empty_and_single_sample();
    test_synthetic_percentiles_and_stutter();
    test_ring_wrap_and_sanitization();

    std::cout << "test_perf_telemetry: " << g_passed << " passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
