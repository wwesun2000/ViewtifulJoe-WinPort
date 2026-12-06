#include "vj_tas_and_capture_bridge.hpp"

#include <cstdio>

namespace vj::runtime {

VjTasAndCaptureBridge::VjTasAndCaptureBridge(uint32_t auto_lap_interval_frames) noexcept
    : auto_lap_interval_(auto_lap_interval_frames) {}

void VjTasAndCaptureBridge::reset() {
    mode_ = TasMuxMode::LivePassthrough;
    fallback_to_live_on_eof_ = true;
    frame_index_ = 0ull;
    last_pad_ = GcPadStatus{};
    laps_.clear();
    tas_player_.reset();
    telemetry_.reset();
    input_mapper_.reset_rumble();
}

void VjTasAndCaptureBridge::begin_recording(const TasMovieMetadata& meta) {
    tas_recorder_.begin(meta);
    mode_ = TasMuxMode::RecordLive;
}

TasMovie VjTasAndCaptureBridge::stop_recording() {
    if (mode_ == TasMuxMode::RecordLive) {
        mode_ = TasMuxMode::LivePassthrough;
    }
    return tas_recorder_.movie();
}

bool VjTasAndCaptureBridge::start_replay(const TasMovie& movie, bool fallback_to_live_on_eof) {
    if (!tas_player_.load_movie(movie)) {
        return false;
    }
    fallback_to_live_on_eof_ = fallback_to_live_on_eof;
    mode_ = TasMuxMode::ReplayOverride;
    return true;
}

void VjTasAndCaptureBridge::stop_replay() noexcept {
    if (mode_ == TasMuxMode::ReplayOverride) {
        mode_ = TasMuxMode::LivePassthrough;
    }
    tas_player_.reset();
}

TasPadFrame VjTasAndCaptureBridge::pad_status_to_tas_frame(const GcPadStatus& pad) noexcept {
    TasPadFrame f{};
    f.buttons = pad.button;
    f.l_trigger = pad.trigger_left;
    f.r_trigger = pad.trigger_right;
    f.stick_x = pad.stick_x;
    f.stick_y = pad.stick_y;
    f.c_x = pad.substick_x;
    f.c_y = pad.substick_y;
    return f;
}

GcPadStatus VjTasAndCaptureBridge::tas_frame_to_pad_status(const TasPadFrame& frame) noexcept {
    GcPadStatus pad{};
    pad.button = frame.buttons;
    pad.stick_x = frame.stick_x;
    pad.stick_y = frame.stick_y;
    pad.substick_x = frame.c_x;
    pad.substick_y = frame.c_y;
    pad.trigger_left = frame.l_trigger;
    pad.trigger_right = frame.r_trigger;
    pad.err = 0;
    return pad;
}

bool VjTasAndCaptureBridge::is_vfx_combo_buttons(uint16_t gc_buttons) noexcept {
    constexpr uint16_t kVfxMask = gc_button::kL | gc_button::kR | gc_button::kZ;
    return (gc_buttons & kVfxMask) != 0u;
}

TasStepOutput VjTasAndCaptureBridge::step_frame(
    const XInputSample& xinput,
    const KeyboardSample& keyboard,
    double frame_duration_ms,
    uint64_t ppc_insns,
    const VirtualPadOverride* virtual_override
) {
    TasStepOutput out{};
    out.frame_index = frame_index_;

    const GcPadStatus live_pad = input_mapper_.map_frame(xinput, keyboard, virtual_override);
    GcPadStatus resolved = live_pad;

    if (mode_ == TasMuxMode::ReplayOverride) {
        TasPadFrame tas_frame{};
        uint32_t tas_frame_idx = 0u;
        if (tas_player_.next_frame(tas_frame, tas_frame_idx)) {
            resolved = tas_frame_to_pad_status(tas_frame);
            out.from_tas_replay = true;
        } else if (fallback_to_live_on_eof_) {
            mode_ = TasMuxMode::LivePassthrough;
            resolved = live_pad;
        } else {
            resolved = GcPadStatus{};
        }
    } else if (mode_ == TasMuxMode::RecordLive) {
        tas_recorder_.record_frame(pad_status_to_tas_frame(live_pad));
        out.recorded_frame = true;
    }

    last_pad_ = resolved;
    out.resolved_pad = resolved;
    out.vfx_combo_active = is_vfx_combo_buttons(resolved.button);

    PerfFrameSample perf{};
    perf.frame_index = frame_index_;
    perf.frame_duration_ms = frame_duration_ms;
    perf.ppc_insns = ppc_insns;
    telemetry_.record_frame(perf);

    ++frame_index_;

    if (auto_lap_interval_ > 0u && (frame_index_ % auto_lap_interval_) == 0u) {
        char tag_buf[48]{};
        std::snprintf(tag_buf, sizeof(tag_buf), "auto_lap_%llu", static_cast<unsigned long long>(frame_index_));
        (void)emit_lap_marker(tag_buf, false);
        out.emitted_lap = true;
    }

    return out;
}

TelemetryLapMarker VjTasAndCaptureBridge::emit_lap_marker(std::string_view tag, bool force_vfx_combo) {
    const PerfTelemetrySummary sum = telemetry_.summarize();
    TelemetryLapMarker m{};
    m.frame = frame_index_;
    m.tag = std::string(tag);
    m.vfx_combo_active = force_vfx_combo || is_vfx_combo_buttons(last_pad_.button);
    m.fps_avg = sum.avg_fps;
    m.p95_frame_ms = sum.p95_frame_ms;
    m.ppc_mips = sum.ppc_mips;
    m.pad_buttons = last_pad_.button;
    laps_.push_back(m);
    return m;
}

std::string VjTasAndCaptureBridge::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        switch (c) {
            case '\\': out.append("\\\\"); break;
            case '"':  out.append("\\\""); break;
            case '\n': out.append("\\n");  break;
            case '\r': out.append("\\r");  break;
            case '\t': out.append("\\t");  break;
            default:   out.push_back(c);   break;
        }
    }
    return out;
}

std::string VjTasAndCaptureBridge::format_laps_json() const {
    std::string out = "[";
    for (size_t i = 0u; i < laps_.size(); ++i) {
        if (i > 0u) {
            out.push_back(',');
        }
        const TelemetryLapMarker& m = laps_[i];
        char buf[192]{};
        std::snprintf(
            buf,
            sizeof(buf),
            "{\"frame\":%llu,\"tag\":\"%s\",\"vfx_combo_active\":%s,\"fps_avg\":%.3f,\"p95_frame_ms\":%.3f,\"ppc_mips\":%.3f}",
            static_cast<unsigned long long>(m.frame),
            json_escape(m.tag).c_str(),
            m.vfx_combo_active ? "true" : "false",
            m.fps_avg,
            m.p95_frame_ms,
            m.ppc_mips
        );
        out += buf;
    }
    out += "]";
    return out;
}

} // namespace vj::runtime
