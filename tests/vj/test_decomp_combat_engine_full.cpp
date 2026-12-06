#include "vj_decomp_combat_engine_full.hpp"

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

    VjDecompCombatEngineFull engine;

    // 1. Joe encounter: Slow dodge counter -> Zoom Red Hot One Hundred -> Projectile reflection -> Burnout & V-Film recovery
    CombatFullConfig joe_cfg{};
    joe_cfg.hero          = HeroVarId::Joe;
    joe_cfg.difficulty    = EnemyDodgeDifficulty::Adult;
    joe_cfg.player_max_hp = 100;
    joe_cfg.move_unlocks.red_hot_one_hundred_rank = 1u;
    joe_cfg.move_unlocks.air_joe_rank             = 1u;
    joe_cfg.move_unlocks.sliding_rank             = 1u;
    joe_cfg.move_unlocks.ukemi_rank               = 1u;
    joe_cfg.economy_cfg.max_gauge                 = 40.0f;
    joe_cfg.economy_cfg.drain_slow_per_sec        = 25.0f;
    joe_cfg.economy_cfg.drain_zoom_per_sec        = 20.0f;
    joe_cfg.economy_cfg.v_film_refill_amount      = 25.0f;

    engine.reset(joe_cfg);
    VJ_EXPECT(engine.spawn_enemy(101u, EnemyDodgeArchetype::Bianky, 2.0f));
    VJ_EXPECT(engine.spawn_enemy(102u, EnemyDodgeArchetype::Joker, 5.0f));
    VJ_EXPECT(engine.spawn_enemy(103u, EnemyDodgeArchetype::Rosky, 8.0f));
    VJ_EXPECT(engine.start_enemy_telegraph(101u, EnemyDodgeHeight::High, 20u));
    VJ_EXPECT(!engine.is_encounter_cleared());

    // Slow Dodge Counter on unit 101
    CombatFullFrameInput dodge_in{};
    dodge_in.pad_held       = kPadButtonSlow;
    dodge_in.dodge_input    = EnemyDodgeHeight::High;
    dodge_in.target_unit_id = 101u;
    const CombatFullFrameOutcome dodge_out = engine.step_frame(dodge_in);
    VJ_EXPECT(dodge_out.dodge_counter_triggered);
    VJ_EXPECT(dodge_out.active_vfx_mode == VfxMode::Slow);
    VJ_EXPECT((dodge_out.vfx_bitmask & kVfxMaskSlow) != 0u);
    VJ_EXPECT(dodge_out.dizzy_enemies >= 1u);
    VJ_EXPECT(!dodge_out.skulls_suppressed);
    VJ_EXPECT(engine.total_dodge_counters() == 1u);

    // Slow + Zoom Red Hot One Hundred flurry launching dizzy enemy into bowling chain
    CombatFullFrameInput redhot_in{};
    redhot_in.pad_held       = static_cast<uint16_t>(kPadButtonSlow | kPadButtonZoom);
    redhot_in.requested_move = PlayerMoveKind::RedHotOneHundred;
    redhot_in.target_unit_id = 101u;
    const CombatFullFrameOutcome redhot_out = engine.step_frame(redhot_in);
    VJ_EXPECT(redhot_out.move_accepted);
    VJ_EXPECT(redhot_out.active_move == PlayerMoveKind::RedHotOneHundred);
    VJ_EXPECT(redhot_out.damage_dealt_this_frame > 0);
    VJ_EXPECT(redhot_out.active_vfx_mode == VfxMode::SlowZoom);

    // Clear any hit-stop / move recovery frames so subsequent actions return to Idle cleanly
    for (int i = 0; i < 50; ++i) {
        const CombatFullFrameOutcome idle_step = engine.step_frame(CombatFullFrameInput{});
        if (!idle_step.hitstop_frozen && idle_step.active_move == PlayerMoveKind::Idle) {
            break;
        }
    }

    // Spawn enemy projectile overlapping hero punch box and reflect with Slow + Punch1
    ColSolveProjectile bullet{};
    bullet.proj_id     = 501u;
    bullet.owner       = ColSolveFaction::Enemy;
    bullet.pos_x       = 1.0f;
    bullet.pos_y       = 0.0f;
    bullet.vel_x       = -10.0f;
    bullet.damage      = 15;
    engine.spawn_enemy_projectile(bullet);

    CombatFullFrameInput refl_in{};
    refl_in.pad_held       = static_cast<uint16_t>(kPadButtonSlow | kPadButtonZoom);
    refl_in.requested_move = PlayerMoveKind::Punch1;
    refl_in.player_x       = 0.0f;
    refl_in.player_y       = 0.0f;
    const CombatFullFrameOutcome refl_out = engine.step_frame(refl_in);
    VJ_EXPECT(refl_out.projectile_reflected);
    VJ_EXPECT(engine.total_reflections() == 1u);

    // Drain VFX gauge to trigger Burnout, then recover with V-Film pickups
    bool saw_burnout = false;
    for (int i = 0; i < 120; ++i) {
        CombatFullFrameInput drain_in{};
        drain_in.pad_held = static_cast<uint16_t>(kPadButtonSlow | kPadButtonZoom);
        const CombatFullFrameOutcome drain_out = engine.step_frame(drain_in);
        if (drain_out.burnout_active) {
            saw_burnout = true;
            VJ_EXPECT(!drain_out.henshin_active);
            VJ_EXPECT(drain_out.vfx_bitmask == kVfxMaskNone);
            break;
        }
    }
    VJ_EXPECT(saw_burnout);

    // Collect V-Film to recover from Burnout, then strike & cash out combo
    CombatFullFrameInput recov_in{};
    recov_in.collect_v_film = true;
    recov_in.requested_move = PlayerMoveKind::Punch1;
    recov_in.target_unit_id = 101u;
    recov_in.cash_out_combo = true;
    const CombatFullFrameOutcome recov_out = engine.step_frame(recov_in);
    VJ_EXPECT(!recov_out.burnout_active);
    VJ_EXPECT(recov_out.henshin_active);
    VJ_EXPECT(recov_out.v_points_cashed_out > 0u);
    VJ_EXPECT(recov_out.total_v_points > 0ull);

    // 2. Silvia Replay 3x echo & glass-cannon verification
    CombatFullConfig silvia_cfg = joe_cfg;
    silvia_cfg.hero = HeroVarId::Silvia;
    engine.reset(silvia_cfg);
    VJ_EXPECT(engine.spawn_enemy(201u, EnemyDodgeArchetype::Bianky, 1.5f));
    CombatFullFrameInput silvia_in{};
    silvia_in.pad_held       = kPadButtonMach;
    silvia_in.requested_move = PlayerMoveKind::Punch1;
    silvia_in.target_unit_id = 201u;
    const CombatFullFrameOutcome silvia_out = engine.step_frame(silvia_in);
    VJ_EXPECT(silvia_out.active_hero == HeroVarId::Silvia);
    VJ_EXPECT(silvia_out.move_accepted);
    VJ_EXPECT(silvia_out.replay_echo_triggered);
    VJ_EXPECT(silvia_out.damage_dealt_this_frame > 0);

    // 3. Alastor Vortex/Air Dive + Ultra V-Rated skull suppression
    CombatFullConfig alastor_cfg = joe_cfg;
    alastor_cfg.hero       = HeroVarId::Alastor;
    alastor_cfg.difficulty = EnemyDodgeDifficulty::UltraVRated;
    engine.reset(alastor_cfg);
    VJ_EXPECT(engine.spawn_enemy(301u, EnemyDodgeArchetype::Cromarty, 2.0f));
    VJ_EXPECT(engine.start_enemy_telegraph(301u, EnemyDodgeHeight::Low, 18u));
    CombatFullFrameInput alastor_in{};
    alastor_in.requested_move    = PlayerMoveKind::Kick1;
    alastor_in.signature_special = true;
    alastor_in.target_unit_id    = 301u;
    const CombatFullFrameOutcome alastor_out = engine.step_frame(alastor_in);
    VJ_EXPECT(alastor_out.active_hero == HeroVarId::Alastor);
    VJ_EXPECT(alastor_out.skulls_suppressed);
    VJ_EXPECT(alastor_out.damage_dealt_this_frame > 0);

    // 4. Captain Blue + GVFJ08 Sweet Mode shield absorption
    CombatFullConfig blue_cfg = joe_cfg;
    blue_cfg.hero          = HeroVarId::CaptainBlue;
    blue_cfg.sweet_mode    = true;
    blue_cfg.sweet_shields = 2u;
    engine.reset(blue_cfg);
    VJ_EXPECT(engine.spawn_enemy(401u, EnemyDodgeArchetype::Gelhart, 2.0f));
    ColSolveProjectile blue_hazard{};
    blue_hazard.proj_id = 601u;
    blue_hazard.owner   = ColSolveFaction::Enemy;
    blue_hazard.pos_x   = 0.1f;
    blue_hazard.pos_y   = 0.0f;
    blue_hazard.vel_x   = -5.0f;
    blue_hazard.damage  = 20;
    engine.spawn_enemy_projectile(blue_hazard);

    const CombatFullFrameOutcome blue_out = engine.step_frame(CombatFullFrameInput{});
    VJ_EXPECT(blue_out.active_hero == HeroVarId::CaptainBlue);
    VJ_EXPECT(blue_out.damage_taken_this_frame == 0);
    VJ_EXPECT(blue_out.player_hp == 100);
    VJ_EXPECT(engine.heroes().sweet_mode().shield_charges_remaining == 1u);

    std::cout << "[test_decomp_combat_engine_full] assertions=" << g_assertions
              << " failures=" << g_failures << "\n";
    return (g_failures == 0) ? 0 : 1;
}
