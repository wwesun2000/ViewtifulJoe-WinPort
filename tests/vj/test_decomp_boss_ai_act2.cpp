#include "vj_decomp_boss_ai_act2.hpp"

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

void test_another_joe_clones_and_six_cannon() {
    vj::decompiled::VjBossAiAct2Model aj;
    aj.init_encounter(vj::decompiled::BossAct2Kind::AnotherJoe, vj::decompiled::BossAct2Difficulty::Adult);

    VJ_EXPECT(aj.summon_another_joe_clones(2u));
    VJ_EXPECT(aj.snapshot().active_clone_count == 4u);
    VJ_EXPECT(aj.is_real_clone_slot(2u));
    VJ_EXPECT(!aj.is_real_clone_slot(0u));

    // Hitting decoy slot 0 deals 0 HP damage and reduces clone count
    vj::decompiled::BossAct2VfxInput hit_decoy{};
    hit_decoy.target_clone_slot = 0u;
    VJ_EXPECT(aj.apply_player_hit(50, hit_decoy) == 0);
    VJ_EXPECT(aj.snapshot().active_clone_count == 3u);
    VJ_EXPECT(aj.snapshot().current_hp == aj.snapshot().max_hp);

    // Hitting real slot 2 dispels clones, stuns, and deals damage
    vj::decompiled::BossAct2VfxInput hit_real{};
    hit_real.target_clone_slot = 2u;
    hit_real.slow_active       = true;
    hit_real.zoom_active       = true;
    VJ_EXPECT(aj.apply_player_hit(50, hit_real) > 100);
    VJ_EXPECT(aj.snapshot().active_clone_count == 0u);
    VJ_EXPECT(aj.snapshot().phase == vj::decompiled::BossAct2Phase::Stunned);

    // Six Cannon lock-on broken by Slow + Perfect Dodge
    aj.init_encounter(vj::decompiled::BossAct2Kind::AnotherJoe, vj::decompiled::BossAct2Difficulty::Adult);
    VJ_EXPECT(aj.trigger_six_cannon_lock());
    VJ_EXPECT(aj.snapshot().six_cannon_locked);
    vj::decompiled::BossAct2VfxInput dodge{};
    dodge.slow_active   = true;
    dodge.perfect_dodge = true;
    const auto after_dodge = aj.step_frame(dodge);
    VJ_EXPECT(!after_dodge.six_cannon_locked);
    VJ_EXPECT(after_dodge.phase == vj::decompiled::BossAct2Phase::Stunned);
}

void test_fire_leo_five_ring_flame_armor_peeling() {
    vj::decompiled::VjBossAiAct2Model leo;
    leo.init_encounter(vj::decompiled::BossAct2Kind::FireLeo, vj::decompiled::BossAct2Difficulty::Adult);

    VJ_EXPECT(leo.snapshot().flame_rings_remaining == 5u);
    VJ_EXPECT(leo.snapshot().phase == vj::decompiled::BossAct2Phase::ArmorProtected);

    // Direct hit blocked while flame armor rings remain
    vj::decompiled::BossAct2VfxInput plain{};
    VJ_EXPECT(leo.apply_player_hit(60, plain) == 0);

    // Trigger magma burst and peel all 5 rings via Mach Speed strikes & Slow dodge counters
    VJ_EXPECT(leo.trigger_fire_leo_magma_burst());
    VJ_EXPECT(leo.snapshot().magma_burst_active);

    vj::decompiled::BossAct2VfxInput mach_hit{};
    mach_hit.mach_speed_active = true;
    mach_hit.attack_strike     = true;
    for (int i = 0; i < 3; ++i) {
        leo.step_frame(mach_hit);
    }
    VJ_EXPECT(leo.snapshot().flame_rings_remaining == 2u);
    VJ_EXPECT(!leo.snapshot().magma_burst_active);

    vj::decompiled::BossAct2VfxInput slow_dodge{};
    slow_dodge.slow_active   = true;
    slow_dodge.perfect_dodge = true;
    leo.step_frame(slow_dodge);
    VJ_EXPECT(leo.snapshot().flame_rings_remaining == 1u);
    leo.step_frame(slow_dodge);
    VJ_EXPECT(leo.snapshot().flame_rings_remaining == 0u);
    VJ_EXPECT(leo.snapshot().phase == vj::decompiled::BossAct2Phase::Stunned);

    // Now vulnerable to Slow+Zoom punish; crossing 50% HP escalates to Phase 2 and refreshes 5 flame rings
    vj::decompiled::BossAct2VfxInput punish{};
    punish.slow_active = true;
    punish.zoom_active = true;
    const int32_t dmg1 = leo.apply_player_hit(140, punish); // >300 -> crosses 50% of 600
    VJ_EXPECT(dmg1 > 300);
    VJ_EXPECT(leo.snapshot().encounter_stage == 2u);
    VJ_EXPECT(leo.snapshot().flame_rings_remaining == 5u);
    VJ_EXPECT(leo.snapshot().phase == vj::decompiled::BossAct2Phase::ArmorProtected);
}

