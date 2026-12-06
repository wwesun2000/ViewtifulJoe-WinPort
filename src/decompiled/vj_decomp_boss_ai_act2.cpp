#include "vj_decomp_boss_ai_act2.hpp"

#include <cmath>

namespace vj::decompiled {

void VjBossAiAct2Model::init_encounter(BossAct2Kind boss, BossAct2Difficulty difficulty) noexcept {
    boss_                  = boss;
    difficulty_            = difficulty;
    encounter_stage_       = 1u;
    active_clone_count_    = 0u;
    real_clone_slot_       = 0u;
    six_cannon_locked_     = false;
    flame_rings_remaining_ = 0u;
    magma_burst_active_    = false;
    lightning_barrier_up_  = false;
    cockpit_shield_hp_     = 0;
    cockpit_vulnerable_    = false;
    stun_frames_left_      = 0u;
    total_frames_          = 0ull;
    last_damage_taken_     = 0;

    switch (boss) {
        case BossAct2Kind::AnotherJoe:
            max_hp_ = 480;
            phase_  = BossAct2Phase::Idle;
            break;
        case BossAct2Kind::FireLeo:
            max_hp_                = 600;
            flame_rings_remaining_ = kBossAct2FireLeoMaxRings;
            phase_                 = BossAct2Phase::ArmorProtected;
            break;
        case BossAct2Kind::KingBlue:
            max_hp_               = 720;
            lightning_barrier_up_ = true;
            cockpit_shield_hp_    = 150;
            cockpit_vulnerable_   = false;
            phase_                = BossAct2Phase::ArmorProtected;
            break;
    }

    if (difficulty == BossAct2Difficulty::UltraVRated) {
        max_hp_ = (max_hp_ * 125) / 100;
        if (boss == BossAct2Kind::KingBlue) {
            cockpit_shield_hp_ = 200;
        }
    }
    current_hp_ = max_hp_;
}

bool VjBossAiAct2Model::summon_another_joe_clones(uint32_t real_slot) noexcept {
    if (boss_ != BossAct2Kind::AnotherJoe || phase_ == BossAct2Phase::Defeated || real_slot >= kBossAct2CloneSlotCount) {
        return false;
    }
    active_clone_count_ = kBossAct2CloneSlotCount;
    real_clone_slot_    = real_slot;
    phase_              = BossAct2Phase::Attack;
    return true;
}

bool VjBossAiAct2Model::trigger_six_cannon_lock() noexcept {
    if (boss_ != BossAct2Kind::AnotherJoe || phase_ == BossAct2Phase::Defeated) {
        return false;
    }
    six_cannon_locked_ = true;
    phase_             = BossAct2Phase::Telegraph;
    return true;
}

bool VjBossAiAct2Model::trigger_fire_leo_magma_burst() noexcept {
    if (boss_ != BossAct2Kind::FireLeo || phase_ == BossAct2Phase::Defeated) {
        return false;
    }
    magma_burst_active_ = true;
    phase_              = BossAct2Phase::Attack;
    return true;
}

bool VjBossAiAct2Model::raise_king_blue_lightning_barrier() noexcept {
    if (boss_ != BossAct2Kind::KingBlue || phase_ == BossAct2Phase::Defeated) {
        return false;
    }
    lightning_barrier_up_ = true;
    cockpit_vulnerable_   = false;
    phase_                = BossAct2Phase::ArmorProtected;
    return true;
}

bool VjBossAiAct2Model::is_real_clone_slot(uint32_t slot) const noexcept {
    if (boss_ != BossAct2Kind::AnotherJoe || active_clone_count_ == 0u) {
        return false;
    }
    return slot == real_clone_slot_;
}

void VjBossAiAct2Model::enter_stun(uint32_t frames) noexcept {
    phase_            = BossAct2Phase::Stunned;
    stun_frames_left_ = (difficulty_ == BossAct2Difficulty::UltraVRated) ? ((frames * 75u) / 100u) : frames;
    if (stun_frames_left_ < 20u) {
        stun_frames_left_ = 20u;
    }
}

void VjBossAiAct2Model::check_phase_transitions() noexcept {
    if (current_hp_ <= 0) {
        current_hp_           = 0;
        phase_                = BossAct2Phase::Defeated;
        stun_frames_left_     = 0u;
        active_clone_count_   = 0u;
        six_cannon_locked_    = false;
        magma_burst_active_   = false;
        lightning_barrier_up_ = false;
        cockpit_vulnerable_   = false;
        return;
    }

    // Phase 1 -> Phase 2 escalation at <= 50% HP
    if (encounter_stage_ == 1u && current_hp_ <= (max_hp_ / 2)) {
        encounter_stage_ = 2u;
        if (boss_ == BossAct2Kind::KingBlue) {
            lightning_barrier_up_ = true;
            cockpit_shield_hp_    = (difficulty_ == BossAct2Difficulty::UltraVRated) ? 180 : 120;
            cockpit_vulnerable_   = false;
            phase_                = BossAct2Phase::ArmorProtected;
        } else if (boss_ == BossAct2Kind::FireLeo) {
            flame_rings_remaining_ = kBossAct2FireLeoMaxRings;
            phase_                 = BossAct2Phase::ArmorProtected;
        }
    }
}

BossAct2StateSnapshot VjBossAiAct2Model::step_frame(const BossAct2VfxInput& vfx) noexcept {
    ++total_frames_;
    if (phase_ == BossAct2Phase::Defeated) {
        return snapshot();
    }

    if (phase_ == BossAct2Phase::Stunned) {
        if (stun_frames_left_ > 0u) {
            --stun_frames_left_;
        }
        if (stun_frames_left_ == 0u) {
            if (boss_ == BossAct2Kind::FireLeo) {
                flame_rings_remaining_ = kBossAct2FireLeoMaxRings;
                phase_                 = BossAct2Phase::ArmorProtected;
            } else if (boss_ == BossAct2Kind::KingBlue && cockpit_shield_hp_ > 0) {
                phase_ = BossAct2Phase::ArmorProtected;
            } else {
                phase_ = BossAct2Phase::Idle;
            }
        }
        return snapshot();
    }

    if (boss_ == BossAct2Kind::AnotherJoe) {
        if (six_cannon_locked_ && vfx.slow_active && vfx.perfect_dodge) {
            six_cannon_locked_ = false;
            enter_stun(60u);
        }
    } else if (boss_ == BossAct2Kind::FireLeo) {
        // Peel 1 flame ring per Mach Speed or Slow perfect-dodge counter strike
        if (flame_rings_remaining_ > 0u &&
            ((vfx.mach_speed_active && vfx.attack_strike) || (vfx.slow_active && vfx.perfect_dodge))) {
            --flame_rings_remaining_;
            magma_burst_active_ = false;
            if (flame_rings_remaining_ == 0u) {
                enter_stun(90u);
            }
        }
    } else if (boss_ == BossAct2Kind::KingBlue) {
        // Slow + counter breaks homing lightning barrier so cockpit shield can be damaged
        if (lightning_barrier_up_ && vfx.slow_active && (vfx.perfect_dodge || vfx.attack_strike)) {
            lightning_barrier_up_ = false;
            if (cockpit_shield_hp_ <= 0) {
                cockpit_vulnerable_ = true;
                phase_              = BossAct2Phase::CockpitExposed;
            } else {
                phase_ = BossAct2Phase::Telegraph;
            }
        }
    }

    return snapshot();
}

int32_t VjBossAiAct2Model::apply_player_hit(int32_t base_damage, const BossAct2VfxInput& vfx) noexcept {
    last_damage_taken_ = 0;
    if (phase_ == BossAct2Phase::Defeated || base_damage <= 0) {
        return 0;
    }

    if (boss_ == BossAct2Kind::AnotherJoe && active_clone_count_ > 0u) {
        if (vfx.target_clone_slot != real_clone_slot_) {
            // Hit a decoy shadow clone -> zero boss HP damage, decoy dissipates
            if (active_clone_count_ > 1u) {
                --active_clone_count_;
            }
            return 0;
        }
        // Identified and struck the real Another Joe -> dispels all decoys and stuns
        active_clone_count_ = 0u;
        enter_stun(45u);
    }

    if (boss_ == BossAct2Kind::FireLeo && flame_rings_remaining_ > 0u) {
        // Flame armor blocks direct melee until all 5 rings are peeled
        return 0;
    }

    if (boss_ == BossAct2Kind::KingBlue) {
        if (lightning_barrier_up_) {
            return 0;
        }
        if (cockpit_shield_hp_ > 0) {
            const float shield_mult = vfx.zoom_active ? 1.5f : 1.0f;
            const int32_t sdmg      = static_cast<int32_t>(std::lround(static_cast<float>(base_damage) * shield_mult));
            cockpit_shield_hp_ -= sdmg;
            if (cockpit_shield_hp_ <= 0) {
                cockpit_shield_hp_  = 0;
                cockpit_vulnerable_ = true;
                phase_              = BossAct2Phase::CockpitExposed;
            }
            last_damage_taken_ = sdmg;
            return sdmg;
        }
    }

    float mult = 1.0f;
    if (phase_ == BossAct2Phase::Stunned || phase_ == BossAct2Phase::CockpitExposed) {
        mult *= 1.50f;
    }
    if (vfx.slow_active && vfx.zoom_active) {
        mult *= 1.65f;
    } else if (vfx.slow_active || vfx.zoom_active) {
        mult *= 1.25f;
    }

    const int32_t dealt = static_cast<int32_t>(std::lround(static_cast<float>(base_damage) * mult));
    current_hp_ -= (dealt < 1 ? 1 : dealt);
    last_damage_taken_ = (dealt < 1 ? 1 : dealt);
    check_phase_transitions();
    return last_damage_taken_;
}

BossAct2StateSnapshot VjBossAiAct2Model::snapshot() const noexcept {
    BossAct2StateSnapshot s{};
    s.boss                  = boss_;
    s.difficulty            = difficulty_;
    s.phase                 = phase_;
    s.encounter_stage       = encounter_stage_;
    s.current_hp            = current_hp_;
    s.max_hp                = max_hp_;
    s.active_clone_count    = active_clone_count_;
    s.real_clone_slot       = real_clone_slot_;
    s.six_cannon_locked     = six_cannon_locked_;
    s.flame_rings_remaining = flame_rings_remaining_;
    s.magma_burst_active    = magma_burst_active_;
    s.lightning_barrier_up  = lightning_barrier_up_;
    s.cockpit_shield_hp     = cockpit_shield_hp_;
    s.cockpit_vulnerable    = cockpit_vulnerable_;
    s.stun_frames_left      = stun_frames_left_;
    s.total_frames          = total_frames_;
    s.last_damage_taken     = last_damage_taken_;
    return s;
}

} // namespace vj::decompiled
