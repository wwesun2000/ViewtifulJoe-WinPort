#include "vj_bkr_sbb_stream_sequencer.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_default_stage_banks_and_loop_wrap() {
    vj::runtime::VjBkrSbbStreamSequencer seq;
    seq.register_default_stage_tracks();

    VJ_EXPECT(seq.registered_track_count() == 9u);
    VJ_EXPECT(seq.registered_bank_count() == 9u);
    VJ_EXPECT(seq.find_track("stage00") != nullptr);
    VJ_EXPECT(seq.find_track("stage08") != nullptr);
    VJ_EXPECT(seq.find_bank(0u) != nullptr);
    VJ_EXPECT(seq.find_bank(8u) != nullptr);

    // Register a short looping track to test exact loop wrap-around count
    vj::runtime::BkrSeqTrackDescriptor short_loop{};
    short_loop.track_id         = "boss_loop";
    short_loop.bank_index       = 20u;
    short_loop.sample_rate_hz   = 1000u;
    short_loop.total_frames     = 2000ull;
    short_loop.loop_start_frame = 500ull;
    short_loop.loop_end_frame   = 1500ull; // loop span = 1000 frames (1.0s)
    short_loop.loop_enabled     = true;
    VJ_EXPECT(seq.register_track(short_loop));

    // Invalid loop bounds rejected
    vj::runtime::BkrSeqTrackDescriptor bad_loop = short_loop;
    bad_loop.track_id       = "bad_loop";
    bad_loop.loop_end_frame = 400ull; // <= loop_start_frame
    VJ_EXPECT(!seq.register_track(bad_loop));

    VJ_EXPECT(seq.play_track("boss_loop", 0.0f));
    // Step 2.6 seconds at 1.0x pitch: 2600 frames -> wraps at 1500 (->500), again at 1500 (->500), lands at 600
    const auto s1 = seq.step(2.6f);
    VJ_EXPECT(s1.primary.active);
    VJ_EXPECT(s1.primary.loop_wrap_count == 2ull);
    VJ_EXPECT(std::fabs(s1.primary.playhead_frame - 600.0) < 1e-3);
}

void test_crossfade_and_vfx_pitch_transitions() {
    vj::runtime::VjBkrSbbStreamSequencer seq;
    seq.register_default_stage_tracks();
    seq.set_pitch_slew_rate(2.0f); // 2.0 pitch units per second

    VJ_EXPECT(seq.play_track("stage01", 0.0f));
    VJ_EXPECT(seq.play_track("stage02", 0.5f)); // 0.5s crossfade

    // Mid-crossfade at 0.25s: primary volume 0.5, secondary volume 0.5
    auto snap = seq.step(0.25f);
    VJ_EXPECT(snap.crossfade_active);
    VJ_EXPECT(std::fabs(snap.crossfade_progress - 0.5f) < 1e-4f);
    VJ_EXPECT(std::fabs(snap.primary.volume - 0.5f) < 1e-4f);
    VJ_EXPECT(std::fabs(snap.secondary.volume - 0.5f) < 1e-4f);
    VJ_EXPECT(snap.secondary.active);

    // Complete crossfade after another 0.25s
    snap = seq.step(0.25f);
    VJ_EXPECT(!snap.crossfade_active);
    VJ_EXPECT(std::fabs(snap.primary.volume - 1.0f) < 1e-4f);
    VJ_EXPECT(!snap.secondary.active);

    // Engage Slow VFX (target 0.55x): after 0.1s at 2.0/s slew -> 1.0 - 0.2 = 0.80x
    seq.set_vfx_mode(vj::runtime::BkrSeqVfxMode::Slow);
    snap = seq.step(0.1f);
    VJ_EXPECT(std::fabs(snap.target_pitch - 0.55f) < 1e-5f);
    VJ_EXPECT(std::fabs(snap.current_pitch - 0.80f) < 1e-4f);

    // Step another 0.2s -> settles at 0.55x
    snap = seq.step(0.2f);
    VJ_EXPECT(std::fabs(snap.current_pitch - 0.55f) < 1e-4f);

    // Engage Mach Speed VFX (target 1.45x): after 0.5s -> settles at 1.45x
    seq.set_vfx_mode(vj::runtime::BkrSeqVfxMode::MachSpeed);
    snap = seq.step(0.5f);
    VJ_EXPECT(std::fabs(snap.target_pitch - 1.45f) < 1e-5f);
    VJ_EXPECT(std::fabs(snap.current_pitch - 1.45f) < 1e-4f);

    // Engage Zoom VFX (target 0.92x)
    seq.set_vfx_mode(vj::runtime::BkrSeqVfxMode::Zoom);
    snap = seq.step(0.5f);
    VJ_EXPECT(std::fabs(snap.current_pitch - 0.92f) < 1e-4f);
}

void test_missing_track_safe_fallback_and_oneshot() {
    vj::runtime::VjBkrSbbStreamSequencer seq;
    seq.register_default_stage_tracks();

    // Missing track returns false and engages safe silent fallback
    VJ_EXPECT(!seq.play_track("stage99_missing", 0.2f));
    const auto fb = seq.step(0.016f);
    VJ_EXPECT(fb.using_fallback);
    VJ_EXPECT(!fb.primary.active);
    VJ_EXPECT(!fb.crossfade_active);

    // Non-looping jingle stops cleanly at total_frames
    vj::runtime::BkrSeqTrackDescriptor jingle{};
    jingle.track_id       = "jingle_clear";
    jingle.sample_rate_hz = 1000u;
    jingle.total_frames   = 500ull;
    jingle.loop_enabled   = false;
    VJ_EXPECT(seq.register_track(jingle));
    VJ_EXPECT(seq.play_track("jingle_clear", 0.0f));
    const auto end_snap = seq.step(1.0f);
    VJ_EXPECT(!end_snap.using_fallback);
    VJ_EXPECT(end_snap.primary.reached_end);
    VJ_EXPECT(!end_snap.primary.active);
}

} // namespace

int main() {
    test_default_stage_banks_and_loop_wrap();
    test_crossfade_and_vfx_pitch_transitions();
    test_missing_track_safe_fallback_and_oneshot();

    std::cout << "test_bkr_sbb_stream_sequencer: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
