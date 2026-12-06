#include "vj_decomp_six_machine_shmup.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

void VjDecompSixMachineShmup::reset(SixShmupEpisode episode) {
    frame_index_          = 0ull;
    episode_              = episode;
    form_                 = SixShmupForm::JetFighter;
    pos_x_                = 0.0f;
    pos_y_                = 0.0f;
    hull_hp_              = 100.0f;
    vulcan_heat_          = 0.0f;
    vulcan_overheated_    = false;
    vulcan_shots_fired_   = 0u;
    overdrive_shots_      = 0u;
    locked_target_count_  = 0u;
    missiles_launched_    = 0u;
    missile_cooldown_fr_  = 0u;
    barrel_roll_iframes_  = 0u;
    barrel_roll_cooldown_ = 0u;
    hazards_evaded_       = 0u;
    hits_taken_           = 0u;
    distance_traveled_    = 0.0f;
    v_points_             = 0u;
    boss_                 = SixShmupBossState{};
    targets_.clear();
    hazards_.clear();

    gimmicks_.reset();
    gimmicks_.enter_six_machine_section();
}

void VjDecompSixMachineShmup::spawn_target(uint32_t target_id, float pos_x, float pos_y, float hp) {
    SixShmupTarget t{};
    t.target_id = target_id;
    t.pos_x     = pos_x;
    t.pos_y     = pos_y;
    t.hp        = (hp > 0.0f) ? hp : 50.0f;
    t.alive     = true;
    targets_.push_back(t);
}

void VjDecompSixMachineShmup::spawn_hazard(const SixShmupHazard& hazard) {
    hazards_.push_back(hazard);
}

void VjDecompSixMachineShmup::engage_omni_six_boss(float max_hp) noexcept {
    boss_.active            = true;
    boss_.max_hp            = (max_hp > 10.0f) ? max_hp : 600.0f;
    boss_.hp                = boss_.max_hp;
    boss_.phase             = SixShmupBossPhase::Phase1_ArmorHull;
    boss_.phase_transitions = 0u;
    boss_.barrage_active    = false;
}

void VjDecompSixMachineShmup::update_boss_phase() noexcept {
    if (!boss_.active || boss_.phase == SixShmupBossPhase::Defeated) {
        return;
    }
    const SixShmupBossPhase prev = boss_.phase;
    const float ratio = (boss_.max_hp > 0.0f) ? (boss_.hp / boss_.max_hp) : 0.0f;
    if (boss_.hp <= 0.0f) {
        boss_.hp             = 0.0f;
        boss_.phase          = SixShmupBossPhase::Defeated;
        boss_.barrage_active = false;
        v_points_           += 1500u;
    } else if (ratio <= 0.33f) {
        boss_.phase          = SixShmupBossPhase::Phase3_FinalBarrage;
        boss_.barrage_active = true;
    } else if (ratio <= 0.66f) {
        boss_.phase          = SixShmupBossPhase::Phase2_CoreExposed;
        boss_.barrage_active = false;
    } else {
        boss_.phase = SixShmupBossPhase::Phase1_ArmorHull;
    }
    if (boss_.phase != prev) {
        ++boss_.phase_transitions;
    }
}

void VjDecompSixMachineShmup::apply_boss_damage(float dmg) noexcept {
    if (!boss_.active || boss_.phase == SixShmupBossPhase::Defeated || dmg <= 0.0f) {
        return;
    }
    // Phase 1 armor mitigates 25%; Six Majin form deals +50% bonus damage in Episode 7
    float mult = (boss_.phase == SixShmupBossPhase::Phase1_ArmorHull) ? 0.75f : 1.0f;
    if (form_ == SixShmupForm::SixMajinMech) {
        mult *= 1.50f;
    }
    boss_.hp = (std::max)(0.0f, boss_.hp - dmg * mult);
    update_boss_phase();
}

