#include "../../src/decompiled/vj_decomp_cutscene_director.hpp"

#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompCutsceneDirector dir;

    // 1. Reject zero-duration script
    CutDirScript bad{};
    bad.duration_frames = 0u;
    VJ_CHECK(!dir.start_cutscene(bad));

    // 2. Unskippable cutscene with frame-accurate unsorted keyframes
    CutDirScript unskip{};
    unskip.cutscene_id      = 101u;
    unskip.duration_frames  = 5u;
    unskip.skippable        = false;
    unskip.initial_mask     = CutDirLetterboxMode::Letterbox4x3;
    unskip.keyframes = {
        {3u, CutDirCueKind::LetterboxChange, 0u, 0u, CutDirLetterboxMode::Widescreen16x9, "wide_reveal"},
        {0u, CutDirCueKind::CameraShot, 10u, 0u, CutDirLetterboxMode::Letterbox4x3, "cam_wide"},
        {2u, CutDirCueKind::SubtitleCtrl04, 500u, 1u, CutDirLetterboxMode::Letterbox4x3, "dlg_page1"}
    };

    VJ_CHECK(dir.start_cutscene(unskip));
    VJ_CHECK(dir.is_playing());
    VJ_CHECK(dir.active_letterbox() == CutDirLetterboxMode::Letterbox4x3);

    // Frame 0: fires CameraShot cue 10; START press rejected because unskippable
    CutDirInput in{};
    in.start_pressed = true;
    in.start_held    = true;
    auto f0 = dir.step_frame(in);
    VJ_CHECK(f0.fired_this_frame.size() == 1u);
    VJ_CHECK(f0.active_camera_cue == 10u);
    VJ_CHECK(!f0.skipped);
    VJ_CHECK(dir.skip_rejections() == 1u);

    in = {};
    auto f1 = dir.step_frame(in);
    VJ_CHECK(f1.fired_this_frame.empty());

    auto f2 = dir.step_frame(in);
    VJ_CHECK(f2.fired_this_frame.size() == 1u);
    VJ_CHECK(f2.active_subtitle_cue == 500u);
    VJ_CHECK(f2.active_subtitle_page == 1u);

    auto f3 = dir.step_frame(in);
    VJ_CHECK(f3.active_letterbox == CutDirLetterboxMode::Widescreen16x9);

    auto f4 = dir.step_frame(in);
    VJ_CHECK(f4.finished);
    VJ_CHECK(!f4.playing);
    VJ_CHECK(!f4.skipped);
    VJ_CHECK(f4.active_letterbox == CutDirLetterboxMode::None);
    VJ_CHECK(dir.total_cues_fired() == 3u);

    // 3. Skippable cutscene with START hold (3 frames)
    CutDirScript skip_hold = unskip;
    skip_hold.cutscene_id      = 102u;
    skip_hold.duration_frames  = 20u;
    skip_hold.skippable        = true;
    skip_hold.skip_hold_frames = 3u;
    VJ_CHECK(dir.start_cutscene(skip_hold));

    in = {};
    in.start_held = true;
    VJ_CHECK(!dir.step_frame(in).skipped);
    VJ_CHECK(!dir.step_frame(in).skipped);
    auto sk = dir.step_frame(in);
    VJ_CHECK(sk.skipped);
    VJ_CHECK(sk.finished);
    VJ_CHECK(!sk.playing);
    VJ_CHECK(sk.current_frame == 20u);
    VJ_CHECK(sk.active_letterbox == CutDirLetterboxMode::None);

    // 4. Instant START skip synced to kGSysFastTitleSkip
    VJ_CHECK(dir.start_cutscene(skip_hold));
    in = {};
    in.start_pressed = true;
    in.g_sys_flags   = kCutDirFastTitleSkipBit;
    auto fast_sk = dir.step_frame(in);
    VJ_CHECK(fast_sk.skipped);
    VJ_CHECK(fast_sk.finished);
    VJ_CHECK(fast_sk.current_frame == 20u);
    VJ_CHECK(VjDecompCutsceneDirector::letterbox_to_string(CutDirLetterboxMode::Letterbox4x3) == "Letterbox4x3");

    std::cout << "VjDecompCutsceneDirector tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
