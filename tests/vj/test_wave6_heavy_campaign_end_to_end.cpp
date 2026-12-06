#include "decompiled/vj_decomp_boss_frame_data_table.hpp"
#include "decompiled/vj_decomp_camera_cinematics_mgr.hpp"
#include "decompiled/vj_decomp_campaign_runner.hpp"
#include "decompiled/vj_decomp_combat_engine_full.hpp"
#include "decompiled/vj_decomp_fst_stage_loader.hpp"
#include "decompiled/vj_decomp_six_machine_shmup.hpp"
#include "decompiled/vj_decomp_speedrun_split_tracker.hpp"
#include "decompiled/vj_decomp_sweet_mode_rules.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

using namespace vj::decompiled;

namespace {

int g_assertions = 0;
int g_failures = 0;

void expect_true(bool cond, const char* msg) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

void run_full_7_episode_sweep(VjDecompCampaignRunner& runner, CampaignDifficulty diff) {
    expect_true(runner.start_new_campaign(diff, 6000u), "Campaign starts cleanly for target difficulty");
    (void)runner.step_episode1(Stage1FrameInput{});
    expect_true(runner.complete_current_episode(CampaignEpisodeMetrics{150u, 5000u, 0u}), "Episode 1 cleared");
    (void)runner.step_episode2(Stage2FrameInput{});
    expect_true(runner.complete_current_episode(CampaignEpisodeMetrics{160u, 5200u, 0u}), "Episode 2 cleared");
    (void)runner.step_episode3(Stage3FrameInput{});
    expect_true(runner.complete_current_episode(CampaignEpisodeMetrics{170u, 5400u, 0u}), "Episode 3 cleared");
    (void)runner.step_episode4(Stage4FrameInput{});
    expect_true(runner.complete_current_episode(CampaignEpisodeMetrics{180u, 5600u, 0u}), "Episode 4 cleared");
    (void)runner.step_episode5(Stage5FrameInput{});
    expect_true(runner.complete_current_episode(CampaignEpisodeMetrics{190u, 5800u, 0u}), "Episode 5 cleared");
    (void)runner.step_episode6(Stage6FrameInput{});
    expect_true(runner.complete_current_episode(CampaignEpisodeMetrics{200u, 6000u, 0u}), "Episode 6 cleared");
    (void)runner.step_episode7(Stage7FrameInput{});
    expect_true(runner.complete_current_episode(CampaignEpisodeMetrics{210u, 6500u, 0u}), "Episode 7 cleared");
}

void test_episodes_1_to_7_and_difficulty_unlock_cascade() {
    VjDecompCampaignRunner runner{};
    runner.reset_all();

    expect_true(runner.is_difficulty_unlocked(CampaignDifficulty::Sweet), "Sweet available at start");
    expect_true(runner.is_difficulty_unlocked(CampaignDifficulty::Kids), "Kids available at start");
    expect_true(runner.is_difficulty_unlocked(CampaignDifficulty::Adult), "Adult available at start");

    // 1. Adult campaign clear -> unlocks V-Rated + Silvia
    run_full_7_episode_sweep(runner, CampaignDifficulty::Adult);
    const CampaignSnapshot adult_snap = runner.snapshot();
    expect_true(adult_snap.campaign_cleared, "Adult campaign marked cleared");
    expect_true(adult_snap.cleared_episodes_mask == kCampaignAllEpisodesMask, "All 7 episodes bitmask set");
    expect_true(adult_snap.unlocks.v_rated_unlocked, "Adult clear unlocks V-Rated");
    expect_true(adult_snap.unlocks.silvia_unlocked, "Adult clear unlocks Silvia");
    expect_true((runner.g_sys_difficulty_unlock_flags() & kCampaignUnlockVRatedBit) != 0u,
                "g_sys+0xD4 V-Rated bit set after Adult clear");

    // Shop upgrade + checkpoint integrity round-trip
    const uint32_t heart_cost = runner.upgrade_cost(CampaignShopUpgrade::LifeHeart);
    expect_true(heart_cost > 0u, "LifeHeart upgrade has positive V-Point cost");
    expect_true(runner.purchase_upgrade(CampaignShopUpgrade::LifeHeart), "LifeHeart purchase succeeds");

    const CampaignCheckpoint cp = runner.create_checkpoint();
    expect_true(cp.checksum == VjDecompCampaignRunner::compute_checkpoint_checksum(cp),
                "Campaign checkpoint checksum matches deterministic computation");
    expect_true(runner.restore_checkpoint(cp), "Campaign checkpoint restores cleanly");

    // 2. V-Rated clear -> unlocks Ultra V-Rated + Alastor
    run_full_7_episode_sweep(runner, CampaignDifficulty::VRated);
    expect_true(runner.unlock_matrix().ultra_v_rated_unlocked, "V-Rated clear unlocks Ultra V-Rated");
    expect_true(runner.unlock_matrix().alastor_unlocked, "V-Rated clear unlocks Alastor");
    expect_true((runner.g_sys_difficulty_unlock_flags() & kCampaignUnlockUltraVRatedBit) != 0u,
                "g_sys+0xD4 Ultra V-Rated bit set after V-Rated clear");

    // 3. Ultra V-Rated clear
    run_full_7_episode_sweep(runner, CampaignDifficulty::UltraVRated);
    expect_true(runner.unlock_matrix().ultra_v_rated_cleared, "Ultra V-Rated campaign marked cleared");
}

void test_all_4_heroes_combat_engine_and_six_machine() {
    VjDecompCombatEngineFull combat{};
    const std::array<HeroVarId, 4u> all_heroes = {
        HeroVarId::Joe,
        HeroVarId::Silvia,
        HeroVarId::Alastor,
        HeroVarId::CaptainBlue
    };

    for (const HeroVarId hero : all_heroes) {
        CombatFullConfig cfg{};
        cfg.hero = hero;
        cfg.difficulty = EnemyDodgeDifficulty::Adult;
        cfg.sweet_mode = (hero == HeroVarId::Joe);
        cfg.sweet_shields = 3u;
        cfg.player_max_hp = 100;
        combat.reset(cfg);

        CombatFullFrameInput fin{};
        fin.grounded = true;
        fin.collect_v_film = true;
        const CombatFullFrameOutcome out = combat.step_frame(fin);
        expect_true(out.active_hero == hero, "Combat engine tracks active hero variant");
        expect_true(out.player_hp > 0 && out.henshin_active, "Hero stays active and healthy in encounter");
    }
    expect_true(combat.total_frames() >= 1ull, "Combat engine advances frame counter");

    // Six Machine Rail-Shooter across Episodes 1, 4, 7 + Omni-Six Boss
    VjDecompSixMachineShmup shmup{};
    shmup.reset(SixShmupEpisode::Episode7_OrbitalOmniSix);
    shmup.spawn_target(1u, 6.0f, 1.0f, 40.0f);
    shmup.engage_omni_six_boss(600.0f);

    SixShmupFrameInput sin{};
    sin.move_dx = 0.5f;
    sin.mach_speed_active = true;
    sin.fire_vulcan = true;
    sin.barrel_roll_trig = true;
    const SixShmupSnapshot s1 = shmup.step_frame(sin);
    expect_true(s1.episode == SixShmupEpisode::Episode7_OrbitalOmniSix, "Six Machine runs Episode 7 Orbital Omni-Six");
    expect_true(s1.vulcan_shots_fired > 0u, "Six Machine fires vulcan cannon");
    expect_true(s1.barrel_roll_iframes > 0u, "Barrel roll grants i-frames");
    expect_true(s1.boss.active, "Omni-Six boss is active");

    SixShmupFrameInput sin_mech{};
    sin_mech.transform_mech = true;
    sin_mech.slow_active = true;
    sin_mech.fire_missiles = true;
    const SixShmupSnapshot s2 = shmup.step_frame(sin_mech);
    expect_true(s2.form == SixShmupForm::SixMajinMech, "Six Machine transforms into Six Majin Mech");
}

void test_camera_fst_boss_table_sweet_rules_and_speedrun_splits() {
    // Camera Cinematics Manager
    VjDecompCameraCinematicsMgr cam_mgr{};
    cam_mgr.reset(0.0f, 2.0f);
    CamCineImpactRequest impact{};
    impact.shake_amplitude = 0.7f;
    impact.hit_stop_frames = 3u;
    impact.particle_burst_count = 4u;
    (void)cam_mgr.trigger_synchronized_impact(impact);

    CamCineFrameInput cin{};
    cin.vfx_mode = CamCineVfxMode::Slow;
    const CamCineFrameOutput cout = cam_mgr.step_frame(cin);
    expect_true(cout.frame_index == 1ull, "Camera cinematics advances frame index");
    expect_true(cout.active_vfx_mode == CamCineVfxMode::Slow, "Camera cinematics applies Slow VFX mode");

    // FST Stage Loader (312 genuine GVFJ08 FST entries)
    VjDecompFstStageLoader fst_loader{};
    expect_true(VjDecompFstStageLoader::total_campaign_scene_count() > 0u, "FST loader registers campaign scenes");
    expect_true(VjDecompFstStageLoader::is_valid_episode(EpisodeId::Episode1_TheaterAndCity),
                "Episode 1 recognized as valid episode");
    const FstEpisodePreloadManifest ep1_manifest =
        fst_loader.build_episode_manifest(EpisodeId::Episode1_TheaterAndCity, true);
    expect_true(!ep1_manifest.scenes.empty(), "Episode 1 FST preload manifest contains scenes");

    // Boss Frame Data Table (all 8 bosses)
    const auto& profiles = VjDecompBossFrameDataTable::all_profiles();
    expect_true(profiles.size() == kBossRosterCount, "Boss frame data table covers all 8 campaign bosses");
    const BossFrameProfile* leo = VjDecompBossFrameDataTable::find_profile(BossRosterId::FireLeo);
    expect_true(leo != nullptr && leo->id == BossRosterId::FireLeo, "Fire Leo profile located cleanly");

    const BossScaledEncounter blue_enc =
        VjDecompBossFrameDataTable::build_scaled_encounter(BossRosterId::KingBlue, StageDifficulty::Adult);
    expect_true(blue_enc.scaled_hp > 0, "King Blue scaled encounter has positive HP");
    const int32_t leo_dmg = VjDecompBossFrameDataTable::compute_hit_damage(
        BossRosterId::FireLeo,
        StageDifficulty::Adult,
        20,
        BossElementWeakness::SlowImpact,
        true
    );
    expect_true(leo_dmg > 0, "Boss hit damage calculation returns positive damage");

    // Sweet Mode Rules & Region Parity
    const SweetRuleRegionParityReport jp_parity =
        VjDecompSweetModeRules::inspect_region_parity(UnlockExtRegion::Gvfj08RevivalJp, 0u);
    const SweetRuleRegionParityReport us_parity =
        VjDecompSweetModeRules::inspect_region_parity(UnlockExtRegion::Gvfe08NtscUs, 0u);
    expect_true(jp_parity.sweet_mode_accessible, "JP Revival enables Sweet Mode");
    expect_true(!us_parity.sweet_mode_accessible, "US NTSC disables Sweet Mode");

    VjDecompSweetModeRules sweet_rules{};
    sweet_rules.configure(UnlockExtRegion::Gvfj08RevivalJp, UnlockExtDifficulty::Sweet);
    sweet_rules.activate_shield_shrine();
    const SweetRuleHitResolution hit_res = sweet_rules.resolve_incoming_hit(20);
    expect_true(hit_res.absorbed_by_shrine && hit_res.final_heart_damage == 0,
                "Sweet Mode Shield Shrine absorbs incoming hit cleanly");

    // Speedrun Split Tracker across Episodes 1..7
    VjDecompSpeedrunSplitTracker splits{};
    splits.start_run(CkptSaveHero::Joe, UnlockExtDifficulty::Adult, 0u);
    for (uint8_t ep = 1u; ep <= 7u; ++ep) {
        expect_true(splits.record_scene_split(ep, 1u, "boss_clear", 120.0f, 0u, 16000u),
                    "Speedrun scene split recorded");
        expect_true(splits.complete_episode(ep), "Speedrun episode finalized");
    }
    const SpeedrunLivePace pace = splits.live_pace();
    expect_true(pace.episodes_completed == 7u, "Speedrun tracker completed all 7 episodes");
    expect_true(pace.cumulative_damage == 0u, "Speedrun tracker confirms zero cumulative damage");
    expect_true(!splits.export_json().empty() && !splits.export_csv().empty(),
                "Speedrun JSON and CSV exports are non-empty");
}

} // namespace

int main() {
    test_episodes_1_to_7_and_difficulty_unlock_cascade();
    test_all_4_heroes_combat_engine_and_six_machine();
    test_camera_fst_boss_table_sweet_rules_and_speedrun_splits();

    std::cout << "test_wave6_heavy_campaign_end_to_end: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0) ? 0 : 1;
}
