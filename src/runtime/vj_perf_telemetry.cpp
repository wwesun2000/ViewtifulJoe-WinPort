#include "vj_perf_telemetry.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace vj::runtime {

void VjPerfTelemetry::reset() noexcept {
    write_count_.store(0ull, std::memory_order_release);
    cumulative_dvd_reads_.store(0ull, std::memory_order_release);
    cumulative_dvd_bytes_.store(0ull, std::memory_order_release);
    for (auto& slot : ring_) {
        const uint64_t s = slot.seq.load(std::memory_order_relaxed);
        slot.seq.store((s & ~1ull) + 1ull, std::memory_order_release);
        slot.sample = PerfFrameSample{};
        slot.seq.store((s & ~1ull) + 2ull, std::memory_order_release);
    }
}

void VjPerfTelemetry::record_frame(const PerfFrameSample& sample) noexcept {
    PerfFrameSample clean = sample;
    if (!std::isfinite(clean.frame_duration_ms) || clean.frame_duration_ms < 0.0) {
        clean.frame_duration_ms = 0.0;
    }

    const uint64_t idx  = write_count_.load(std::memory_order_relaxed);
    RingSlot&      slot = ring_[static_cast<size_t>(idx % kRingCapacity)];

    const uint64_t s = slot.seq.load(std::memory_order_relaxed);
    slot.seq.store(s + 1ull, std::memory_order_release); // odd: writer active
    slot.sample = clean;
    slot.seq.store(s + 2ull, std::memory_order_release); // even: write complete

    cumulative_dvd_reads_.fetch_add(clean.dvd_reads, std::memory_order_relaxed);
    cumulative_dvd_bytes_.fetch_add(clean.dvd_bytes_read, std::memory_order_relaxed);
    write_count_.store(idx + 1ull, std::memory_order_release);
}

bool VjPerfTelemetry::read_slot_consistent(const RingSlot& slot, PerfFrameSample& out_sample) noexcept {
    for (int attempt = 0; attempt < 8; ++attempt) {
        const uint64_t s1 = slot.seq.load(std::memory_order_acquire);
        if ((s1 & 1ull) != 0ull) {
            continue;
        }
        const PerfFrameSample copy = slot.sample;
        std::atomic_thread_fence(std::memory_order_acquire);
        const uint64_t s2 = slot.seq.load(std::memory_order_acquire);
        if (s1 == s2) {
            out_sample = copy;
            return true;
        }
    }
    return false;
}

std::vector<PerfFrameSample> VjPerfTelemetry::snapshot_window() const {
    const uint64_t total = write_count_.load(std::memory_order_acquire);
    if (total == 0ull) {
        return {};
    }

    const size_t count = static_cast<size_t>(
        total < static_cast<uint64_t>(kRingCapacity) ? total : static_cast<uint64_t>(kRingCapacity)
    );
    const uint64_t oldest_idx = total - static_cast<uint64_t>(count);

    std::vector<PerfFrameSample> out;
    out.reserve(count);
    for (size_t i = 0u; i < count; ++i) {
        const size_t slot_idx = static_cast<size_t>((oldest_idx + i) % kRingCapacity);
        PerfFrameSample sample;
        if (read_slot_consistent(ring_[slot_idx], sample)) {
            out.push_back(sample);
        }
    }
    return out;
}

double VjPerfTelemetry::compute_percentile_sorted(
    const std::vector<double>& sorted_values,
    double percentile_0_to_100
) noexcept {
    if (sorted_values.empty()) {
        return 0.0;
    }
    if (sorted_values.size() == 1u) {
        return sorted_values[0];
    }
    double p = percentile_0_to_100;
    if (!std::isfinite(p) || p <= 0.0) {
        return sorted_values.front();
    }
    if (p >= 100.0) {
        return sorted_values.back();
    }

    const double rank = (p / 100.0) * static_cast<double>(sorted_values.size() - 1u);
    const size_t lo   = static_cast<size_t>(std::floor(rank));
    const size_t hi   = static_cast<size_t>(std::ceil(rank));
    const double frac = rank - static_cast<double>(lo);
    return sorted_values[lo] + (sorted_values[hi] - sorted_values[lo]) * frac;
}

