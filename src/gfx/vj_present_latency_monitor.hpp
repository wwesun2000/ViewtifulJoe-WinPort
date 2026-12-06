#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Dual-Backend Present Latency Monitor,
// 30/60 FPS Pacer & Jitter Histogram
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Present* identifiers to coexist cleanly with
// vj_swapchain_pacing.hpp and vj_perf_telemetry.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace vj::gfx {

enum class PresentPacingMode : uint8_t {
    OriginalLock30Hz     = 0u, // 30000 / 1001 Hz (~29.97 Hz) or 30.00 Hz GC 30fps lock
    Interpolated60Hz     = 1u, // 60000 / 1001 Hz (~59.94 Hz) NTSC 60fps interpolated
    Pal50Hz              = 2u, // 50.00 Hz PAL
    UnlockedUncapped     = 3u, // Uncapped / VRR immediate present
    CustomHz             = 4u
};

enum class PresentBackendKind : uint8_t {
    Direct3D11 = 0u,
    Vulkan13   = 1u
};

struct PresentClockSource {
    std::function<int64_t()>     now_ns{};
    std::function<void(int64_t)> sleep_ns{};
};

struct PresentMonitorConfig {
    PresentBackendKind backend                 = PresentBackendKind::Vulkan13;
    PresentPacingMode  pacing_mode             = PresentPacingMode::Interpolated60Hz;
    bool               ntsc_1001_divisor       = true;  // 60000/1001 vs exact 60.0
    bool               vrr_enabled             = false; // Variable Refresh Rate (G-Sync/FreeSync)
    double             custom_hz               = 60.0;
    double             drop_threshold_ratio    = 1.5;   // frame > target * ratio counts as dropped
    std::size_t        window_capacity         = 300u;
    uint32_t           waitable_max_latency    = 2u;    // DXGI waitable swapchain / Vk present queue depth
};

struct PresentLatencySample {
    uint64_t frame_index     = 0ull;
    double   frame_time_ms   = 0.0;
    double   present_wait_ms = 0.0;
    double   jitter_ms       = 0.0; // frame_time_ms - target_period_ms (0 for uncapped)
    bool     dropped         = false;
    bool     vrr_active      = false;
};

struct PresentLatencyHistogram {
    PresentBackendKind backend             = PresentBackendKind::Vulkan13;
    PresentPacingMode  pacing_mode         = PresentPacingMode::Interpolated60Hz;
    bool               vrr_enabled         = false;
    double             target_hz           = 0.0;
    double             target_period_ms    = 0.0;
    std::size_t        sample_count        = 0u;
    uint64_t           total_frames        = 0ull;
    uint64_t           dropped_frames      = 0ull;
    double             drop_rate_percent   = 0.0;
    double             low_ms              = 0.0;
    double             avg_ms              = 0.0;
    double             p50_ms              = 0.0;
    double             p95_ms              = 0.0;
    double             p99_ms              = 0.0;
    double             high_ms             = 0.0;
    double             avg_jitter_abs_ms   = 0.0;
    double             avg_present_wait_ms = 0.0;
    double             effective_fps       = 0.0;
    // Buckets (ms): [0:<8, 1:8-12, 2:12-16.7, 3:16.7-20, 4:20-33.4, 5:33.4-50, 6:>=50]
    std::array<uint32_t, 7> buckets{};
};

struct PresentStepResult {
    PresentLatencySample sample{};
    int64_t              slept_ns = 0;
};

class VjPresentLatencyMonitor {
public:
    explicit VjPresentLatencyMonitor(PresentMonitorConfig cfg = {}, PresentClockSource clock = {});

    [[nodiscard]] static double compute_target_hz(PresentPacingMode mode,
                                                  bool ntsc_1001_divisor = true,
                                                  double custom_hz = 60.0) noexcept;

    [[nodiscard]] static int64_t compute_target_period_ns(PresentPacingMode mode,
                                                          bool ntsc_1001_divisor = true,
                                                          double custom_hz = 60.0) noexcept;

    [[nodiscard]] static double compute_percentile_sorted(const std::vector<double>& sorted_ms,
                                                          double pct_0_to_100) noexcept;

    void configure(const PresentMonitorConfig& cfg);
    void reset() noexcept;

    // Deterministic mock-clock friendly step: advances sleep_ns if ahead of deadline, never busy-spins.
    PresentStepResult end_frame_and_pace(double present_wait_ms = 0.0);

    // Direct sample ingestion for offline or external present timing capture.
    PresentLatencySample record_frame_time_ms(double frame_time_ms, double present_wait_ms = 0.0);

    [[nodiscard]] PresentLatencyHistogram build_histogram() const;
    [[nodiscard]] std::string export_telemetry_json() const;

    [[nodiscard]] const PresentMonitorConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] double target_hz() const noexcept { return target_hz_; }
    [[nodiscard]] int64_t target_period_ns() const noexcept { return target_period_ns_; }
    [[nodiscard]] uint64_t total_frames() const noexcept { return total_frames_; }
    [[nodiscard]] uint64_t dropped_frames() const noexcept { return dropped_frames_; }

private:
    static std::size_t classify_bucket(double frame_ms) noexcept;
    static PresentClockSource make_default_clock();

    PresentMonitorConfig              cfg_{};
    PresentClockSource                clock_{};
    double                            target_hz_        = 60.0 / 1.001;
    int64_t                           target_period_ns_ = 16683333;
    bool                              has_last_ts_      = false;
    int64_t                           last_ts_ns_       = 0;
    uint64_t                          total_frames_     = 0ull;
    uint64_t                          dropped_frames_   = 0ull;
    std::vector<PresentLatencySample> ring_{};
    std::size_t                       ring_cursor_      = 0u;
    std::size_t                       ring_filled_      = 0u;
};

} // namespace vj::gfx