SixShmupSnapshot VjDecompSixMachineShmup::step_frame(const SixShmupFrameInput& input) {
    ++frame_index_;

    // 1. Mech transformation toggle (Six Majin available in Episode 7)
    if (input.transform_mech && episode_ == SixShmupEpisode::Episode7_OrbitalOmniSix) {
        form_ = SixShmupForm::SixMajinMech;
    }

    // 2. Barrel Roll dodge i-frames & cooldowns
    if (barrel_roll_iframes_ > 0u) {
        --barrel_roll_iframes_;
    }
    if (barrel_roll_cooldown_ > 0u) {
        --barrel_roll_cooldown_;
    }
    if (missile_cooldown_fr_ > 0u) {
        --missile_cooldown_fr_;
    }
    if (input.barrel_roll_trig && barrel_roll_cooldown_ == 0u) {
        barrel_roll_iframes_  = kBarrelRollIFrames;
        barrel_roll_cooldown_ = kBarrelRollCooldownFr;
    }

    // 3. Jet-flight movement & distance progression
    const float clamped_dx = std::clamp(input.move_dx, -1.0f, 1.0f);
    const float clamped_dy = std::clamp(input.move_dy, -1.0f, 1.0f);
    const float speed_mult = input.mach_speed_active ? 1.75f : (input.slow_active ? 0.55f : 1.0f);
    pos_x_ = std::clamp(pos_x_ + clamped_dx * 0.45f * speed_mult, -kMaxBoundsX, kMaxBoundsX);
    pos_y_ = std::clamp(pos_y_ + clamped_dy * 0.45f * speed_mult, -kMaxBoundsY, kMaxBoundsY);
    distance_traveled_ += 2.5f * speed_mult;

    // Mirror into clean-room stage gimmick Six Machine state
    StageGimVfxState gim_vfx{};
    gim_vfx.slow_active       = input.slow_active;
    gim_vfx.mach_speed_active = input.mach_speed_active;
    gim_vfx.zoom_active       = input.zoom_active;
    gim_vfx.strike_input      = input.fire_vulcan;
    (void)gimmicks_.step_six_machine(clamped_dx, clamped_dy, input.fire_vulcan, input.fire_missiles, gim_vfx);

    // 4. Twin Vulcan Cannon + Mach Speed Overdrive + Heat Cooldown
    if (input.fire_vulcan && !vulcan_overheated_) {
        const bool overdrive = input.mach_speed_active;
        const uint32_t burst = overdrive ? 2u : 1u;
        vulcan_shots_fired_ += burst;
        if (overdrive) {
            overdrive_shots_ += burst;
        }
        const float heat_delta = overdrive ? 14.0f : 7.5f;
        vulcan_heat_ = (std::min)(kOverheatThreshold, vulcan_heat_ + heat_delta);
        if (vulcan_heat_ >= kOverheatThreshold) {
            vulcan_overheated_ = true;
        }

        const float shot_dmg = (overdrive ? 26.0f : 12.0f) * (input.zoom_active ? 1.25f : 1.0f);
        bool hit_target = false;
        for (auto& t : targets_) {
            if (!t.alive) continue;
            t.hp -= shot_dmg;
            hit_target = true;
            if (t.hp <= 0.0f) {
                t.hp    = 0.0f;
                t.alive = false;
                t.locked = false;
                v_points_ += 100u;
            }
            break;
        }
        if (!hit_target && boss_.active) {
            apply_boss_damage(shot_dmg);
            v_points_ += overdrive ? 40u : 20u;
        }
    } else {
        // Cooldown per frame when not firing (or while locked out by overheat)
        const float cool_rate = input.slow_active ? 4.0f : 8.5f;
        vulcan_heat_ = (std::max)(0.0f, vulcan_heat_ - cool_rate);
        if (vulcan_overheated_ && vulcan_heat_ <= kOverheatResumeCeiling) {
            vulcan_overheated_ = false;
        }
    }

    // 5. Slow Missile Homing Lock-On Acquisition & Salvo Launch
    if (input.slow_active && missile_cooldown_fr_ == 0u) {
        if (locked_target_count_ < kMaxMissileLocks) {
            bool acquired = false;
            for (auto& t : targets_) {
                if (t.alive && !t.locked) {
                    t.locked = true;
                    ++locked_target_count_;
                    acquired = true;
                    break;
                }
            }
            if (!acquired && boss_.active && boss_.phase != SixShmupBossPhase::Defeated) {
                ++locked_target_count_;
            }
        }
    }

    if (input.fire_missiles && missile_cooldown_fr_ == 0u) {
        const uint32_t salvo = (locked_target_count_ > 0u) ? locked_target_count_ : 1u;
        missiles_launched_  += salvo;
        missile_cooldown_fr_ = kMissileCooldownFrames;

        uint32_t remaining = salvo;
        for (auto& t : targets_) {
            if (remaining == 0u) break;
            if (t.alive && t.locked) {
                t.locked = false;
                t.hp -= 45.0f;
                --remaining;
                if (t.hp <= 0.0f) {
                    t.hp    = 0.0f;
                    t.alive = false;
                    v_points_ += 150u;
                }
            }
        }
        if (remaining > 0u && boss_.active) {
            apply_boss_damage(static_cast<float>(remaining) * 55.0f);
            v_points_ += remaining * 60u;
        }
        locked_target_count_ = 0u;
    }

    // 6. Swept 2.5D Hazard Collision & Barrel Roll Evasion
    const ColSolveAabb ship_box{
        pos_x_ - 0.8f, pos_x_ + 0.8f,
        pos_y_ - 0.6f, pos_y_ + 0.6f,
        -1.0f, 1.0f
    };
    const float time_scale = input.slow_active ? 0.35f : 1.0f;
    for (auto& hz : hazards_) {
        if (!hz.active) continue;
        const float dx = hz.vel_x * kFixedDtSec * time_scale;
        const float dy = hz.vel_y * kFixedDtSec * time_scale;
        const ColSolveAabb hz_box{
            hz.pos_x - hz.half_extent, hz.pos_x + hz.half_extent,
            hz.pos_y - hz.half_extent, hz.pos_y + hz.half_extent,
            -0.5f, 0.5f
        };
        const ColSolveSweepHit hit = VjDecompCollisionSolver::sweep_aabb_against_target(
            hz_box, dx, dy, ship_box, hz.hazard_id
        );
        if (hit.hit) {
            if (barrel_roll_iframes_ > 0u) {
                ++hazards_evaded_;
                v_points_ += 120u;
            } else {
                ++hits_taken_;
                hull_hp_ = (std::max)(0.0f, hull_hp_ - hz.damage);
            }
            hz.active = false;
        }
        hz.pos_x += dx;
        hz.pos_y += dy;
    }

    return snapshot();
}