PerfTelemetrySummary VjPerfTelemetry::summarize() const {
    PerfTelemetrySummary sum{};
    sum.total_frames_recorded = write_count_.load(std::memory_order_acquire);
    sum.ring_wrapped          = sum.total_frames_recorded > static_cast<uint64_t>(kRingCapacity);
    sum.cumulative_dvd_reads  = cumulative_dvd_reads_.load(std::memory_order_acquire);
    sum.cumulative_dvd_bytes  = cumulative_dvd_bytes_.load(std::memory_order_acquire);

    const std::vector<PerfFrameSample> samples = snapshot_window();
    if (samples.empty()) {
        return sum;
    }

    sum.window_sample_count = static_cast<uint32_t>(samples.size());

    std::vector<double> durations;
    durations.reserve(samples.size());

    double   total_ms      = 0.0;
    uint64_t total_insns   = 0ull;
    uint64_t total_draws   = 0ull;
    uint64_t total_tris    = 0ull;
    uint64_t total_voices  = 0ull;

    for (const auto& s : samples) {
        const double d = (std::isfinite(s.frame_duration_ms) && s.frame_duration_ms >= 0.0)
                             ? s.frame_duration_ms
                             : 0.0;
        durations.push_back(d);
        total_ms    += d;
        total_insns += s.ppc_insns;
        total_draws += s.gx_draw_calls;
        total_tris  += s.gx_triangles;
        total_voices += s.active_ax_voices;

        sum.window_dvd_reads += s.dvd_reads;
        sum.window_dvd_bytes += s.dvd_bytes_read;

        if (s.gx_draw_calls > sum.max_gx_draw_calls) {
            sum.max_gx_draw_calls = s.gx_draw_calls;
        }
        if (s.gx_triangles > sum.max_gx_triangles) {
            sum.max_gx_triangles = s.gx_triangles;
        }
        if (s.active_ax_voices > sum.max_ax_voices) {
            sum.max_ax_voices = s.active_ax_voices;
        }
        if (d > 16.7) {
            ++sum.frames_over_16_7ms;
        }
        if (d > 33.3) {
            ++sum.frames_over_33_3ms;
        }
    }

    std::sort(durations.begin(), durations.end());
    const double n = static_cast<double>(samples.size());

    sum.min_frame_ms = durations.front();
    sum.max_frame_ms = durations.back();
    sum.avg_frame_ms = total_ms / n;
    sum.p50_frame_ms = compute_percentile_sorted(durations, 50.0);
    sum.p95_frame_ms = compute_percentile_sorted(durations, 95.0);
    sum.p99_frame_ms = compute_percentile_sorted(durations, 99.0);
    sum.avg_fps      = (sum.avg_frame_ms > 1e-6) ? (1000.0 / sum.avg_frame_ms) : 0.0;

    sum.window_ppc_insns = total_insns;
    const double total_sec = total_ms / 1000.0;
    if (total_sec > 1e-9) {
        sum.ppc_insns_per_sec = static_cast<double>(total_insns) / total_sec;
        sum.ppc_mips          = sum.ppc_insns_per_sec / 1.0e6;
    }

    sum.avg_gx_draw_calls = static_cast<double>(total_draws) / n;
    sum.avg_gx_triangles  = static_cast<double>(total_tris) / n;
    sum.avg_ax_voices     = static_cast<double>(total_voices) / n;
    return sum;
}

std::string VjPerfTelemetry::format_summary_json(const PerfTelemetrySummary& s) {
    auto safe_double = [](double v) noexcept -> double {
        return std::isfinite(v) ? v : 0.0;
    };

    std::ostringstream os;
    os << std::fixed << std::setprecision(3);
    os << "{"
       << "\"total_frames_recorded\":" << s.total_frames_recorded << ","
       << "\"window_sample_count\":" << s.window_sample_count << ","
       << "\"ring_capacity\":" << kRingCapacity << ","
       << "\"ring_wrapped\":" << (s.ring_wrapped ? "true" : "false") << ","
       << "\"frame_ms\":{"
       << "\"min\":" << safe_double(s.min_frame_ms) << ","
       << "\"avg\":" << safe_double(s.avg_frame_ms) << ","
       << "\"p50\":" << safe_double(s.p50_frame_ms) << ","
       << "\"p95\":" << safe_double(s.p95_frame_ms) << ","
       << "\"p99\":" << safe_double(s.p99_frame_ms) << ","
       << "\"max\":" << safe_double(s.max_frame_ms)
       << "},"
       << "\"avg_fps\":" << safe_double(s.avg_fps) << ","
       << "\"ppc\":{"
       << "\"window_insns\":" << s.window_ppc_insns << ","
       << "\"insns_per_sec\":" << safe_double(s.ppc_insns_per_sec) << ","
       << "\"mips\":" << safe_double(s.ppc_mips)
       << "},"
       << "\"gx\":{"
       << "\"avg_draw_calls\":" << safe_double(s.avg_gx_draw_calls) << ","
       << "\"max_draw_calls\":" << s.max_gx_draw_calls << ","
       << "\"avg_triangles\":" << safe_double(s.avg_gx_triangles) << ","
       << "\"max_triangles\":" << s.max_gx_triangles
       << "},"
       << "\"dvd\":{"
       << "\"window_reads\":" << s.window_dvd_reads << ","
       << "\"window_bytes\":" << s.window_dvd_bytes << ","
       << "\"cumulative_reads\":" << s.cumulative_dvd_reads << ","
       << "\"cumulative_bytes\":" << s.cumulative_dvd_bytes
       << "},"
       << "\"audio\":{"
       << "\"avg_ax_voices\":" << safe_double(s.avg_ax_voices) << ","
       << "\"max_ax_voices\":" << s.max_ax_voices
       << "},"
       << "\"stutter\":{"
       << "\"frames_over_16_7ms\":" << s.frames_over_16_7ms << ","
       << "\"frames_over_33_3ms\":" << s.frames_over_33_3ms
       << "}"
       << "}";
    return os.str();
}

} // namespace vj::runtime
