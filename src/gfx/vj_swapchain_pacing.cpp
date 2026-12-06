#include "vj_swapchain_pacing.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

namespace vj::gfx {

namespace {

inline double percentile_from_sorted(const std::vector<double>& sorted, double p) noexcept {
    if (sorted.empty()) {
        return 0.0;
    }
    const double clamped = std::clamp(p, 0.0, 1.0);
    const double idx_f   = clamped * static_cast<double>(sorted.size() - 1u);
    const size_t lo      = static_cast<size_t>(std::floor(idx_f));
    const size_t hi      = std::min(sorted.size() - 1u, lo + 1u);
    const double frac    = idx_f - static_cast<double>(lo);
    return sorted[lo] + (sorted[hi] - sorted[lo]) * frac;
}

} // namespace

PacingClock VjSwapchainPacer::make_default_clock() {
    PacingClock clk{};
    clk.now_ns = []() -> int64_t {
        const auto now = std::chrono::steady_clock::now().time_since_epoch();
        return std::chrono::duration_cast<std::chrono::nanoseconds>(now).count();
    };
    clk.sleep_for_ns = [](int64_t ns) {
        if (ns > 0) {
            std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
        }
    };
    return clk;
}

double VjSwapchainPacer::refresh_hz_for_target(PacingTarget target, double custom_hz) noexcept {
    switch (target) {
        case PacingTarget::GcNtsc5994: return 60000.0 / 1001.0;
        case PacingTarget::GcPal50:    return 50.0;
        case PacingTarget::Pc60:       return 60.0;
        case PacingTarget::Pc120:      return 120.0;
        case PacingTarget::Pc144:      return 144.0;
        case PacingTarget::CustomHz:   return std::clamp(custom_hz, 15.0, 1000.0);
    }
    return 60.0;
}

int64_t VjSwapchainPacer::period_ns_for_target(PacingTarget target, double custom_hz) noexcept {
    const double hz = refresh_hz_for_target(target, custom_hz);
    return static_cast<int64_t>(std::llround(1000000000.0 / hz));
}

VjSwapchainPacer::VjSwapchainPacer(PacingConfig cfg, PacingClock clock)
    : clock_(std::move(clock)) {
    if (!clock_.now_ns || !clock_.sleep_for_ns) {
        clock_ = make_default_clock();
    }
    configure(cfg);
}

void VjSwapchainPacer::configure(const PacingConfig& cfg) {
    cfg_                  = cfg;
    cfg_.histogram_window = std::max<size_t>(1u, cfg.histogram_window);
    cfg_.spin_headroom_ns = std::max<int64_t>(0, cfg.spin_headroom_ns);
    target_hz_            = refresh_hz_for_target(cfg_.target, cfg_.custom_hz);
    target_period_ns_     = period_ns_for_target(cfg_.target, cfg_.custom_hz);
    reset();
}

void VjSwapchainPacer::reset() {
    has_started_           = false;
    last_frame_end_ns_     = 0;
    next_deadline_ns_      = 0;
    total_frames_          = 0u;
    missed_deadline_count_ = 0u;
    ring_ns_.assign(cfg_.histogram_window, 0);
    ring_cursor_ = 0u;
    ring_filled_ = 0u;
}

FramePaceOutcome VjSwapchainPacer::pace_next_frame() {
    FramePaceOutcome out{};
    const int64_t enter_ns = clock_.now_ns();

    if (!has_started_) {
        has_started_       = true;
        last_frame_end_ns_ = enter_ns;
        next_deadline_ns_  = enter_ns + target_period_ns_;
        out.frame_time_ns  = target_period_ns_;
        record_frame_time_ns(target_period_ns_, false);
        return out;
    }

    int64_t now = enter_ns;
    if (now < next_deadline_ns_) {
        const int64_t remaining = next_deadline_ns_ - now;
        if (remaining > cfg_.spin_headroom_ns) {
            const int64_t sleep_req = remaining - cfg_.spin_headroom_ns;
            const int64_t before_sl = now;
            clock_.sleep_for_ns(sleep_req);
            now          = clock_.now_ns();
            out.slept_ns = std::max<int64_t>(0, now - before_sl);
        }

        const int64_t spin_start = now;
        while (now < next_deadline_ns_) {
            now = clock_.now_ns();
        }
        out.spun_ns = std::max<int64_t>(0, now - spin_start);
    } else {
        out.missed_deadline = true;
    }

    out.frame_time_ns = std::max<int64_t>(0, now - last_frame_end_ns_);
    out.jitter_ns     = out.frame_time_ns - target_period_ns_;
    last_frame_end_ns_ = now;

    // Advance deadline cleanly, re-anchoring if stall exceeds max_catchup_steps
    next_deadline_ns_ += target_period_ns_;
    const int64_t max_lag = static_cast<int64_t>(cfg_.max_catchup_steps) * target_period_ns_;
    if (now - next_deadline_ns_ > max_lag) {
        next_deadline_ns_ = now + target_period_ns_;
    }

    record_frame_time_ns(out.frame_time_ns, out.missed_deadline);
    return out;
}

void VjSwapchainPacer::record_frame_time_ns(int64_t frame_ns, bool missed_deadline) {
    ++total_frames_;
    if (missed_deadline) {
        ++missed_deadline_count_;
    }
    ring_ns_[ring_cursor_] = std::max<int64_t>(0, frame_ns);
    ring_cursor_           = (ring_cursor_ + 1u) % ring_ns_.size();
    if (ring_filled_ < ring_ns_.size()) {
        ++ring_filled_;
    }
}

size_t VjSwapchainPacer::bucket_index_for_ms(double ms) noexcept {
    if (ms < 8.0)  { return 0u; }
    if (ms < 12.0) { return 1u; }
    if (ms < 16.0) { return 2u; }
    if (ms < 17.0) { return 3u; }
    if (ms < 20.0) { return 4u; }
    if (ms < 33.0) { return 5u; }
    return 6u;
}

FrameTimeHistogram VjSwapchainPacer::compute_histogram() const {
    FrameTimeHistogram h{};
    h.sample_count          = ring_filled_;
    h.missed_deadline_count = missed_deadline_count_;
    if (ring_filled_ == 0u) {
        return h;
    }

    std::vector<double> sorted_ms;
    sorted_ms.reserve(ring_filled_);
    double sum_ms = 0.0;

    for (size_t i = 0u; i < ring_filled_; ++i) {
        const double ms = static_cast<double>(ring_ns_[i]) / 1000000.0;
        sorted_ms.push_back(ms);
        sum_ms += ms;
        ++h.ms_buckets[bucket_index_for_ms(ms)];
    }

    std::sort(sorted_ms.begin(), sorted_ms.end());
    h.min_ms        = sorted_ms.front();
    h.max_ms        = sorted_ms.back();
    h.avg_ms        = sum_ms / static_cast<double>(ring_filled_);
    h.p50_ms        = percentile_from_sorted(sorted_ms, 0.50);
    h.p95_ms        = percentile_from_sorted(sorted_ms, 0.95);
    h.p99_ms        = percentile_from_sorted(sorted_ms, 0.99);
    h.effective_fps = (h.avg_ms > 0.0) ? (1000.0 / h.avg_ms) : 0.0;
    return h;
}

} // namespace vj::gfx
