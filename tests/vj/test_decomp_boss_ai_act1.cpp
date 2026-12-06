#include "vj_decomp_boss_ai_act1.hpp"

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

void run_boss_slow_counter_to_ko(
    vj::decompiled::BossAct1Kind boss,
    vj::decompiled::BossAct1Move counter_move,
    vj::decompiled::BossAct1Difficulty diff
) {
    vj::decompiled::VjBossAiAct1Model ai;
    ai.init_encounter(boss, diff);

    const auto init_snap = ai.snapshot();
    VJ_EXPECT(init_snap.boss == boss);
    VJ_EXPECT(init_snap.difficulty == diff);
    VJ_EXPECT(init_snap.current_hp == init_snap.max_hp);
    VJ_EXPECT(init_snap.skull_hint_shown == (diff != vj::decompiled::BossAct1Difficulty::UltraVRated));

    // Trigger signature telegraph and advance until Attack phase
    VJ_EXPECT(ai.trigger_move_telegraph(counter_move));
    vj::decompiled::BossAct1VfxInput neutral{};
    while (ai.snapshot().phase == vj::decompiled::BossAct1Phase::Telegraph) {
        ai.step_frame(neutral);
    }
    VJ_EXPECT(ai.snapshot().phase == vj::decompiled::BossAct1Phase::Attack);

    // Execute Slow counter -> boss enters Stunned
    vj::decompiled::BossAct1VfxInput slow_counter{};
    slow_counter.slow_active    = true;
    slow_counter.counter_strike = true;
    const auto stunned = ai.step_frame(slow_counter);
    VJ_EXPECT(stunned.phase == vj::decompiled::BossAct1Phase::Stunned);
    VJ_EXPECT(stunned.stuns_inflicted == 1u);
    VJ_EXPECT(stunned.stun_frames_left > 0u);

    // Punish with Slow + Zoom combo until KO
    vj::decompiled::BossAct1VfxInput slow_zoom{};
    slow_zoom.slow_active = true;
    slow_zoom.zoom_active = true;
    const int32_t first_hit = ai.apply_player_hit(40, slow_zoom);
    VJ_EXPECT(first_hit > 100); // 40 * 1.5 (stun) * 1.75 (Slow+Zoom) = 105

    while (!ai.is_defeated()) {
        ai.apply_player_hit(80, slow_zoom);
    }
    const auto ko = ai.snapshot();
    VJ_EXPECT(ko.phase == vj::decompiled::BossAct1Phase::Defeated);
    VJ_EXPECT(ko.current_hp == 0 && ko.remaining_bars == 0u);
}

void test_ultra_v_rated_aggression_and_hulk_wall_stun() {
    vj::decompiled::VjBossAiAct1Model adult;
    vj::decompiled::VjBossAiAct1Model uvr;
    adult.init_encounter(vj::decompiled::BossAct1Kind::HulkDavidson, vj::decompiled::BossAct1Difficulty::Adult);
    uvr.init_encounter(vj::decompiled::BossAct1Kind::HulkDavidson, vj::decompiled::BossAct1Difficulty::UltraVRated);

    // Ultra V-Rated has extra HP bar, higher aggression scale, and shorter telegraph
    VJ_EXPECT(uvr.snapshot().total_bars == adult.snapshot().total_bars + 1u);
    VJ_EXPECT(uvr.snapshot().aggression_scale > adult.snapshot().aggression_scale);

    adult.trigger_move_telegraph(vj::decompiled::BossAct1Move::HulkWallCharge);
    uvr.trigger_move_telegraph(vj::decompiled::BossAct1Move::HulkWallCharge);
    VJ_EXPECT(uvr.snapshot().phase_frames_left < adult.snapshot().phase_frames_left);

    // Step Hulk Wall Charge through Attack without counter -> wall crash self-stun
    vj::decompiled::BossAct1VfxInput neutral{};
    while (adult.snapshot().phase != vj::decompiled::BossAct1Phase::Stunned) {
        adult.step_frame(neutral);
    }
    VJ_EXPECT(adult.snapshot().stuns_inflicted == 1u);
}

} // namespace

int main() {
    // Test all 3 bosses across Adult and Ultra V-Rated
    run_boss_slow_counter_to_ko(
        vj::decompiled::BossAct1Kind::CharlesIII,
        vj::decompiled::BossAct1Move::CharlesCeilingHang,
        vj::decompiled::BossAct1Difficulty::Adult
    );
    run_boss_slow_counter_to_ko(
        vj::decompiled::BossAct1Kind::HulkDavidson,
        vj::decompiled::BossAct1Move::HulkRocketBarrage,
        vj::decompiled::BossAct1Difficulty::Adult
    );
    run_boss_slow_counter_to_ko(
        vj::decompiled::BossAct1Kind::GranBruce,
        vj::decompiled::BossAct1Move::BruceSeaMineDrop,
        vj::decompiled::BossAct1Difficulty::Adult
    );
    run_boss_slow_counter_to_ko(
        vj::decompiled::BossAct1Kind::CharlesIII,
        vj::decompiled::BossAct1Move::CharlesCeilingHang,
        vj::decompiled::BossAct1Difficulty::UltraVRated
    );
    run_boss_slow_counter_to_ko(
        vj::decompiled::BossAct1Kind::HulkDavidson,
        vj::decompiled::BossAct1Move::HulkRocketBarrage,
        vj::decompiled::BossAct1Difficulty::UltraVRated
    );
    run_boss_slow_counter_to_ko(
        vj::decompiled::BossAct1Kind::GranBruce,
        vj::decompiled::BossAct1Move::BruceSeaMineDrop,
        vj::decompiled::BossAct1Difficulty::UltraVRated
    );

    test_ultra_v_rated_aggression_and_hulk_wall_stun();

    std::cout << "test_decomp_boss_ai_act1: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
