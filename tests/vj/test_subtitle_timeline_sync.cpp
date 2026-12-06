#include "vj_subtitle_timeline_sync.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
    }
}

#define CHECK(x) check((x), #x, __LINE__)

bool approx_eq(float a, float b, float eps = 0.05f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::l10n;
    VjSubtitleTimelineSync sync;

    // 1. 4:3 FMV pillarbox bounds inside 16:9 (1920x1080) and 21:9 (2560x1080)
    const auto vp169 = VjSubtitleTimelineSync::compute_viewport_rect(1920u, 1080u, true);
    CHECK(vp169.pillarbox_active);
    CHECK(approx_eq(vp169.width, 1440.0f));
    CHECK(approx_eq(vp169.height, 1080.0f));
    CHECK(approx_eq(vp169.x, 240.0f));

    const auto vp219 = VjSubtitleTimelineSync::compute_viewport_rect(2560u, 1080u, true);
    CHECK(vp219.pillarbox_active);
    CHECK(approx_eq(vp219.width, 1440.0f));
    CHECK(approx_eq(vp219.x, 560.0f));

    const auto vp_unlock = VjSubtitleTimelineSync::compute_viewport_rect(1920u, 1080u, false);
    CHECK(!vp_unlock.pillarbox_active);
    CHECK(approx_eq(vp_unlock.width, 1920.0f));

    // 2. Begin FMV sequence & validate cue insertion
    sync.begin_sequence(SubTimelineTrackKind::FmvH4m, 1920u, 1080u);
    sync.set_locale(SubTimelineLocale::ZhCn);

    // Invalid cues rejected
    CHECK(!sync.add_cue(SubTimelineCue{1u, 100ull, 100ull, 1u, "Joe", "无效", "Invalid", "無効", true}));
    CHECK(!sync.add_cue(SubTimelineCue{2u, 200ull, 100ull, 1u, "Joe", "倒置", "Inverted", "逆", true}));
    CHECK(!sync.add_cue(SubTimelineCue{3u, 10ull, 50ull, 1u, "Joe", "", "", "", true}));

    // Add overlapping cues out of order
    CHECK(sync.add_cue(SubTimelineCue{10u, 30ull, 120ull, 1u, "Joe",
                                      "好戏开场了！", "Showtime!", "ショータイムだ！", true}));
    CHECK(sync.add_cue(SubTimelineCue{20u, 60ull, 150ull, 3u, "Captain Blue",
                                      "变身吧，乔！", "Henshin a Go-Go, baby!", "変身だ、ジョー！", true}));
    CHECK(sync.add_cue(SubTimelineCue{15u, 60ull, 100ull, 3u, "Silvia",
                                      "小心背后！", "Watch out behind you!", "後ろに気をつけて！", true}));
    CHECK(sync.cue_count() == 3u);

    // 3. Half-open interval [start_frame, end_frame) boundary checks
    CHECK(sync.query_at_frame(29ull).active_cues.empty());
    const auto s30 = sync.query_at_frame(30ull);
    CHECK(s30.active_cues.size() == 1u);
    CHECK(s30.active_cues[0u].cue_id == 10u);
    CHECK(s30.active_cues[0u].resolved_text == "好戏开场了！");
    CHECK(approx_eq(s30.active_cues[0u].progress_01, 0.0f));

    // 4. Overlapping cue deterministic sorting at frame 75:
    // priority 3 cues first (cue_id 15 before 20), then priority 1 (cue_id 10)
    const auto s75 = sync.query_at_frame(75ull);
    CHECK(s75.active_cues.size() == 3u);
    CHECK(s75.active_cues[0u].cue_id == 15u);
    CHECK(s75.active_cues[1u].cue_id == 20u);
    CHECK(s75.active_cues[2u].cue_id == 10u);

    // All subtitle rects strictly inside the 4:3 FMV pillarbox bounds
    for (const auto& ac : s75.active_cues) {
        CHECK(ac.subtitle_rect.pillarbox_active);
        CHECK(ac.subtitle_rect.x >= vp169.x);
        CHECK(ac.subtitle_rect.right() <= vp169.right());
        CHECK(ac.subtitle_rect.y >= vp169.y);
        CHECK(ac.subtitle_rect.bottom() <= vp169.bottom());
    }
    // Stacked vertically without overlap
    CHECK(s75.active_cues[1u].subtitle_rect.bottom() < s75.active_cues[0u].subtitle_rect.y);

    // 5. Trilingual locale switching (en_US and ja_JP)
    sync.set_locale(SubTimelineLocale::EnUs);
    CHECK(sync.query_at_frame(75ull).active_cues[1u].resolved_text == "Henshin a Go-Go, baby!");
    sync.set_locale(SubTimelineLocale::JaJp);
    CHECK(sync.query_at_frame(75ull).active_cues[0u].resolved_text == "後ろに気をつけて！");
    sync.set_locale(SubTimelineLocale::ZhCn);

    // 6. Pause and Seek deterministic lookup
    sync.advance_to_frame(75ull);
    CHECK(sync.current_frame() == 75ull);
    sync.pause();
    CHECK(sync.is_paused());
    sync.advance_to_frame(110ull); // Must be ignored while paused
    CHECK(sync.current_frame() == 75ull);
    CHECK(sync.current_snapshot().active_cues.size() == 3u);

    sync.seek_frame(120ull); // cue 10 ended at 120, cue 15 ended at 100 -> only cue 20 remains
    CHECK(sync.current_frame() == 120ull);
    const auto s120 = sync.current_snapshot();
    CHECK(s120.active_cues.size() == 1u);
    CHECK(s120.active_cues[0u].cue_id == 20u);

    sync.resume();
    sync.advance_to_frame(150ull); // Half-open end of cue 20 -> empty
    CHECK(sync.current_snapshot().active_cues.empty());

    // 7. START-button cutscene skip immediately clears all active subtitles
    sync.seek_frame(75ull);
    CHECK(sync.current_snapshot().active_cues.size() == 3u);
    sync.trigger_start_skip();
    CHECK(sync.is_skipped());
    const auto s_skip = sync.current_snapshot();
    CHECK(s_skip.skipped);
    CHECK(s_skip.active_cues.empty());
    sync.advance_to_frame(80ull); // Ignored after skip
    CHECK(sync.current_snapshot().active_cues.empty());

    std::cout << "VjSubtitleTimelineSync tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 24) ? 0 : 1;
}
