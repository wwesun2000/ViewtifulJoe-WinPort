#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace vj::gfx {

enum class PacingTarget : uint8_t {
    GcNtsc5994 = 0u, // 60000 / 1001 Hz (~59.94 Hz)
    GcPal50    = 1u, // 50.00 Hz
    Pc60       = 2u, // 60.00 Hz
    Pc120      = 3u, // 120.00 Hz
    Pc144      = 4u, // 144.00 Hz
    CustomHz   = 5u
};

struct PacingClock {
    std::function<int64_t()>         now_ns{};
    std::function<void(int64_t)>     sleep_for_ns{};
};

struct PacingConfig {
    PacingTarget target            = PacingTarget::GcNtsc5994;
    double       custom_hz         = 60.0;
    int64_t      spin_headroom_ns  = 1500000; // 1.5 ms hybrid spin tail
    size_t       histogram_window  = 240u;
    uint32_t     max_catchup_steps = 2u;
};

struct FramePaceOutcome {
    int64_t frame_time_ns   = 0;
    int64_t slept_ns        = 0;
    int64_t spun_ns         = 0;
    int64_t jitter_ns       = 0; // actual - target_period
    bool    missed_deadline = false;
};

struct FrameTimeHistogram {
    size_t                  sample_count          = 0u;
    double                  min_ms                = 0.0;
    double                  avg_ms                = 0.0;
    double                  p50_ms                = 0.0;
    double                  p95_ms                = 0.0;
    double                  p99_ms                = 0.0;
    double                  max_ms                = 0.0;
    double                  effective_fps         = 0.0;
    uint64_t                missed_deadline_count = 0u;
    // Buckets: [0:<8ms, 1:8-12ms, 2:12-16ms, 3:16-17ms, 4:17-20ms, 5:20-33ms, 6:>=33ms]
    std::array<uint32_t, 7> ms_buckets{};
};

class VjSwapchainPacer {
public:
    explicit VjSwapchainPacer(PacingConfig cfg = {}, PacingClock clock = {});

    [[nodiscard]] static double refresh_hz_for_target(PacingTarget target, double custom_hz = 60.0) noexcept;
    [[nodiscard]] static int64_t period_ns_for_target(PacingTarget target, double custom_hz = 60.0) noexcept;

    void configure(const PacingConfig& cfg);
    void reset();

    // Executes hybrid sleep+spin pacing until the next frame deadline and updates the sliding profiler.
    FramePaceOutcome pace_next_frame();

    // Direct sample ingestion for offline or external frame-time profiling.
    void record_frame_time_ns(int64_t frame_ns, bool missed_deadline = false);

    [[nodiscard]] FrameTimeHistogram compute_histogram() const;
    [[nodiscard]] double target_hz() const noexcept { return target_hz_; }
    [[nodiscard]] int64_t target_period_ns() const noexcept { return target_period_ns_; }
    [[nodiscard]] uint64_t total_frames() const noexcept { return total_frames_; }

private:
    static PacingClock make_default_clock();
    static size_t bucket_index_for_ms(double ms) noexcept;

    PacingConfig         cfg_{};
    PacingClock          clock_{};
    double               target_hz_             = 60.0 / 1.001;
    int64_t              target_period_ns_      = 16683333;
    bool                 has_started_           = false;
    int64_t              last_frame_end_ns_     = 0;
    int64_t              next_deadline_ns_      = 0;
    uint64_t             total_frames_          = 0u;
    uint64_t             missed_deadline_count_ = 0u;
    std::vector<int64_t> ring_ns_{};
    size_t               ring_cursor_           = 0u;
    size_t               ring_filled_           = 0u;
};

} // namespace vj::gfx
