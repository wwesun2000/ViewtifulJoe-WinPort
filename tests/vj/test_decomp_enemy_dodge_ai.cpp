#include "vj_decomp_enemy_dodge_ai.hpp"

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

void test_skull_telegraph_visibility_vs_ultra_v_rated() {
    vj::decompiled::VjDecompEnemyDodgeAi squad;
    squad.reset(vj::decompiled::EnemyDodgeDifficulty::Adult);
    VJ_EXPECT(vj::decompiled::VjDecompEnemyDodgeAi::skulls_visible_for_difficulty(
        vj::decompiled::EnemyDodgeDifficulty::Sweet));
    VJ_EXPECT(vj::decompiled::VjDecompEnemyDodgeAi::skulls_visible_for_difficulty(
        vj::decompiled::EnemyDodgeDifficulty::Kids));
    VJ_EXPECT(vj::decompiled::VjDecompEnemyDodgeAi::skulls_visible_for_difficulty(
        vj::decompiled::EnemyDodgeDifficulty::Adult));
    VJ_EXPECT(vj::decompiled::VjDecompEnemyDodgeAi::skulls_visible_for_difficulty(
        vj::decompiled::EnemyDodgeDifficulty::VRated));
    VJ_EXPECT(!vj::decompiled::VjDecompEnemyDodgeAi::skulls_visible_for_difficulty(
        vj::decompiled::EnemyDodgeDifficulty::UltraVRated));

    VJ_EXPECT(squad.spawn_enemy(1u, vj::decompiled::EnemyDodgeArchetype::Bianky, 10.0f));
    VJ_EXPECT(squad.start_attack_telegraph(1u, vj::decompiled::EnemyDodgeHeight::High, 20u));
    VJ_EXPECT(squad.find_unit(1u)->skull_cue_visible);
    VJ_EXPECT(!squad.stats().skulls_suppressed);

    // Switching to Ultra V-Rated strictly suppresses skull warning cues
    squad.set_difficulty(vj::decompiled::EnemyDodgeDifficulty::UltraVRated);
    VJ_EXPECT(!squad.find_unit(1u)->skull_cue_visible);
    VJ_EXPECT(squad.stats().skulls_suppressed);
}

void test_slow_dodge_counter_and_dizzy_window() {
    vj::decompiled::VjDecompEnemyDodgeAi squad;
    squad.reset(vj::decompiled::EnemyDodgeDifficulty::Adult);
    VJ_EXPECT(squad.spawn_enemy(10u, vj::decompiled::EnemyDodgeArchetype::Rosky, 0.0f));
    VJ_EXPECT(squad.spawn_enemy(11u, vj::decompiled::EnemyDodgeArchetype::Joker, 5.0f));
    VJ_EXPECT(squad.find_unit(10u)->shielded);

    VJ_EXPECT(squad.start_attack_telegraph(10u, vj::decompiled::EnemyDodgeHeight::Low, 24u));
    // Wrong dodge direction fails
    VJ_EXPECT(!squad.try_dodge_counter(10u, vj::decompiled::EnemyDodgeHeight::High, true));
    VJ_EXPECT(squad.find_unit(10u)->state == vj::decompiled::EnemyDodgeState::Telegraph);

    // Matching Low dodge with Slow strips Rosky shield and opens extended 120-frame dizzy window
    VJ_EXPECT(squad.try_dodge_counter(10u, vj::decompiled::EnemyDodgeHeight::Low, true));
    VJ_EXPECT(squad.find_unit(10u)->state == vj::decompiled::EnemyDodgeState::Dizzy);
    VJ_EXPECT(!squad.find_unit(10u)->shielded);
    VJ_EXPECT(squad.find_unit(10u)->dizzy_frames_left == 120u);

    // Compare against non-Slow dodge dizzy window on Joker (75 frames)
    VJ_EXPECT(squad.start_attack_telegraph(11u, vj::decompiled::EnemyDodgeHeight::High, 24u));
    VJ_EXPECT(squad.try_dodge_counter(11u, vj::decompiled::EnemyDodgeHeight::High, false));
    VJ_EXPECT(squad.find_unit(11u)->dizzy_frames_left == 75u);
    VJ_EXPECT(squad.stats().dodge_counters_total == 2u);
}

void test_multi_enemy_knockback_bowling_combo() {
    vj::decompiled::VjDecompEnemyDodgeAi squad;
    squad.reset(vj::decompiled::EnemyDodgeDifficulty::Adult);

    VJ_EXPECT(squad.spawn_enemy(20u, vj::decompiled::EnemyDodgeArchetype::Bianky, 0.0f));
    VJ_EXPECT(squad.spawn_enemy(21u, vj::decompiled::EnemyDodgeArchetype::Bianky, 40.0f));
    VJ_EXPECT(squad.spawn_enemy(22u, vj::decompiled::EnemyDodgeArchetype::Cromarty, 80.0f));
    VJ_EXPECT(squad.spawn_enemy(23u, vj::decompiled::EnemyDodgeArchetype::Gelhart, 120.0f));
    VJ_EXPECT(squad.spawn_enemy(24u, vj::decompiled::EnemyDodgeArchetype::Joker, 500.0f)); // out of path

    // Launch unit 20 with vel_x = 10.0 over 18 frames (travel 0 -> 180) under Slow with 45 base dmg (67 Slow dmg)
    const auto bowl = squad.launch_knockback_bowling(20u, 10.0f, 45, true);
    VJ_EXPECT(bowl.chain_hits == 3u); // hits 21, 22, 23 (misses 24 at x=500)
    VJ_EXPECT(bowl.enemies_defeated == 1u); // Bianky (60 HP) defeated by 67 dmg
    VJ_EXPECT(bowl.enemies_dizzied == 2u);  // Cromarty & Gelhart dizzied
    VJ_EXPECT(bowl.v_point_bonus == 400u);  // 50 * 2^(3-1) * 2 (Slow) = 400
    VJ_EXPECT(squad.find_unit(21u)->state == vj::decompiled::EnemyDodgeState::Defeated);
    VJ_EXPECT(squad.find_unit(22u)->state == vj::decompiled::EnemyDodgeState::Dizzy);
    VJ_EXPECT(squad.find_unit(24u)->state == vj::decompiled::EnemyDodgeState::Idle);
    VJ_EXPECT(squad.stats().bowling_chains_total == 1u);
    VJ_EXPECT(squad.stats().total_v_point_bonus == 400u);
    VJ_EXPECT(squad.stats().alive_units == 4u);
}

} // namespace

int main() {
    test_skull_telegraph_visibility_vs_ultra_v_rated();
    test_slow_dodge_counter_and_dizzy_window();
    test_multi_enemy_knockback_bowling_combo();

    std::cout << "test_decomp_enemy_dodge_ai: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
