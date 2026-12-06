#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::runtime {

struct PerfFrameSample {
    uint64_t frame_index      = 0ull;
    double   frame_duration_ms = 0.0;
    uint64_t ppc_insns        = 0ull;
    uint32_t gx_draw_calls    = 0u;
    uint32_t gx_triangles     = 0u;
    uint32_t dvd_reads        = 0u;
    uint64_t dvd_bytes_read   = 0ull;
    uint32_t active_ax_voices = 0u;
};

struct PerfTelemetrySummary {
    uint64_t total_frames_recorded = 0ull;
    uint32_t window_sample_count   = 0u;
    bool     ring_wrapped          = false;

    double   min_frame_ms          = 0.0;
    double   avg_frame_ms          = 0.0;
    double   p50_frame_ms          = 0.0;
    double   p95_frame_ms          = 0.0;
    double   p99_frame_ms          = 0.0;
    double   max_frame_ms          = 0.0;
    double   avg_fps               = 0.0;

    uint64_t window_ppc_insns      = 0ull;
    double   ppc_insns_per_sec     = 0.0;
    double   ppc_mips              = 0.0;

    double   avg_gx_draw_calls     = 0.0;
    uint32_t max_gx_draw_calls     = 0u;
    double   avg_gx_triangles      = 0.0;
    uint32_t max_gx_triangles      = 0u;

    uint64_t window_dvd_reads      = 0ull;
    uint64_t window_dvd_bytes      = 0ull;
    uint64_t cumulative_dvd_reads  = 0ull;
    uint64_t cumulative_dvd_bytes  = 0ull;

    double   avg_ax_voices         = 0.0;
    uint32_t max_ax_voices         = 0u;

    uint32_t frames_over_16_7ms    = 0u;
    uint32_t frames_over_33_3ms    = 0u;
};

// Fixed-capacity 600-frame lock-free single-producer / multi-reader telemetry ring.
class VjPerfTelemetry {
public:
    static constexpr size_t kRingCapacity = 600u;

    VjPerfTelemetry() = default;

    // Non-copyable due to atomic ring slots
    VjPerfTelemetry(const VjPerfTelemetry&) = delete;
    VjPerfTelemetry& operator=(const VjPerfTelemetry&) = delete;

    void reset() noexcept;

    // Lock-free single-producer frame recording (called once per emulated frame).
    void record_frame(const PerfFrameSample& sample) noexcept;

    uint64_t total_frames_recorded() const noexcept {
        return write_count_.load(std::memory_order_acquire);
    }

    // Lock-free consistent snapshot of up to kRingCapacity most recent frames.
    std::vector<PerfFrameSample> snapshot_window() const;

    // Computes P50/P95/P99 frame time, MIPS, GX, DVD, and AX aggregates over the ring window.
    PerfTelemetrySummary summarize() const;

    // Deterministic nearest-rank / interpolated percentile over a pre-sorted non-empty vector.
    static double compute_percentile_sorted(const std::vector<double>& sorted_values, double percentile_0_to_100) noexcept;

    // Crisp JSON summary serializer for --mcp-stdio telemetry queries.
    static std::string format_summary_json(const PerfTelemetrySummary& summary);

private:
    struct RingSlot {
        std::atomic<uint64_t> seq{0ull}; // even = stable, odd = write in progress
        PerfFrameSample       sample{};
    };

    static bool read_slot_consistent(const RingSlot& slot, PerfFrameSample& out_sample) noexcept;

    std::array<RingSlot, kRingCapacity> ring_{};
    std::atomic<uint64_t>               write_count_{0ull};
    std::atomic<uint64_t>               cumulative_dvd_reads_{0ull};
    std::atomic<uint64_t>               cumulative_dvd_bytes_{0ull};
};

} // namespace vj::runtime