SixShmupSnapshot VjDecompSixMachineShmup::snapshot() const noexcept {
    SixShmupSnapshot snap{};
    snap.frame_index          = frame_index_;
    snap.episode              = episode_;
    snap.form                 = form_;
    snap.pos_x                = pos_x_;
    snap.pos_y                = pos_y_;
    snap.hull_hp              = hull_hp_;
    snap.vulcan_heat          = vulcan_heat_;
    snap.vulcan_overheated    = vulcan_overheated_;
    snap.vulcan_shots_fired   = vulcan_shots_fired_;
    snap.overdrive_shots      = overdrive_shots_;
    snap.locked_target_count  = locked_target_count_;
    snap.missiles_launched    = missiles_launched_;
    snap.missile_cooldown_fr  = missile_cooldown_fr_;
    snap.barrel_roll_iframes  = barrel_roll_iframes_;
    snap.barrel_roll_cooldown = barrel_roll_cooldown_;
    snap.hazards_evaded       = hazards_evaded_;
    snap.hits_taken           = hits_taken_;
    snap.distance_traveled    = distance_traveled_;
    snap.v_points             = v_points_;
    snap.boss                 = boss_;
    return snap;
}

std::string_view VjDecompSixMachineShmup::boss_phase_to_string(SixShmupBossPhase phase) noexcept {
    switch (phase) {
        case SixShmupBossPhase::Phase1_ArmorHull:    return "Phase1_ArmorHull";
        case SixShmupBossPhase::Phase2_CoreExposed:  return "Phase2_CoreExposed";
        case SixShmupBossPhase::Phase3_FinalBarrage: return "Phase3_FinalBarrage";
        case SixShmupBossPhase::Defeated:            return "Defeated";
        case SixShmupBossPhase::None:
        default:                                     return "None";
    }
}

std::string_view VjDecompSixMachineShmup::form_to_string(SixShmupForm form) noexcept {
    switch (form) {
        case SixShmupForm::SixMajinMech: return "SixMajinMech";
        case SixShmupForm::JetFighter:
        default:                         return "JetFighter";
    }
}

} // namespace vj::decompiled
