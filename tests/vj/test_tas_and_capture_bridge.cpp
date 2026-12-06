// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for VjTasAndCaptureBridge
// ============================================================================

#include "runtime/vj_tas_and_capture_bridge.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::runtime::KeyboardSample;
using vj::runtime::TasMovie;
using vj::runtime::TasMovieMetadata;
using vj::runtime::TasMuxMode;
using vj::runtime::TasStepOutput;
using vj::runtime::TelemetryLapMarker;
using vj::runtime::VjTasAndCaptureBridge;
using vj::runtime::XInputSample;
using vj::runtime::gc_button::kA;
using vj::runtime::gc_button::kL;
using vj::runtime::gc_button::kR;
using vj::runtime::xinput_button::kB;

void test_record_and_frame_exact_replay_override_priority() {
    VjTasAndCaptureBridge bridge{};

    TasMovieMetadata meta{};
    meta.game_id = "GVFJ08";
    meta.description = "Slow+Jump Combo";
    bridge.begin_recording(meta);
    VJ_CHECK(bridge.mode() == TasMuxMode::RecordLive);

    XInputSample live_rec{};
    live_rec.connected = true;
    live_rec.buttons = vj::runtime::xinput_button::kA;
    live_rec.left_trigger = 240u; // Slow (L)
    KeyboardSample kb{};

    // Record 3 frames of Slow + Jump
    for (int i = 0; i < 3; ++i) {
        const TasStepOutput s = bridge.step_frame(live_rec, kb, 16.6, 4000000ull);
        VJ_CHECK(s.recorded_frame);
        VJ_CHECK(!s.from_tas_replay);
        VJ_CHECK((s.resolved_pad.button & kA) != 0u);
        VJ_CHECK((s.resolved_pad.button & kL) != 0u);
        VJ_CHECK(s.vfx_combo_active);
    }
    const TasMovie recorded = bridge.stop_recording();
    VJ_CHECK(recorded.total_frames == 3u);
    VJ_CHECK(bridge.mode() == TasMuxMode::LivePassthrough);

    // Now replay while live controller presses a DIFFERENT button (B only, no VFX)
    XInputSample live_conflict{};
    live_conflict.connected = true;
    live_conflict.buttons = kB;

    VJ_CHECK(bridge.start_replay(recorded, true));
    VJ_CHECK(bridge.mode() == TasMuxMode::ReplayOverride);

    // Frames 0..2: TAS replay MUST override live input frame-exact
    for (int i = 0; i < 3; ++i) {
        const TasStepOutput r = bridge.step_frame(live_conflict, kb, 16.6, 4000000ull);
        VJ_CHECK(r.from_tas_replay);
        VJ_CHECK((r.resolved_pad.button & kA) != 0u);
        VJ_CHECK((r.resolved_pad.button & kL) != 0u);
        VJ_CHECK((r.resolved_pad.button & vj::runtime::gc_button::kB) == 0u);
        VJ_CHECK(r.vfx_combo_active);
    }

    // Frame 3 (EOF): falls back cleanly to live input (B pressed)
    const TasStepOutput post = bridge.step_frame(live_conflict, kb, 16.6, 4000000ull);
    VJ_CHECK(!post.from_tas_replay);
    VJ_CHECK(bridge.mode() == TasMuxMode::LivePassthrough);
    VJ_CHECK((post.resolved_pad.button & vj::runtime::gc_button::kB) != 0u);
    VJ_CHECK(!post.vfx_combo_active);
}

void test_periodic_and_manual_telemetry_lap_markers() {
    VjTasAndCaptureBridge bridge(5u); // Auto-lap every 5 frames

    XInputSample pad{};
    pad.connected = true;
    pad.right_trigger = 250u; // Mach Speed (R)
    KeyboardSample kb{};

    for (int i = 0; i < 10; ++i) {
        const TasStepOutput s = bridge.step_frame(pad, kb, 16.666, 5000000ull);
        VJ_CHECK((s.resolved_pad.button & kR) != 0u);
        VJ_CHECK(s.vfx_combo_active);
    }

    VJ_CHECK(bridge.laps().size() == 2u);
    VJ_CHECK(bridge.laps()[0].frame == 5ull);
    VJ_CHECK(bridge.laps()[1].frame == 10ull);
    VJ_CHECK(bridge.laps()[1].vfx_combo_active);
    VJ_CHECK(bridge.laps()[1].fps_avg > 55.0 && bridge.laps()[1].fps_avg < 65.0);

    const TelemetryLapMarker boss_lap = bridge.emit_lap_marker("ep1_boss_clear");
    VJ_CHECK(boss_lap.tag == "ep1_boss_clear");
    VJ_CHECK(bridge.laps().size() == 3u);

    const std::string json = bridge.format_laps_json();
    VJ_CHECK(json.find("\"ep1_boss_clear\"") != std::string::npos);
    VJ_CHECK(json.find("\"vfx_combo_active\":true") != std::string::npos);
    VJ_CHECK(json.find("\"fps_avg\":") != std::string::npos);

    bridge.reset();
    VJ_CHECK(bridge.laps().empty());
    VJ_CHECK(bridge.current_frame_index() == 0ull);
}

} // namespace

int main() {
    test_record_and_frame_exact_replay_override_priority();
    test_periodic_and_manual_telemetry_lap_markers();

    if (g_failures != 0) {
        std::cerr << "test_tas_and_capture_bridge FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_tas_and_capture_bridge PASSED (all 2 test suites).\n";
    return EXIT_SUCCESS;
}
