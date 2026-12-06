#include "runtime/vj_prod_h4m_cutscene_theater.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::runtime;
    using namespace vj::decompiled;
    using namespace vj::l10n;

    VjProdH4mCutsceneTheater theater;

    // 1. Pre-rendered HVQM4 FMV session: 4:3 pillarbox @ 16:9 & 21:9, audio-master clock, trilingual subtitles
    {
        ProdTheaterFmvConfig fmv{};
        fmv.total_video_frames = 120u;
        fmv.fps                = 30.0; // 33.333 ms/frame
        fmv.audio_rate_hz      = 32000u;
        fmv.output_width       = 1920u;
        fmv.output_height      = 1080u;
        fmv.enforce_43_mask    = true;
        fmv.skip_hold_frames   = 2u;
        fmv.subtitle_locale    = SubTimelineLocale::ZhCn;

        VJ_CHECK(theater.begin_fmv(fmv));
        VJ_CHECK(theater.mode() == ProdTheaterMode::PreRenderedH4mFmv);
        VJ_CHECK(theater.is_active());

        SubTimelineCue cue{};
        cue.cue_id       = 101u;
        cue.start_frame  = 1ull;
        cue.end_frame    = 10ull;
        cue.priority     = 1u;
        cue.speaker_utf8 = "Joe";
        cue.text_zh_cn   = "变身！红侠乔伊！";
        cue.text_en_us   = "Henshin a-go-go, baby!";
        cue.text_ja_jp   = "変身 ア・ゴーゴー・ベイビー！";
        VJ_CHECK(theater.add_subtitle_cue(cue));
        VJ_CHECK(theater.subtitle_cue_count() == 1u);

        // Advance audio-master clock by 1067 samples (~33.34 ms @ 32 kHz -> 1 frame)
        theater.advance_audio_master_samples(1067u, 32000u);
        auto r1 = theater.step_fmv_frame(false);
        VJ_CHECK(r1.current_frame == 1ull);
        VJ_CHECK(r1.sync_action == ProdTheaterSyncAction::Present);
        VJ_CHECK(r1.mask_rect.pillarbox_active);
        VJ_CHECK(r1.mask_rect.content_w == 1440u);
        VJ_CHECK(r1.mask_rect.left_bar_w == 240u);
        VJ_CHECK(r1.mask_rect.right_bar_w == 240u);
        VJ_CHECK(r1.subtitles.active_cues.size() == 1u);
        VJ_CHECK(r1.subtitles.active_cues[0].resolved_text == "变身！红侠乔伊！");

        // Pause freezes audio-master clock and frame index
        theater.pause();
        VJ_CHECK(theater.is_paused());
        theater.advance_audio_master_samples(2000u, 32000u);
        auto rp = theater.step_fmv_frame(false);
        VJ_CHECK(rp.current_frame == 1ull);
        theater.resume();
        VJ_CHECK(!theater.is_paused());

        // Seek to frame 5 + switch subtitle locale to en_US and ja_JP
        VJ_CHECK(theater.seek_to_frame(5ull));
        VJ_CHECK(theater.current_frame() == 5ull);
        theater.set_subtitle_locale(SubTimelineLocale::EnUs);
        auto r_en = theater.step_fmv_frame(false);
        VJ_CHECK(r_en.subtitles.active_cues.size() == 1u);
        VJ_CHECK(r_en.subtitles.active_cues[0].resolved_text == "Henshin a-go-go, baby!");

        theater.set_subtitle_locale(SubTimelineLocale::JaJp);
        auto r_ja = theater.step_fmv_frame(false);
        VJ_CHECK(r_ja.subtitles.active_cues.size() == 1u);
        VJ_CHECK(r_ja.subtitles.active_cues[0].resolved_text == "変身 ア・ゴーゴー・ベイビー！");

        // Resize to 21:9 ultrawide (2560x1080) -> strict 4:3 centered 1440x1080 with 560px bars!
        theater.set_output_dimensions(2560u, 1080u);
        auto r_uw = theater.step_fmv_frame(false);
        VJ_CHECK(r_uw.mask_rect.pillarbox_active);
        VJ_CHECK(r_uw.mask_rect.content_w == 1440u);
        VJ_CHECK(r_uw.mask_rect.content_x == 560u);
        VJ_CHECK(r_uw.mask_rect.left_bar_w == 560u);
        VJ_CHECK(r_uw.mask_rect.right_bar_w == 560u);
        VJ_CHECK(r_uw.subtitles.active_cues[0].subtitle_rect.x >= 560.0f);
        VJ_CHECK(r_uw.subtitles.active_cues[0].subtitle_rect.right() <= 2000.0f);

        // Composite RGBA8 4:3 masked frame @ 21:9 (small 320x120 ultrawide canvas for fast pixel audit)
        theater.set_output_dimensions(320u, 120u);
        std::vector<uint8_t> src_frame(64u * 48u * 4u, 200u);
        std::vector<uint8_t> out_rgba;
        const auto crect = theater.composite_43_masked_rgba8(src_frame, 64u, 48u, out_rgba);
        VJ_CHECK(crect.content_w == 160u); // 120 * 4/3 = 160
        VJ_CHECK(crect.left_bar_w == 80u);
        VJ_CHECK(out_rgba.size() == 320u * 120u * 4u);
        // Verify pixel inside content is lit (200) and pixel in left bar is black/film-strip (< 40)
        const size_t center_px = (60u * 320u + 160u) * 4u;
        const size_t bar_px    = (60u * 320u + 2u) * 4u;
        VJ_CHECK(out_rgba[center_px] == 200u);
        VJ_CHECK(out_rgba[bar_px] == 0u);

        // Large audio drift (> 80 ms) clamps and jumps to audio-master clock
        theater.advance_audio_master_samples(6400u, 32000u); // +200 ms
        auto r_clamp = theater.step_fmv_frame(false);
        VJ_CHECK(r_clamp.drift_clamped);
        VJ_CHECK(r_clamp.sync_action == ProdTheaterSyncAction::DropCatchup);
        VJ_CHECK(theater.drift_clamp_count() == 1ull);

        // START-button hold skip clears active subtitles immediately
        (void)theater.step_fmv_frame(true);
        auto r_skip = theater.step_fmv_frame(true);
        VJ_CHECK(r_skip.skipped);
        VJ_CHECK(r_skip.finished);
        VJ_CHECK(!r_skip.active);
        VJ_CHECK(r_skip.subtitles.active_cues.empty());
    }

    // 2. In-Engine Cutscene Director keyframes, seek, 21:9 letterbox & START skip
    {
        theater.reset();
        CutDirScript script{};
        script.cutscene_id      = 7u;
        script.duration_frames  = 40u;
        script.skippable        = true;
        script.skip_hold_frames = 3u;
        script.initial_mask     = CutDirLetterboxMode::Letterbox4x3;
        script.keyframes        = {
            { 0u,  CutDirCueKind::CameraShot,      11u, 0u, CutDirLetterboxMode::Letterbox4x3, "intro_cam" },
            { 2u,  CutDirCueKind::SubtitleCtrl04,  22u, 1u, CutDirLetterboxMode::Letterbox4x3, "page_1" },
            { 5u,  CutDirCueKind::LetterboxChange, 33u, 0u, CutDirLetterboxMode::Widescreen16x9, "wide_open" }
        };

        VJ_CHECK(theater.begin_in_engine_cutscene(script, 2560u, 1080u, SubTimelineLocale::ZhCn));
        VJ_CHECK(theater.mode() == ProdTheaterMode::InEngineCutscene);

        CutDirInput inp{};
        auto c0 = theater.step_cutscene_frame(inp);
        VJ_CHECK(c0.active_camera_cue == 11u);
        VJ_CHECK(c0.active_letterbox == CutDirLetterboxMode::Letterbox4x3);
        VJ_CHECK(c0.mask_rect.pillarbox_active);

        (void)theater.step_cutscene_frame(inp);
        auto c2 = theater.step_cutscene_frame(inp);
        VJ_CHECK(c2.active_subtitle_cue == 22u);
        VJ_CHECK(c2.active_subtitle_page == 1u);

        // Seek past frame 5 -> LetterboxChange to Widescreen16x9 applied
        VJ_CHECK(theater.seek_to_frame(6ull));
        auto c6 = theater.step_cutscene_frame(inp);
        VJ_CHECK(c6.active_letterbox == CutDirLetterboxMode::Widescreen16x9);
        VJ_CHECK(!c6.mask_rect.pillarbox_active);

        // Fast-skip via g_sys_flags bit + START press
        inp.start_pressed = true;
        inp.g_sys_flags   = kCutDirFastTitleSkipBit;
        auto c_skip = theater.step_cutscene_frame(inp);
        VJ_CHECK(c_skip.skipped);
        VJ_CHECK(c_skip.finished);
        VJ_CHECK(!c_skip.active);
    }

    std::cout << "test_prod_h4m_cutscene_theater: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
