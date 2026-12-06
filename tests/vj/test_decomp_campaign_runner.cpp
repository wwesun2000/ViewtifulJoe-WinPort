#include "vj_decomp_campaign_runner.hpp"

#include <iostream>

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

#define VJ_EXPECT(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;

    VjDecompCampaignRunner runner;

    // 1. Initial unlock state: Sweet/Kids/Adult unlocked; V-Rated & Ultra V-Rated locked
    VJ_EXPECT(runner.is_difficulty_unlocked(CampaignDifficulty::Sweet));
    VJ_EXPECT(runner.is_difficulty_unlocked(CampaignDifficulty::Kids));
    VJ_EXPECT(runner.is_difficulty_unlocked(CampaignDifficulty::Adult));
    VJ_EXPECT(!runner.is_difficulty_unlocked(CampaignDifficulty::VRated));
    VJ_EXPECT(!runner.is_difficulty_unlocked(CampaignDifficulty::UltraVRated));
    VJ_EXPECT(!runner.start_new_campaign(CampaignDifficulty::VRated));
    VJ_EXPECT(runner.g_sys_difficulty_unlock_flags() == 0u);

    // 2. Full Episode 1..7 campaign clear on Sweet mode
    VJ_EXPECT(runner.start_new_campaign(CampaignDifficulty::Sweet, 500u));
    VJ_EXPECT(runner.snapshot().current_episode == CampaignEpisode::Episode1_Theater);
    VJ_EXPECT(runner.snapshot().v_points_wallet == 500u);

    // Step Episode 1 frame once to verify stage model binding
    Stage1FrameInput s1_in{};
    s1_in.slow_active = true;
    const Stage1StepSnapshot s1_snap = runner.step_episode1(s1_in);
    VJ_EXPECT(s1_snap.frame_index >= 1ull);

    for (uint32_t ep = 1u; ep <= 7u; ++ep) {
        CampaignEpisodeMetrics m{};
        m.clear_time_seconds = 190u + ep * 5u;
        m.v_points_earned    = 4200u;
        m.damage_taken       = 0u;
        VJ_EXPECT(runner.complete_current_episode(m));
    }

    const CampaignSnapshot sweet_snap = runner.snapshot();
    VJ_EXPECT(sweet_snap.campaign_cleared);
    VJ_EXPECT(sweet_snap.cleared_episodes_mask == kCampaignAllEpisodesMask);
    VJ_EXPECT(sweet_snap.unlocks.sweet_cleared);
    VJ_EXPECT(!sweet_snap.unlocks.v_rated_unlocked);
    VJ_EXPECT(sweet_snap.unlocks.difficulty_unlock_flags == 0u);
    VJ_EXPECT(sweet_snap.episode_records[0].rank == CampaignClearRank::RainbowV);

    // 3. Full Episode 1..7 campaign clear on Adult mode + Shop upgrades + Checkpoint round-trip
    VJ_EXPECT(runner.start_new_campaign(CampaignDifficulty::Adult, 0u));
    for (uint32_t ep = 1u; ep <= 3u; ++ep) {
        CampaignEpisodeMetrics m{210u, 3500u, 5u};
        VJ_EXPECT(runner.complete_current_episode(m));
    }
    VJ_EXPECT(runner.snapshot().current_episode == CampaignEpisode::Episode4_Escape);

    // Purchase V-Watch Shop upgrades mid-campaign
    VJ_EXPECT(runner.purchase_upgrade(CampaignShopUpgrade::LifeHeart));
    VJ_EXPECT(runner.purchase_upgrade(CampaignShopUpgrade::VfxGauge));
    VJ_EXPECT(runner.purchase_upgrade(CampaignShopUpgrade::RedHotOneHundred));
    VJ_EXPECT(!runner.purchase_upgrade(CampaignShopUpgrade::RedHotOneHundred)); // already owned
    VJ_EXPECT(runner.snapshot().inventory.life_hearts == 6u);
    VJ_EXPECT(runner.snapshot().inventory.vfx_gauge_level == 2u);
    VJ_EXPECT(runner.snapshot().inventory.red_hot_rank == 1u);

    // Create save checkpoint after Episode 3, corrupt copy check, and restore
    CampaignCheckpoint cp = runner.create_checkpoint();
    VJ_EXPECT(cp.current_episode == CampaignEpisode::Episode4_Escape);
    VJ_EXPECT(cp.cleared_episodes_mask == 0x07u);
    CampaignCheckpoint bad_cp = cp;
    bad_cp.v_points_wallet += 99999u;
    VJ_EXPECT(!runner.restore_checkpoint(bad_cp));
    VJ_EXPECT(runner.restore_checkpoint(cp));
    VJ_EXPECT(runner.snapshot().current_episode == CampaignEpisode::Episode4_Escape);
    VJ_EXPECT(runner.snapshot().inventory.life_hearts == 6u);

    // Finish Episodes 4..7 on Adult -> unlocks V-Rated (g_sys+0xD4 bit 0x01) + Silvia
    for (uint32_t ep = 4u; ep <= 7u; ++ep) {
        CampaignEpisodeMetrics m{220u, 4500u, 0u};
        VJ_EXPECT(runner.complete_current_episode(m));
    }

    const CampaignSnapshot adult_snap = runner.snapshot();
    VJ_EXPECT(adult_snap.campaign_cleared);
    VJ_EXPECT(adult_snap.unlocks.adult_cleared);
    VJ_EXPECT(adult_snap.unlocks.v_rated_unlocked);
    VJ_EXPECT(adult_snap.unlocks.silvia_unlocked);
    VJ_EXPECT(!adult_snap.unlocks.ultra_v_rated_unlocked);
    VJ_EXPECT((adult_snap.unlocks.difficulty_unlock_flags & kCampaignUnlockVRatedBit) != 0u);
    VJ_EXPECT(runner.is_difficulty_unlocked(CampaignDifficulty::VRated));

    // 4. Clear V-Rated Episodes 1..7 -> unlocks Ultra V-Rated (g_sys+0xD4 bit 0x02) + Alastor
    VJ_EXPECT(runner.start_new_campaign(CampaignDifficulty::VRated, 0u));
    for (uint32_t ep = 1u; ep <= 7u; ++ep) {
        CampaignEpisodeMetrics m{250u, 5000u, 10u};
        VJ_EXPECT(runner.complete_current_episode(m));
    }

    const CampaignSnapshot vrated_snap = runner.snapshot();
    VJ_EXPECT(vrated_snap.campaign_cleared);
    VJ_EXPECT(vrated_snap.unlocks.v_rated_cleared);
    VJ_EXPECT(vrated_snap.unlocks.ultra_v_rated_unlocked);
    VJ_EXPECT(vrated_snap.unlocks.alastor_unlocked);
    VJ_EXPECT((vrated_snap.unlocks.difficulty_unlock_flags & kCampaignUnlockUltraVRatedBit) != 0u);
    VJ_EXPECT(runner.is_difficulty_unlocked(CampaignDifficulty::UltraVRated));

    // 5. Label helpers sanity check
    VJ_EXPECT(VjDecompCampaignRunner::difficulty_to_string(CampaignDifficulty::UltraVRated) == "Ultra V-Rated");
    VJ_EXPECT(VjDecompCampaignRunner::episode_to_string(CampaignEpisode::Episode7_Finale) == "Episode 7: The Great Blue");

    std::cout << "[test_decomp_campaign_runner] assertions=" << g_assertions
              << " failures=" << g_failures << "\n";
    return (g_failures == 0) ? 0 : 1;
}
