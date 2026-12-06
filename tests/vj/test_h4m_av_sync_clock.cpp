#include "vj_h4m_av_sync_clock.hpp"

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

void test_av_drift_correction_hold_and_skip() {
    vj::runtime::VjH4mAvSyncClock clk;

    // Invalid config rejected
    vj::runtime::H4mSyncStreamConfig bad{};
    bad.audio_sample_rate = 0u;
    VJ_EXPECT(!clk.begin_movie(bad));

    // 30 fps exact, 32 kHz audio, 100 total frames, +/- 20ms drift tolerance
    vj::runtime::H4mSyncStreamConfig cfg{};
    cfg.video_fps_num      = 30u;
    cfg.video_fps_den      = 1u;
    cfg.audio_sample_rate  = 32000u;
    cfg.gop_size           = 15u;
    cfg.total_video_frames = 100ull;
    cfg.drift_tolerance_ms = 20.0;
    VJ_EXPECT(clk.begin_movie(cfg));
    VJ_EXPECT(clk.is_fmv_43_locked());
    VJ_EXPECT(std::fabs(clk.frame_duration_ms() - (1000.0 / 30.0)) < 1e-4);

    // GOP frame classification
    VJ_EXPECT(clk.gop_frame_kind(0ull) == vj::runtime::H4mSyncGopFrameKind::IFrame);
    VJ_EXPECT(clk.gop_frame_kind(1ull) == vj::runtime::H4mSyncGopFrameKind::BFrame);
    VJ_EXPECT(clk.gop_frame_kind(3ull) == vj::runtime::H4mSyncGopFrameKind::PFrame);
    VJ_EXPECT(clk.gop_frame_kind(15ull) == vj::runtime::H4mSyncGopFrameKind::IFrame);

    // Frame 0 at audio PTS 0ms -> Present
    auto d = clk.evaluate_video_step();
    VJ_EXPECT(d.action == vj::runtime::H4mSyncFrameAction::Present);
    VJ_EXPECT(d.presented_frame == 0ull);
    VJ_EXPECT(d.fmv_43_lock_active);

    // Without advancing audio, frame 1 is at 33.33ms vs audio 0ms (> +20ms) -> Hold
    d = clk.evaluate_video_step();
    VJ_EXPECT(d.action == vj::runtime::H4mSyncFrameAction::Hold);
    VJ_EXPECT(d.presented_frame == 1ull);

    // Advance audio by 100ms (3200 samples): target frame = 3, current = 1 -> Skip 2 frames
    clk.consume_audio_samples(3200ull);
    VJ_EXPECT(std::fabs(clk.audio_master_pts_ms() - 100.0) < 1e-4);
    d = clk.evaluate_video_step();
    VJ_EXPECT(d.action == vj::runtime::H4mSyncFrameAction::Skip);
    VJ_EXPECT(d.frames_to_skip == 2u);
    VJ_EXPECT(d.presented_frame == 3ull);
    VJ_EXPECT(clk.stats().frames_skipped == 2ull);
}

void test_pause_resume_seek_and_43_viewport_lock() {
    vj::runtime::VjH4mAvSyncClock clk;
    vj::runtime::H4mSyncStreamConfig cfg{};
    cfg.video_fps_num      = 30u;
    cfg.video_fps_den      = 1u;
    cfg.audio_sample_rate  = 32000u;
    cfg.total_video_frames = 60ull;
    VJ_EXPECT(clk.begin_movie(cfg));

    // Advance 500ms (16000 samples)
    clk.consume_audio_samples(16000ull);
    const double pts_before_pause = clk.audio_master_pts_ms();
    VJ_EXPECT(std::fabs(pts_before_pause - 500.0) < 1e-4);

    // Pause freezes audio PTS and forces Hold
    clk.pause();
    clk.consume_audio_samples(3200ull);
    VJ_EXPECT(std::fabs(clk.audio_master_pts_ms() - pts_before_pause) < 1e-6);
    VJ_EXPECT(clk.evaluate_video_step().action == vj::runtime::H4mSyncFrameAction::Hold);

    // Resume preserves PTS and allows audio clock to advance again
    clk.resume();
    clk.consume_audio_samples(3200ull);
    VJ_EXPECT(std::fabs(clk.audio_master_pts_ms() - 600.0) < 1e-4);

    // Seek to frame 30 (1000ms -> 32000 samples)
    VJ_EXPECT(clk.seek_to_frame(30ull));
    VJ_EXPECT(std::fabs(clk.audio_master_pts_ms() - 1000.0) < 1e-3);
    VJ_EXPECT(!clk.seek_to_frame(60ull)); // out of range rejected

    // 4:3 FMV viewport lock on 1920x1080 (16:9) -> 1440x1080 centered at x=240 with pillarbox
    const auto vp169 = clk.compute_43_viewport(1920u, 1080u);
    VJ_EXPECT(vp169.fmv_43_locked);
    VJ_EXPECT(vp169.pillarbox_active);
    VJ_EXPECT(vp169.width == 1440u && vp169.height == 1080u);
    VJ_EXPECT(vp169.x == 240u && vp169.y == 0u);

    // 4:3 FMV viewport lock on 2560x1080 (21:9) -> 1440x1080 centered at x=560 with pillarbox
    const auto vp219 = clk.compute_43_viewport(2560u, 1080u);
    VJ_EXPECT(vp219.pillarbox_active);
    VJ_EXPECT(vp219.width == 1440u && vp219.x == 560u);

    // End movie releases 4:3 FMV lock
    clk.end_movie();
    VJ_EXPECT(!clk.is_fmv_43_locked());
    VJ_EXPECT(!clk.compute_43_viewport(1920u, 1080u).fmv_43_locked);
    VJ_EXPECT(clk.evaluate_video_step().action == vj::runtime::H4mSyncFrameAction::Completed);
}

} // namespace

int main() {
    test_av_drift_correction_hold_and_skip();
    test_pause_resume_seek_and_43_viewport_lock();

    std::cout << "test_h4m_av_sync_clock: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