void test_king_blue_phase1_to_phase2_cockpit_vulnerability() {
    vj::decompiled::VjBossAiAct2Model kb;
    kb.init_encounter(vj::decompiled::BossAct2Kind::KingBlue, vj::decompiled::BossAct2Difficulty::UltraVRated);

    VJ_EXPECT(kb.snapshot().lightning_barrier_up);
    VJ_EXPECT(!kb.snapshot().cockpit_vulnerable);
    VJ_EXPECT(kb.snapshot().cockpit_shield_hp == 200);

    // Blocked while lightning barrier is up
    vj::decompiled::BossAct2VfxInput plain{};
    VJ_EXPECT(kb.apply_player_hit(50, plain) == 0);

    // Break lightning barrier with Slow counter
    vj::decompiled::BossAct2VfxInput break_barrier{};
    break_barrier.slow_active   = true;
    break_barrier.attack_strike = true;
    kb.step_frame(break_barrier);
    VJ_EXPECT(!kb.snapshot().lightning_barrier_up);

    // Break cockpit shield with Zoom hits -> cockpit becomes exposed
    vj::decompiled::BossAct2VfxInput zoom_hit{};
    zoom_hit.zoom_active = true;
    VJ_EXPECT(kb.apply_player_hit(100, zoom_hit) == 150); // shield 200 -> 50
    VJ_EXPECT(!kb.snapshot().cockpit_vulnerable);
    VJ_EXPECT(kb.apply_player_hit(50, zoom_hit) == 75);   // shield -> 0, exposed!
    VJ_EXPECT(kb.snapshot().cockpit_vulnerable);
    VJ_EXPECT(kb.snapshot().phase == vj::decompiled::BossAct2Phase::CockpitExposed);

    // Strike exposed cockpit across 50% HP -> transitions to Phase 2 and re-arms barrier + shield
    vj::decompiled::BossAct2VfxInput sz{};
    sz.slow_active = true;
    sz.zoom_active = true;
    VJ_EXPECT(kb.apply_player_hit(200, sz) > 450); // > 50% of 900
    VJ_EXPECT(kb.snapshot().encounter_stage == 2u);
    VJ_EXPECT(kb.snapshot().lightning_barrier_up);
    VJ_EXPECT(!kb.snapshot().cockpit_vulnerable);

    // Break Phase 2 barrier + shield and KO King Blue
    kb.step_frame(break_barrier);
    kb.apply_player_hit(150, zoom_hit);
    VJ_EXPECT(kb.snapshot().cockpit_vulnerable);
    while (!kb.is_defeated()) {
        kb.apply_player_hit(120, sz);
    }
    VJ_EXPECT(kb.snapshot().phase == vj::decompiled::BossAct2Phase::Defeated);
    VJ_EXPECT(kb.snapshot().current_hp == 0);
}

} // namespace

int main() {
    test_another_joe_clones_and_six_cannon();
    test_fire_leo_five_ring_flame_armor_peeling();
    test_king_blue_phase1_to_phase2_cockpit_vulnerability();

    std::cout << "test_decomp_boss_ai_act2: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
