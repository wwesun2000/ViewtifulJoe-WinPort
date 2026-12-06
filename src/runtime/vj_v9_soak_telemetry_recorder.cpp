#include "vj_v9_soak_telemetry_recorder.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

namespace vj {

void VjV9SoakTelemetryRecorder::reset() noexcept {
    write_pos_ = 0u;
    count_ = 0u;
    total_recorded_ = 0ull;
    total_underruns_ = 0ull;
    vfx_transitions_ = 0ull;
    last_vfx_bitmask_ = 0u;
    has_last_vfx_ = false;
    max_gx_batches_ = 0u;
    max_dvd_pending_ = 0u;
    max_frame_ms_ = 0.0f;
}

void VjV9SoakTelemetryRecorder::record_frame(const VjV9SoakFrameSample& sample) noexcept {
    ring_[write_pos_] = sample;
    write_pos_ = (write_pos_ + 1u) % kVjV9SoakRingCapacity;
    if (count_ < kVjV9SoakRingCapacity) {
        ++count_;
    }
    ++total_recorded_;
    total_underruns_ += static_cast<uint64_t>(sample.audio_underruns);
    if (has_last_vfx_ && sample.vfx_bitmask != last_vfx_bitmask_) {
        ++vfx_transitions_;
    }
    last_vfx_bitmask_ = sample.vfx_bitmask;
    has_last_vfx_ = true;
    max_gx_batches_ = std::max(max_gx_batches_, sample.gx_draw_batches);
    max_dvd_pending_ = std::max(max_dvd_pending_, sample.pending_dvd_callbacks);
    max_frame_ms_ = std::max(max_frame_ms_, sample.frame_time_ms);
}

VjV9SoakSummary VjV9SoakTelemetryRecorder::compute_summary() const {
    VjV9SoakSummary out{};
    out.total_frames_recorded = total_recorded_;
    out.window_samples = count_;
    out.total_audio_underruns = total_underruns_;
    out.max_gx_draw_batches = max_gx_batches_;
    out.vfx_bitmask_transitions = vfx_transitions_;
    out.max_pending_dvd_callbacks = max_dvd_pending_;
    out.max_frame_time_ms = max_frame_ms_;
    if (count_ == 0u) {
        return out;
    }

    std::vector<float> times;
    times.reserve(count_);
    double sum = 0.0;
    for (size_t i = 0u; i < count_; ++i) {
        const float t = ring_[i].frame_time_ms;
        times.push_back(t);
        sum += static_cast<double>(t);
    }
    std::sort(times.begin(), times.end());
    out.avg_frame_time_ms = static_cast<float>(sum / static_cast<double>(count_));
    const size_t idx95 = std::min(count_ - 1u, static_cast<size_t>(std::ceil(static_cast<double>(count_ - 1u) * 0.95)));
    const size_t idx99 = std::min(count_ - 1u, static_cast<size_t>(std::ceil(static_cast<double>(count_ - 1u) * 0.99)));
    out.p95_frame_time_ms = times[idx95];
    out.p99_frame_time_ms = times[idx99];
    return out;
}

std::string VjV9SoakTelemetryRecorder::export_summary_json() const {
    const auto s = compute_summary();
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4);
    oss << "{\n"
        << "  \"total_frames_recorded\": " << s.total_frames_recorded << ",\n"
        << "  \"window_samples\": " << s.window_samples << ",\n"
        << "  \"avg_frame_time_ms\": " << s.avg_frame_time_ms << ",\n"
        << "  \"p95_frame_time_ms\": " << s.p95_frame_time_ms << ",\n"
        << "  \"p99_frame_time_ms\": " << s.p99_frame_time_ms << ",\n"
        << "  \"max_frame_time_ms\": " << s.max_frame_time_ms << ",\n"
        << "  \"total_audio_underruns\": " << s.total_audio_underruns << ",\n"
        << "  \"max_gx_draw_batches\": " << s.max_gx_draw_batches << ",\n"
        << "  \"vfx_bitmask_transitions\": " << s.vfx_bitmask_transitions << ",\n"
        << "  \"max_pending_dvd_callbacks\": " << s.max_pending_dvd_callbacks << "\n"
        << "}\n";
    return oss.str();
}

std::string VjV9SoakTelemetryRecorder::export_window_csv() const {
    std::ostringstream oss;
    oss << "frame_index,frame_time_ms,audio_underruns,gx_draw_batches,vfx_bitmask,pending_dvd_callbacks\n";
    const size_t start = (count_ == kVjV9SoakRingCapacity) ? write_pos_ : 0u;
    oss << std::fixed << std::setprecision(4);
    for (size_t i = 0u; i < count_; ++i) {
        const auto& smp = ring_[(start + i) % kVjV9SoakRingCapacity];
        oss << smp.frame_index << ","
            << smp.frame_time_ms << ","
            << smp.audio_underruns << ","
            << smp.gx_draw_batches << ","
            << smp.vfx_bitmask << ","
            << smp.pending_dvd_callbacks << "\n";
    }
    return oss.str();
}

bool VjV9SoakTelemetryRecorder::write_json_file(const std::string& path) const {
    const std::string data = export_summary_json();
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
    return ofs.good();
}

bool VjV9SoakTelemetryRecorder::write_csv_file(const std::string& path) const {
    const std::string data = export_window_csv();
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
    return ofs.good();
}

} // namespace vj
