#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

// Zero-allocation ring-buffer Long-Play Soak Telemetry Recorder (VjV9).
// Strictly zero <windows.h> in header.

inline constexpr size_t kVjV9SoakRingCapacity = 4096u;

struct VjV9SoakFrameSample {
    uint64_t frame_index = 0ull;
    float frame_time_ms = 16.6667f;
    uint32_t audio_underruns = 0u;
    uint32_t gx_draw_batches = 0u;
    uint32_t vfx_bitmask = 0u;
    uint32_t pending_dvd_callbacks = 0u;
};

struct VjV9SoakSummary {
    uint64_t total_frames_recorded = 0ull;
    size_t window_samples = 0u;
    float avg_frame_time_ms = 0.0f;
    float p95_frame_time_ms = 0.0f;
    float p99_frame_time_ms = 0.0f;
    float max_frame_time_ms = 0.0f;
    uint64_t total_audio_underruns = 0ull;
    uint32_t max_gx_draw_batches = 0u;
    uint64_t vfx_bitmask_transitions = 0ull;
    uint32_t max_pending_dvd_callbacks = 0u;
};

class VjV9SoakTelemetryRecorder {
public:
    VjV9SoakTelemetryRecorder() noexcept = default;

    void reset() noexcept;

    // Hot-path frame recorder: strictly O(1), zero heap allocations.
    void record_frame(const VjV9SoakFrameSample& sample) noexcept;

    [[nodiscard]] VjV9SoakSummary compute_summary() const;
    [[nodiscard]] std::string export_summary_json() const;
    [[nodiscard]] std::string export_window_csv() const;

    [[nodiscard]] bool write_json_file(const std::string& path) const;
    [[nodiscard]] bool write_csv_file(const std::string& path) const;

private:
    std::array<VjV9SoakFrameSample, kVjV9SoakRingCapacity> ring_{};
    size_t write_pos_ = 0u;
    size_t count_ = 0u;
    uint64_t total_recorded_ = 0ull;
    uint64_t total_underruns_ = 0ull;
    uint64_t vfx_transitions_ = 0ull;
    uint32_t last_vfx_bitmask_ = 0u;
    bool has_last_vfx_ = false;
    uint32_t max_gx_batches_ = 0u;
    uint32_t max_dvd_pending_ = 0u;
    float max_frame_ms_ = 0.0f;
};

} // namespace vj
