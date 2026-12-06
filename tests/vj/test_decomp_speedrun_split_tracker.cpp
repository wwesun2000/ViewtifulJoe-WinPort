#include "decompiled/vj_decomp_speedrun_split_tracker.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompSpeedrunSplitTracker tracker{};
    tracker.start_run(CkptSaveHero::Joe, UnlockExtDifficulty::Adult, 1u);

    VJ_CHECK(tracker.active_hero() == CkptSaveHero::Joe);
    VJ_CHECK(tracker.active_difficulty() == UnlockExtDifficulty::Adult);
    VJ_CHECK(tracker.live_pace().episodes_completed == 0u);
    VJ_CHECK(tracker.live_pace().projected_campaign_rank == CkptSaveRank::None);

    // Reject out-of-range episode index & negative time
    VJ_CHECK(!tracker.record_scene_split(0u, 1u, "Invalid", 10.0f, 0u, 1000u));
    VJ_CHECK(!tracker.record_scene_split(8u, 1u, "Invalid", 10.0f, 0u, 1000u));
    VJ_CHECK(!tracker.record_scene_split(1u, 1u, "NegTime", -5.0f, 0u, 1000u));
    VJ_CHECK(!tracker.complete_episode(0u));
    VJ_CHECK(!tracker.complete_episode(8u));

    // Simulate full 7-episode Rainbow-V speedrun
    const char* ep_scenes[7] = {
        "Ep1_Theater_Boss_Charles",
        "Ep2_Downtown_Hulk",
        "Ep3_Submarine_GranBruce",
        "Ep4_Sewer_AnotherJoe",
        "Ep5_MidnightThunder_Alastor",
        "Ep6_MagnificentFive",
        "Ep7_SpaceStation_KingBlue"
    };
    const float ep_times[7] = { 280.5f, 340.0f, 410.0f, 460.0f, 515.25f, 470.0f, 640.0f };
    const uint32_t ep_vpts[7] = { 14000u, 16500u, 19200u, 22000u, 25000u, 27500u, 35000u };

    for (uint8_t ep = 1u; ep <= 7u; ++ep) {
        VJ_CHECK(tracker.record_scene_split(ep, 1u, ep_scenes[ep - 1u], ep_times[ep - 1u], 0u, ep_vpts[ep - 1u]));
        VJ_CHECK(tracker.complete_episode(ep));
        const auto& sum = tracker.episode_summary(ep);
        VJ_CHECK(sum.completed);
        VJ_CHECK(sum.episode_rank == CkptSaveRank::RainbowV);
    }

    const auto pace = tracker.live_pace();
    VJ_CHECK(pace.episodes_completed == 7u);
    VJ_CHECK(pace.on_rainbow_v_pace);
    VJ_CHECK(pace.par_time_delta_sec < 0.0f); // ahead of par
    VJ_CHECK(pace.cumulative_damage == 0u);
    VJ_CHECK(pace.cumulative_v_points == 159200u);
    VJ_CHECK(pace.projected_campaign_rank == CkptSaveRank::RainbowV);

    // Save slot projection & round-trip restore
    const CkptSaveSlotData slot = tracker.to_ckpt_save_slot(1700000000u);
    VJ_CHECK(slot.slot_index == 1u);
    VJ_CHECK(slot.hero == CkptSaveHero::Joe);
    VJ_CHECK(slot.cleared_episodes_mask == 0x7Fu);
    VJ_CHECK((slot.difficulty_flags & kCkptFlagVRatedUnlocked) != 0u);
    VJ_CHECK(slot.best_ranks[0] == CkptSaveRank::RainbowV);
    VJ_CHECK(slot.best_ranks[6] == CkptSaveRank::RainbowV);
    VJ_CHECK(slot.v_points == 159200u);

    VjDecompSpeedrunSplitTracker restored{};
    restored.load_from_ckpt_save_slot(slot, UnlockExtDifficulty::Adult);
    VJ_CHECK(restored.live_pace().episodes_completed == 7u);
    VJ_CHECK(restored.live_pace().projected_campaign_rank == CkptSaveRank::RainbowV);

    // JSON & CSV export verification
    const std::string json = tracker.export_json();
    const std::string csv  = tracker.export_csv();
    VJ_CHECK(json.find("\"hero\": \"Joe\"") != std::string::npos);
    VJ_CHECK(json.find("\"projected_rank\": \"Rainbow-V\"") != std::string::npos);
    VJ_CHECK(json.find("\"on_rainbow_v_pace\": true") != std::string::npos);
    VJ_CHECK(json.find("Ep7_SpaceStation_KingBlue") != std::string::npos);
    VJ_CHECK(csv.find("episode,scene,label,time_sec,damage,v_points,rank") == 0u);
    VJ_CHECK(csv.find("7,1,Ep7_SpaceStation_KingBlue") != std::string::npos);

    // Non-Rainbow-V run check (damage taken breaks Rainbow-V pace)
    tracker.start_run(CkptSaveHero::Alastor, UnlockExtDifficulty::UltraVRated, 2u);
    VJ_CHECK(tracker.record_scene_split(1u, 1u, "Ep1_Hit", 300.0f, 3u, 13000u));
    VJ_CHECK(tracker.complete_episode(1u));
    VJ_CHECK(!tracker.live_pace().on_rainbow_v_pace);
    VJ_CHECK(tracker.episode_summary(1u).episode_rank != CkptSaveRank::RainbowV);

    std::printf("test_decomp_speedrun_split_tracker: %d assertions, %d failures\n", g_assertions, g_failures);
    return (g_failures == 0 && g_assertions >= 30) ? EXIT_SUCCESS : EXIT_FAILURE;
}
