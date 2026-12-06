#include "vj_present_latency_monitor.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

namespace vj::gfx {

namespace {

const char* backend_name(PresentBackendKind kind) noexcept {
    switch (kind) {
    case PresentBackendKind::Direct3D11:
        return "d3d11";
    case PresentBackendKind::Vulkan13:
        return "vulkan13";
    }
    return "unknown";
}

const char* pacing_mode_name(PresentPacingMode mode) noexcept {
    switch (mode) {
    case PresentPacingMode::OriginalLock30Hz:
        return "lock_30hz";
    case PresentPacingMode::Interpolated60Hz:
        return "interpolated_60hz";
    case PresentPacingMode::Pal50Hz:
        return "pal_50hz";
    case PresentPacingMode::UnlockedUncapped:
        return "unlocked";
    case PresentPacingMode::CustomHz:
        return "custom_hz";
    }
    return "unknown";
}

} // namespace

PresentClockSource VjPresentLatencyMonitor::make_default_clock() {
    PresentClockSource clk{};
    clk.now_ns = []() -> int64_t {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
    };
    clk.sleep_ns = [](int64_t ns) {
        if (ns > 0) {
            std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
        }
    };
    return clk;
}

double VjPresentLatencyMonitor::compute_target_hz(PresentPacingMode mode,
                                                  bool ntsc_1001_divisor,
                                                  double custom_hz) noexcept {
    switch (mode) {
    case PresentPacingMode::OriginalLock30Hz:
        return ntsc_1001_divisor ? (30000.0 / 1001.0) : 30.0;
    case PresentPacingMode::Interpolated60Hz:
        return ntsc_1001_divisor ? (60000.0 / 1001.0) : 60.0;
    case PresentPacingMode::Pal50Hz:
        return 50.0;
    case PresentPacingMode::UnlockedUncapped:
        return 0.0;
    case PresentPacingMode::CustomHz:
        return std::clamp<double>(custom_hz, 15.0, 500.0);
    }
    return 60.0;
}

int64_t VjPresentLatencyMonitor::compute_target_period_ns(PresentPacingMode mode,
                                                          bool ntsc_1001_divisor,
                                                          double custom_hz) noexcept {
    const double hz = compute_target_hz(mode, ntsc_1001_divisor, custom_hz);
    if (hz <= 0.0) {
        return 0;
    }
    return static_cast<int64_t>(std::llround(1'000'000'000.0 / hz));
}

double VjPresentLatencyMonitor::compute_percentile_sorted(const std::vector<double>& sorted_ms,
                                                          double pct_0_to_100) noexcept {
    if (sorted_ms.empty()) {
        return 0.0;
    }
    const double clamped = std::clamp<double>(pct_0_to_100, 0.0, 100.0);
    if (sorted_ms.size() == 1u) {
        return sorted_ms.front();
    }
    const double rank = (clamped / 100.0) * static_cast<double>(sorted_ms.size() - 1u);
    const auto   lo   = static_cast<std::size_t>(std::floor(rank));
    const auto   hi   = static_cast<std::size_t>(std::ceil(rank));
    const double frac = rank - static_cast<double>(lo);
    return sorted_ms[lo] + (sorted_ms[hi] - sorted_ms[lo]) * frac;
}

std::size_t VjPresentLatencyMonitor::classify_bucket(double frame_ms) noexcept {
    if (frame_ms < 8.0) {
        return 0u;
    }
    if (frame_ms < 12.0) {
        return 1u;
    }
    if (frame_ms < 16.75) {
        return 2u;
    }
    if (frame_ms < 20.0) {
        return 3u;
    }
    if (frame_ms < 33.4) {
        return 4u;
    }
    if (frame_ms < 50.0) {
        return 5u;
    }
    return 6u;
}

VjPresentLatencyMonitor::VjPresentLatencyMonitor(PresentMonitorConfig cfg, PresentClockSource clock)
    : clock_(std::move(clock)) {
    if (!clock_.now_ns || !clock_.sleep_ns) {
        PresentClockSource fallback = make_default_clock();
        if (!clock_.now_ns) {
            clock_.now_ns = std::move(fallback.now_ns);
        }
        if (!clock_.sleep_ns) {
            clock_.sleep_ns = std::move(fallback.sleep_ns);
        }
    }
    configure(cfg);
}

void VjPresentLatencyMonitor::configure(const PresentMonitorConfig& cfg) {
    cfg_ = cfg;
    if (cfg_.window_capacity == 0u) {
        cfg_.window_capacity = 60u;
    }
    if (cfg_.drop_threshold_ratio < 1.05) {
        cfg_.drop_threshold_ratio = 1.05;
    }
    if (cfg_.waitable_max_latency == 0u) {
        cfg_.waitable_max_latency = 1u;
    }
    target_hz_        = compute_target_hz(cfg_.pacing_mode, cfg_.ntsc_1001_divisor, cfg_.custom_hz);
    target_period_ns_ = compute_target_period_ns(cfg_.pacing_mode, cfg_.ntsc_1001_divisor, cfg_.custom_hz);
    ring_.assign(cfg_.window_capacity, PresentLatencySample{});
    reset();
}

void VjPresentLatencyMonitor::reset() noexcept {
    has_last_ts_    = false;
    last_ts_ns_     = 0;
    total_frames_   = 0ull;
    dropped_frames_ = 0ull;
    ring_cursor_    = 0u;
    ring_filled_    = 0u;
}

PresentStepResult VjPresentLatencyMonitor::end_frame_and_pace(double present_wait_ms) {
    PresentStepResult out{};
    const int64_t now = clock_.now_ns();
    if (!has_last_ts_) {
        has_last_ts_ = true;
        last_ts_ns_  = now;
        const double nominal_ms = (target_period_ns_ > 0)
                                      ? (static_cast<double>(target_period_ns_) / 1'000'000.0)
                                      : 0.0;
        out.sample = record_frame_time_ms(nominal_ms, present_wait_ms);
        return out;
    }

    int64_t elapsed_ns = now - last_ts_ns_;
    if (elapsed_ns < 0) {
        elapsed_ns = 0;
    }

    // Pace only when a target period is active and VRR does not bypass sleep
    if (target_period_ns_ > 0 && cfg_.pacing_mode != PresentPacingMode::UnlockedUncapped) {
        const int64_t remaining_ns = target_period_ns_ - elapsed_ns;
        if (remaining_ns > 0 && !cfg_.vrr_enabled) {
            clock_.sleep_ns(remaining_ns);
            out.slept_ns = remaining_ns;
        }
    }

    const int64_t post_now = clock_.now_ns();
    int64_t final_ns = post_now - last_ts_ns_;
    if (final_ns < 0) {
        final_ns = 0;
    }
    last_ts_ns_ = post_now;

    const double frame_ms = static_cast<double>(final_ns) / 1'000'000.0;
    out.sample = record_frame_time_ms(frame_ms, present_wait_ms);
    return out;
}

PresentLatencySample VjPresentLatencyMonitor::record_frame_time_ms(double frame_time_ms,
                                                                   double present_wait_ms) {
    const double clean_frame_ms = (frame_time_ms >= 0.0 && std::isfinite(frame_time_ms)) ? frame_time_ms : 0.0;
    const double clean_wait_ms  = (present_wait_ms >= 0.0 && std::isfinite(present_wait_ms)) ? present_wait_ms : 0.0;
    const double target_ms      = static_cast<double>(target_period_ns_) / 1'000'000.0;

    bool dropped = false;
    if (target_ms > 0.0 && !cfg_.vrr_enabled) {
        dropped = (clean_frame_ms > (target_ms * cfg_.drop_threshold_ratio));
    } else if (cfg_.vrr_enabled && target_ms > 0.0) {
        // Under VRR, minor micro-variance is absorbed; only severe stalls (> 2.0x target) count as dropped
        dropped = (clean_frame_ms > (target_ms * 2.0));
    }

    PresentLatencySample s{};
    s.frame_index     = total_frames_;
    s.frame_time_ms   = clean_frame_ms;
    s.present_wait_ms = clean_wait_ms;
    s.jitter_ms       = (target_ms > 0.0) ? (clean_frame_ms - target_ms) : 0.0;
    s.dropped         = dropped;
    s.vrr_active      = cfg_.vrr_enabled;

    ring_[ring_cursor_] = s;
    ring_cursor_        = (ring_cursor_ + 1u) % ring_.size();
    if (ring_filled_ < ring_.size()) {
        ++ring_filled_;
    }

    ++total_frames_;
    if (dropped) {
        ++dropped_frames_;
    }
    return s;
}

PresentLatencyHistogram VjPresentLatencyMonitor::build_histogram() const {
    PresentLatencyHistogram h{};
    h.backend          = cfg_.backend;
    h.pacing_mode      = cfg_.pacing_mode;
    h.vrr_enabled      = cfg_.vrr_enabled;
    h.target_hz        = target_hz_;
    h.target_period_ms = static_cast<double>(target_period_ns_) / 1'000'000.0;
    h.sample_count     = ring_filled_;
    h.total_frames     = total_frames_;
    h.dropped_frames   = dropped_frames_;
    if (total_frames_ > 0ull) {
        h.drop_rate_percent = (100.0 * static_cast<double>(dropped_frames_)) / static_cast<double>(total_frames_);
    }

    if (ring_filled_ == 0u) {
        return h;
    }

    std::vector<double> sorted_ms;
    sorted_ms.reserve(ring_filled_);

    double sum_ms        = 0.0;
    double sum_abs_jit   = 0.0;
    double sum_wait_ms   = 0.0;

    for (std::size_t i = 0u; i < ring_filled_; ++i) {
        const auto& s = ring_[i];
        sorted_ms.push_back(s.frame_time_ms);
        sum_ms      += s.frame_time_ms;
        sum_abs_jit += std::fabs(s.jitter_ms);
        sum_wait_ms += s.present_wait_ms;
        ++h.buckets[classify_bucket(s.frame_time_ms)];
    }

    std::sort(sorted_ms.begin(), sorted_ms.end());

    const double denom    = static_cast<double>(ring_filled_);
    h.low_ms              = sorted_ms.front();
    h.high_ms             = sorted_ms.back();
    h.avg_ms              = sum_ms / denom;
    h.p50_ms              = compute_percentile_sorted(sorted_ms, 50.0);
    h.p95_ms              = compute_percentile_sorted(sorted_ms, 95.0);
    h.p99_ms              = compute_percentile_sorted(sorted_ms, 99.0);
    h.avg_jitter_abs_ms   = sum_abs_jit / denom;
    h.avg_present_wait_ms = sum_wait_ms / denom;
    if (h.avg_ms > 0.0) {
        h.effective_fps = 1000.0 / h.avg_ms;
    }
    return h;
}

std::string VjPresentLatencyMonitor::export_telemetry_json() const {
    const PresentLatencyHistogram h = build_histogram();
    char buf[1024]{};
    std::snprintf(
        buf,
        sizeof(buf),
        "{\"backend\":\"%s\",\"pacing_mode\":\"%s\",\"vrr_enabled\":%s,"
        "\"target_hz\":%.3f,\"target_period_ms\":%.3f,\"sample_count\":%zu,"
        "\"total_frames\":%llu,\"dropped_frames\":%llu,\"drop_rate_percent\":%.2f,"
        "\"p50_ms\":%.3f,\"p95_ms\":%.3f,\"p99_ms\":%.3f,\"avg_ms\":%.3f,"
        "\"effective_fps\":%.2f,\"avg_jitter_abs_ms\":%.3f,\"avg_present_wait_ms\":%.3f,"
        "\"waitable_max_latency\":%u,\"buckets\":[%u,%u,%u,%u,%u,%u,%u]}",
        backend_name(h.backend),
        pacing_mode_name(h.pacing_mode),
        h.vrr_enabled ? "true" : "false",
        h.target_hz,
        h.target_period_ms,
        h.sample_count,
        static_cast<unsigned long long>(h.total_frames),
        static_cast<unsigned long long>(h.dropped_frames),
        h.drop_rate_percent,
        h.p50_ms,
        h.p95_ms,
        h.p99_ms,
        h.avg_ms,
        h.effective_fps,
        h.avg_jitter_abs_ms,
        h.avg_present_wait_ms,
        cfg_.waitable_max_latency,
        h.buckets[0],
        h.buckets[1],
        h.buckets[2],
        h.buckets[3],
        h.buckets[4],
        h.buckets[5],
        h.buckets[6]);
    return std::string(buf);
}

} // namespace vj::gfx
