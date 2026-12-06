#include "vj_decomp_combat_engine_full.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

DodgeDirection VjDecompCombatEngineFull::to_sim_dodge(EnemyDodgeHeight h) noexcept {
    switch (h) {
        case EnemyDodgeHeight::High: return DodgeDirection::High;
        case EnemyDodgeHeight::Low:  return DodgeDirection::Low;
        case EnemyDodgeHeight::None:
        default:                     return DodgeDirection::None;
    }
}

void VjDecompCombatEngineFull::reset(const CombatFullConfig& cfg) {
    cfg_                  = cfg;
    frame_index_          = 0ull;
    player_hp_            = (cfg.player_max_hp > 0) ? cfg.player_max_hp : 100;
    total_dodge_counters_ = 0u;
    total_reflections_    = 0u;
    projectiles_.clear();

    vfx_sim_.reset();
    moves_.reset();
    moves_.set_unlock_ranks(cfg.move_unlocks);
    enemy_ai_.reset(cfg.difficulty);
    collision_.reset();
    economy_.reset(cfg.economy_cfg);
    heroes_.select_hero(cfg.hero);
    heroes_.configure_sweet_mode(cfg.sweet_mode, true, cfg.sweet_shields);
}

void VjDecompCombatEngineFull::select_hero(HeroVarId hero, bool sweet_mode, uint32_t sweet_shields) {
    cfg_.hero = hero;
    cfg_.sweet_mode = sweet_mode;
    cfg_.sweet_shields = sweet_shields;
    heroes_.select_hero(hero);
    heroes_.configure_sweet_mode(sweet_mode, true, sweet_shields);
}

void VjDecompCombatEngineFull::set_unlock_ranks(const PlayerMoveUnlockRanks& ranks) noexcept {
    cfg_.move_unlocks = ranks;
    moves_.set_unlock_ranks(ranks);
}

bool VjDecompCombatEngineFull::spawn_enemy(uint32_t unit_id, EnemyDodgeArchetype archetype, float pos_x) {
    return enemy_ai_.spawn_enemy(unit_id, archetype, pos_x);
}

bool VjDecompCombatEngineFull::start_enemy_telegraph(uint32_t unit_id, EnemyDodgeHeight height, uint32_t telegraph_frames) {
    return enemy_ai_.start_attack_telegraph(unit_id, height, telegraph_frames);
}

void VjDecompCombatEngineFull::spawn_enemy_projectile(const ColSolveProjectile& proj) {
    projectiles_.push_back(proj);
}

bool VjDecompCombatEngineFull::is_encounter_cleared() const noexcept {
    const EnemyDodgeSquadStats st = enemy_ai_.stats();
    return st.total_units > 0u && st.alive_units == 0u;
}

