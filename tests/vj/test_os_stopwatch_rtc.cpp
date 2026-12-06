#include "runtime/vj_os_stopwatch_rtc.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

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

void test_clock_constants_and_conversions() {
    using namespace vj::runtime;
    CHECK(kOsRtcBusClockHz == 162'000'000ull);
    CHECK(kOsRtcCpuClockHz == 486'000'000ull);
    CHECK(kOsRtcTimebaseHz == 40'500'000ull);
    CHECK(kOsRtcTicksPerFrame60Hz == 675'000ull);
    CHECK(kOsRtcTicksPerFrame50Hz == 810'000ull);

    CHECK(VjOsStopwatchRtc::ticks_to_seconds(40'500'000ull) == 1ull);
    CHECK(VjOsStopwatchRtc::ticks_to_milliseconds(40'500'000ull) == 1000ull);
    CHECK(VjOsStopwatchRtc::ticks_to_microseconds(40'500ull) == 1000ull);
    CHECK(VjOsStopwatchRtc::milliseconds_to_ticks(1000ull) == 40'500'000ull);
    CHECK(VjOsStopwatchRtc::microseconds_to_ticks(1000ull) == 40'500ull);
    CHECK(std::fabs(VjOsStopwatchRtc::ticks_to_ms_f64(kOsRtcTicksPerFrame60Hz) - (1000.0 / 60.0)) < 1e-9);
}

void test_wraparound_and_nested_stopwatches() {
    using namespace vj::runtime;
    // 32-bit wraparound safety
    const uint32_t t_start32 = 0xFFFFFFF0u;
    const uint32_t t_end32 = 0x00000010u;
    CHECK(VjOsStopwatchRtc::diff_ticks_u32(t_end32, t_start32) == 32u);

    // 64-bit wraparound safety
    const uint64_t t_start64 = std::numeric_limits<uint64_t>::max() - 99ull;
    const uint64_t t_end64 = 50ull;
    CHECK(VjOsStopwatchRtc::diff_ticks_u64(t_end64, t_start64) == 150ull);

    // Deterministic frame advancement across 32-bit boundary
    VjOsStopwatchRtc rtc(0xFFFF0000ull);
    CHECK(rtc.os_get_tick() == 0xFFFF0000u);
    rtc.advance_frames_60hz(1u);
    CHECK(rtc.os_get_time() == 0xFFFF0000ull + kOsRtcTicksPerFrame60Hz);
    CHECK(VjOsStopwatchRtc::diff_ticks_u32(rtc.os_get_tick(), 0xFFFF0000u) == static_cast<uint32_t>(kOsRtcTicksPerFrame60Hz));

    // Nested stopwatch lap timers
    rtc.reset(1000ull);
    rtc.init_stopwatch("frame");
    rtc.init_stopwatch("gx");

    CHECK(rtc.start_stopwatch("frame"));
    CHECK(!rtc.start_stopwatch("frame")); // already running
    rtc.advance_ticks(10'000ull);

    CHECK(rtc.start_stopwatch("gx"));
    rtc.advance_ticks(25'000ull);
    CHECK(rtc.check_stopwatch("gx") == 25'000ull);
    CHECK(rtc.stop_stopwatch("gx"));

    rtc.advance_ticks(5'000ull);
    CHECK(rtc.start_stopwatch("gx"));
    rtc.advance_ticks(15'000ull);
    CHECK(rtc.stop_stopwatch("gx"));

    rtc.advance_ticks(10'000ull);
    CHECK(rtc.stop_stopwatch("frame"));
    CHECK(!rtc.stop_stopwatch("frame")); // already stopped

    const auto* sw_frame = rtc.find_stopwatch("frame");
    const auto* sw_gx = rtc.find_stopwatch("gx");
    CHECK(sw_frame != nullptr && sw_gx != nullptr);
    CHECK(sw_frame->hits == 1ull && sw_frame->total_ticks == 65'000ull);
    CHECK(sw_gx->hits == 2ull && sw_gx->total_ticks == 40'000ull);
    CHECK(sw_gx->min_lap_ticks == 15'000ull && sw_gx->max_lap_ticks == 25'000ull);

    CHECK(rtc.reset_stopwatch("gx"));
    CHECK(rtc.check_stopwatch("gx") == 0ull);
}

} // namespace

int main() {
    test_clock_constants_and_conversions();
    test_wraparound_and_nested_stopwatches();

    std::cout << "VjOsStopwatchRtc tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
