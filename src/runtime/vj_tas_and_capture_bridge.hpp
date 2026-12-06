#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Deterministic TAS Replay, Live Input Multiplexer
// & Telemetry Lap-Marker Capture Bridge
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "vj_input_mapper.hpp"
#include "vj_perf_telemetry.hpp"
#include "vj_tas_replay.hpp"

namespace vj::runtime {

enum class TasMuxMode : uint8_t {
    LivePassthrough = 0u,
    RecordLive      = 1u,
    ReplayOverride  = 2u
};

struct TelemetryLapMarker {
    uint64_t    frame            = 0ull;
    std::string tag{};
    bool        vfx_combo_active = false;
    double      fps_avg          = 0.0;
    double      p95_frame_ms     = 0.0;
    double      ppc_mips         = 0.0;
    uint16_t    pad_buttons      = 0u;
};

struct TasStepOutput {
    uint64_t    frame_index      = 0ull;
    GcPadStatus resolved_pad{};
    bool        from_tas_replay  = false;
    bool        recorded_frame   = false;
    bool        vfx_combo_active = false;
    bool        emitted_lap      = false;
};

class VjTasAndCaptureBridge {
public:
    explicit VjTasAndCaptureBridge(uint32_t auto_lap_interval_frames = 0u) noexcept;
    ~VjTasAndCaptureBridge() = default;

    VjTasAndCaptureBridge(const VjTasAndCaptureBridge&) = delete;
    VjTasAndCaptureBridge& operator=(const VjTasAndCaptureBridge&) = delete;

    // Resets mode, frame counter, lap history, telemetry, and player/recorder state.
    void reset();

    // Recording & replay mode controls
    void begin_recording(const TasMovieMetadata& meta);
    [[nodiscard]] TasMovie stop_recording();

    bool start_replay(const TasMovie& movie, bool fallback_to_live_on_eof = true);
    void stop_replay() noexcept;

    void set_auto_lap_interval(uint32_t interval_frames) noexcept { auto_lap_interval_ = interval_frames; }
    [[nodiscard]] uint32_t auto_lap_interval() const noexcept { return auto_lap_interval_; }
    [[nodiscard]] TasMuxMode mode() const noexcept { return mode_; }
    [[nodiscard]] uint64_t current_frame_index() const noexcept { return frame_index_; }

    // Conversion helpers between GcPadStatus and TasPadFrame
    [[nodiscard]] static TasPadFrame pad_status_to_tas_frame(const GcPadStatus& pad) noexcept;
    [[nodiscard]] static GcPadStatus tas_frame_to_pad_status(const TasPadFrame& frame) noexcept;
    [[nodiscard]] static bool is_vfx_combo_buttons(uint16_t gc_buttons) noexcept;

    // Multiplexes live VjInputMapper vs active VjTasPlayer frame-exact override, pushes
    // VjPerfTelemetry sample, and optionally emits periodic telemetry lap markers.
    TasStepOutput step_frame(
        const XInputSample& xinput,
        const KeyboardSample& keyboard,
        double frame_duration_ms,
        uint64_t ppc_insns = 0ull,
        const VirtualPadOverride* virtual_override = nullptr
    );

    // Emits a named telemetry lap marker capturing frame, vfx_combo_active, and fps_avg.
    TelemetryLapMarker emit_lap_marker(std::string_view tag, bool force_vfx_combo = false);

    // Serializes all emitted lap markers into a crisp JSON array for benchmark tools.
    [[nodiscard]] std::string format_laps_json() const;

    [[nodiscard]] const std::vector<TelemetryLapMarker>& laps() const noexcept { return laps_; }

    [[nodiscard]] const VjInputMapper& input_mapper() const noexcept { return input_mapper_; }
    [[nodiscard]] VjInputMapper& input_mapper() noexcept { return input_mapper_; }

    [[nodiscard]] const VjTasRecorder& tas_recorder() const noexcept { return tas_recorder_; }
    [[nodiscard]] const VjTasPlayer& tas_player() const noexcept { return tas_player_; }

    [[nodiscard]] const VjPerfTelemetry& telemetry() const noexcept { return telemetry_; }
    [[nodiscard]] VjPerfTelemetry& telemetry() noexcept { return telemetry_; }

private:
    static std::string json_escape(std::string_view raw);

    VjInputMapper   input_mapper_{};
    VjTasRecorder   tas_recorder_{};
    VjTasPlayer     tas_player_{};
    VjPerfTelemetry telemetry_{};

    TasMuxMode                      mode_                    = TasMuxMode::LivePassthrough;
    bool                            fallback_to_live_on_eof_ = true;
    uint32_t                        auto_lap_interval_       = 0u;
    uint64_t                        frame_index_             = 0ull;
    GcPadStatus                     last_pad_{};
    std::vector<TelemetryLapMarker> laps_{};
};

} // namespace vj::runtime
