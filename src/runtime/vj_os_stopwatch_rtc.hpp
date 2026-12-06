#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room GameCube High-Resolution Bus/CPU OSClock,
// 40.5 MHz Timebase, Tick Wraparound Math & OSStopwatch Nested Lap Profiler
// Standalone C++20; uses distinct OsRtc* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>

#include "runtime/vj_perf_telemetry.hpp"

namespace vj::runtime {

inline constexpr uint64_t kOsRtcBusClockHz = 162'000'000ull;
inline constexpr uint64_t kOsRtcCpuClockHz = 486'000'000ull;
inline constexpr uint64_t kOsRtcTimebaseHz = kOsRtcBusClockHz / 4ull; // 40,500,000 Hz
inline constexpr uint64_t kOsRtcTicksPerFrame60Hz = kOsRtcTimebaseHz / 60ull; // 675,000 ticks
inline constexpr uint64_t kOsRtcTicksPerFrame50Hz = kOsRtcTimebaseHz / 50ull; // 810,000 ticks

struct OsRtcStopwatch {
    std::string name;
    bool running = false;
    uint64_t start_tick = 0ull;
    uint64_t total_ticks = 0ull;
    uint64_t min_lap_ticks = 0ull;
    uint64_t max_lap_ticks = 0ull;
    uint64_t hits = 0ull;
};

class VjOsStopwatchRtc {
public:
    explicit VjOsStopwatchRtc(uint64_t initial_timebase = 0ull) noexcept
        : timebase_(initial_timebase) {}

    void reset(uint64_t initial_timebase = 0ull);

    // ---- Timebase & Clock Advancement ----
    void set_timebase(uint64_t ticks) noexcept { timebase_ = ticks; }
    void advance_ticks(uint64_t delta_ticks) noexcept { timebase_ += delta_ticks; }
    void advance_frames_60hz(uint32_t frame_count = 1u) noexcept {
        timebase_ += static_cast<uint64_t>(frame_count) * kOsRtcTicksPerFrame60Hz;
    }
    void advance_frames_50hz(uint32_t frame_count = 1u) noexcept {
        timebase_ += static_cast<uint64_t>(frame_count) * kOsRtcTicksPerFrame50Hz;
    }

    [[nodiscard]] uint64_t os_get_time() const noexcept { return timebase_; }
    [[nodiscard]] uint32_t os_get_tick() const noexcept { return static_cast<uint32_t>(timebase_ & 0xFFFFFFFFull); }

    // ---- Wraparound-Safe Tick Deltas ----
    [[nodiscard]] static constexpr uint32_t diff_ticks_u32(uint32_t end_tick, uint32_t start_tick) noexcept {
        return static_cast<uint32_t>(end_tick - start_tick);
    }
    [[nodiscard]] static constexpr uint64_t diff_ticks_u64(uint64_t end_time, uint64_t start_time) noexcept {
        return static_cast<uint64_t>(end_time - start_time);
    }

    // ---- Exact Dolphin SDK OSTicksTo* Conversions ----
    [[nodiscard]] static constexpr uint64_t ticks_to_seconds(uint64_t ticks) noexcept {
        return ticks / kOsRtcTimebaseHz;
    }
    [[nodiscard]] static constexpr uint64_t ticks_to_milliseconds(uint64_t ticks) noexcept {
        return (ticks * 1000ull) / kOsRtcTimebaseHz;
    }
    [[nodiscard]] static constexpr uint64_t ticks_to_microseconds(uint64_t ticks) noexcept {
        return (ticks * 1'000'000ull) / kOsRtcTimebaseHz;
    }
    [[nodiscard]] static constexpr uint64_t milliseconds_to_ticks(uint64_t ms) noexcept {
        return (ms * kOsRtcTimebaseHz) / 1000ull;
    }
    [[nodiscard]] static constexpr uint64_t microseconds_to_ticks(uint64_t us) noexcept {
        return (us * kOsRtcTimebaseHz) / 1'000'000ull;
    }
    [[nodiscard]] static constexpr double ticks_to_ms_f64(uint64_t ticks) noexcept {
        return (static_cast<double>(ticks) * 1000.0) / static_cast<double>(kOsRtcTimebaseHz);
    }

    // ---- OSStopwatch Nested Lap Timer API ----
    void init_stopwatch(const std::string& name);
    bool start_stopwatch(const std::string& name);
    bool stop_stopwatch(const std::string& name);
    bool reset_stopwatch(const std::string& name);
    [[nodiscard]] uint64_t check_stopwatch(const std::string& name) const noexcept;
    [[nodiscard]] const OsRtcStopwatch* find_stopwatch(const std::string& name) const noexcept;

private:
    uint64_t timebase_ = 0ull;
    std::unordered_map<std::string, OsRtcStopwatch> stopwatches_;
};

} // namespace vj::runtime