CombatFullFrameOutcome VjDecompCombatEngineFull::step_frame(const CombatFullFrameInput& input) {
    ++frame_index_;
    CombatFullFrameOutcome out{};
    out.frame_index = frame_index_;
    out.active_hero = heroes_.active_hero();

    // 1. Optional V-Film pickup before stepping VFX economy
    if (input.collect_v_film) {
        economy_.collect_v_film(1u);
    }

    // 2. Hit-stop freeze check
    if (collision_.step_hitstop_frame()) {
        out.hitstop_frozen = true;
        const VfxEconSnapshot econ_snap = economy_.snapshot();
        out.vfx_gauge      = econ_snap.gauge;
        out.burnout_active = econ_snap.burnout_active;
        out.henshin_active = econ_snap.henshin_active;
        out.total_v_points = econ_snap.total_v_points;
        out.stylish_rank   = econ_snap.current_rank;
        out.player_hp      = player_hp_;
        const EnemyDodgeSquadStats st = enemy_ai_.stats();
        out.alive_enemies     = st.alive_units;
        out.dizzy_enemies     = st.dizzy_units;
        out.skulls_suppressed = st.skulls_suppressed;
        return out;
    }

    // 3. VFX Economy & Burnout gate
    const VfxEconSnapshot pre_econ = economy_.snapshot();
    const bool can_use_vfx = pre_econ.henshin_active && !pre_econ.burnout_active;

    VfxEconPowerFlags powers{};
    if (can_use_vfx) {
        powers.slow_active       = (input.pad_held & kPadButtonSlow) != 0u;
        powers.mach_speed_active = (input.pad_held & kPadButtonMach) != 0u;
        powers.zoom_active       = (input.pad_held & kPadButtonZoom) != 0u;
    }

    const float drain_mult = heroes_.active_profile().vfx_drain_mult *
                             (heroes_.sweet_mode().enabled ? heroes_.sweet_mode().vfx_drain_reduction : 1.0f);
    const float effective_dt = (powers.slow_active || powers.mach_speed_active || powers.zoom_active)
        ? (kFixedDtSec * drain_mult)
        : (kFixedDtSec * heroes_.active_profile().vfx_recharge_mult *
           (heroes_.sweet_mode().enabled ? heroes_.sweet_mode().vfx_recharge_boost : 1.0f));

    const VfxEconSnapshot econ_snap = economy_.step_seconds(effective_dt, powers);
    out.burnout_active = econ_snap.burnout_active;
    out.henshin_active = econ_snap.henshin_active;
    out.vfx_gauge      = econ_snap.gauge;

    // 4. Mirror into VfxCombatSim for canonical bitmask & time dilation
    CombatFrameInput sim_in{};
    sim_in.pad_held    = (econ_snap.henshin_active && !econ_snap.burnout_active) ? input.pad_held : uint16_t{0u};
    sim_in.pad_trig    = input.pad_trig;
    sim_in.dodge_input = to_sim_dodge(input.dodge_input);
    const CombatFrameResult sim_res = vfx_sim_.step_frame(sim_in);
    out.active_vfx_mode = econ_snap.burnout_active ? VfxMode::Normal : sim_res.active_mode;
    out.vfx_bitmask     = econ_snap.burnout_active ? kVfxMaskNone : sim_res.vfx_bitmask;

    // 5. Enemy Dodge-Counter evaluation (skull cues + Slow extended Dizzy)
    if (input.dodge_input != EnemyDodgeHeight::None && input.target_unit_id != 0u) {
        if (enemy_ai_.try_dodge_counter(input.target_unit_id, input.dodge_input, powers.slow_active)) {
            out.dodge_counter_triggered = true;
            ++total_dodge_counters_;
            economy_.register_combo_hit(150u, powers.slow_active);
        }
    }

    // 6. Player Move Execution & Cancel Tree
    PlayerMoveVfxContext move_vfx{};
    move_vfx.slow_active       = powers.slow_active;
    move_vfx.mach_speed_active = powers.mach_speed_active;
    move_vfx.zoom_active       = powers.zoom_active;
    move_vfx.airborne          = !input.grounded;
    move_vfx.locked_targets    = static_cast<uint32_t>((std::max)(size_t{1u}, enemy_ai_.stats().alive_units));

    if (input.requested_move != PlayerMoveKind::Idle) {
        out.move_accepted = moves_.request_move(input.requested_move, move_vfx);
    }
    const PlayerMoveStateSnapshot move_snap = moves_.step_frame(input.grounded);
    out.active_move = move_snap.active_move;

    // 7. Hero Variant Damage Evaluation + Knockback Bowling / Strike Delivery
    if (out.move_accepted && move_snap.last_move_damage > 0) {
        const bool secondary_vfx = powers.mach_speed_active;
        const HeroVarCombatEval eval = heroes_.evaluate_combat_exchange(
            move_snap.last_move_damage,
            0,
            secondary_vfx,
            input.signature_special
        );
        out.damage_dealt_this_frame = eval.outgoing_damage;
        out.replay_echo_triggered   = eval.replay_echo_triggered;

        const bool vfx_boosted = powers.slow_active || powers.mach_speed_active || powers.zoom_active;
        const uint32_t base_vpts = static_cast<uint32_t>((std::max)(10, eval.outgoing_damage * 4));
        economy_.register_combo_hit(base_vpts, vfx_boosted);

        if (input.target_unit_id != 0u) {
            const EnemyDodgeUnit* target = enemy_ai_.find_unit(input.target_unit_id);
            if (target != nullptr && target->state != EnemyDodgeState::Defeated) {
                const bool heavy_launch = (input.requested_move == PlayerMoveKind::RedHotOneHundred ||
                                           input.requested_move == PlayerMoveKind::Punch3 ||
                                           input.requested_move == PlayerMoveKind::Kick3 ||
                                           target->state == EnemyDodgeState::Dizzy);
                if (heavy_launch) {
                    const EnemyDodgeBowlingResult bowl = enemy_ai_.launch_knockback_bowling(
                        input.target_unit_id,
                        14.0f,
                        eval.outgoing_damage,
                        powers.slow_active
                    );
                    out.bowling_chain_hits = bowl.chain_hits;
                    if (bowl.chain_hits > 0u) {
                        collision_.trigger_hitstop(powers.zoom_active ? 4u : 2u);
                    }
                }
            }
        }
    }

    // 8. 2.5D Projectile Swept Collision & Slow-Punch Reflection
    const float reach = 1.8f * heroes_.active_profile().attack_range_mult;
    const ColSolveAabb hero_punch_box{
        input.player_x - reach, input.player_x + reach,
        input.player_y - 1.5f,  input.player_y + 1.5f,
        -1.0f, 1.0f
    };
    const ColSolveAabb hero_hurt_box{
        input.player_x - 0.6f, input.player_x + 0.6f,
        input.player_y - 1.0f, input.player_y + 1.0f,
        -1.0f, 1.0f
    };

    const bool swinging = (out.move_accepted && move_snap.active_move != PlayerMoveKind::Idle);
    for (auto& proj : projectiles_) {
        if (!proj.active) {
            continue;
        }
        const float time_scale = powers.slow_active ? 0.35f : 1.0f;
        const float dx = proj.vel_x * kFixedDtSec * time_scale;
        const float dy = proj.vel_y * kFixedDtSec * time_scale;

        if (proj.owner == ColSolveFaction::Enemy && swinging &&
            collision_.try_reflect_projectile(proj, hero_punch_box, powers.slow_active, powers.zoom_active)) {
            out.projectile_reflected = true;
            ++total_reflections_;
            economy_.register_combo_hit(250u, true);
            collision_.trigger_hitstop(3u);
        } else if (proj.owner == ColSolveFaction::Enemy) {
            const ColSolveAabb proj_box{
                proj.pos_x - proj.half_extent, proj.pos_x + proj.half_extent,
                proj.pos_y - proj.half_extent, proj.pos_y + proj.half_extent,
                proj.pos_z - 0.5f,             proj.pos_z + 0.5f
            };
            const ColSolveSweepHit hit = VjDecompCollisionSolver::sweep_aabb_against_target(
                proj_box, dx, dy, hero_hurt_box, 1u
            );
            if (hit.hit && move_snap.iframes_remaining == 0u) {
                const int32_t raw_dmg = econ_snap.burnout_active ? (proj.damage * 2) : proj.damage;
                const HeroVarCombatEval dmg_eval = heroes_.evaluate_combat_exchange(0, raw_dmg, false, false);
                out.damage_taken_this_frame += dmg_eval.incoming_heart_damage;
                player_hp_ = (std::max)(0, player_hp_ - dmg_eval.incoming_heart_damage);
                proj.active = false;
            }
        }
        proj.pos_x += dx;
        proj.pos_y += dy;
    }

    // 9. Step Enemy Squadron AI
    EnemyDodgePlayerAction ai_act{};
    ai_act.slow_active    = powers.slow_active;
    ai_act.dodge_input    = input.dodge_input;
    ai_act.target_unit_id = input.target_unit_id;
    enemy_ai_.step_frame(ai_act);

    // 10. Optional Stylish Combo Cash-Out
    if (input.cash_out_combo) {
        const VfxEconComboPayout payout = economy_.cash_out_combo();
        out.v_points_cashed_out = payout.v_points_earned;
    }

    const VfxEconSnapshot post_econ = economy_.snapshot();
    out.total_v_points    = post_econ.total_v_points;
    out.stylish_rank      = post_econ.current_rank;
    out.player_hp         = player_hp_;
    const EnemyDodgeSquadStats st = enemy_ai_.stats();
    out.alive_enemies     = st.alive_units;
    out.dizzy_enemies     = st.dizzy_units;
    out.skulls_suppressed = st.skulls_suppressed;

    return out;
}

} // namespace vj::decompiled
