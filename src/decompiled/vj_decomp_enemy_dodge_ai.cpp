#include "vj_decomp_enemy_dodge_ai.hpp"

#include <cmath>

namespace vj::decompiled {

void VjDecompEnemyDodgeAi::reset(EnemyDodgeDifficulty difficulty) {
    difficulty_           = difficulty;
    units_.clear();
    dodge_counters_total_ = 0u;
    bowling_chains_total_ = 0u;
    total_v_point_bonus_  = 0u;
}

void VjDecompEnemyDodgeAi::set_difficulty(EnemyDodgeDifficulty difficulty) noexcept {
    difficulty_ = difficulty;
    const bool show = skulls_visible_for_difficulty(difficulty_);
    for (auto& u : units_) {
        if (u.state == EnemyDodgeState::Telegraph) {
            u.skull_cue_visible = show;
        }
    }
}

int32_t VjDecompEnemyDodgeAi::base_hp_for_archetype(EnemyDodgeArchetype arch, EnemyDodgeDifficulty diff) noexcept {
    int32_t hp = 60;
    switch (arch) {
        case EnemyDodgeArchetype::Bianky:   hp = 60;  break;
        case EnemyDodgeArchetype::Joker:    hp = 85;  break;
        case EnemyDodgeArchetype::Rosky:    hp = 120; break;
        case EnemyDodgeArchetype::Cromarty: hp = 160; break;
        case EnemyDodgeArchetype::Gelhart:  hp = 95;  break;
    }
    if (diff == EnemyDodgeDifficulty::UltraVRated) {
        hp = (hp * 135) / 100;
    } else if (diff == EnemyDodgeDifficulty::Sweet) {
        hp = (hp * 75) / 100;
    }
    return hp;
}

EnemyDodgeUnit* VjDecompEnemyDodgeAi::find_unit_mut(uint32_t unit_id) noexcept {
    for (auto& u : units_) {
        if (u.unit_id == unit_id) {
            return &u;
        }
    }
    return nullptr;
}

const EnemyDodgeUnit* VjDecompEnemyDodgeAi::find_unit(uint32_t unit_id) const noexcept {
    for (const auto& u : units_) {
        if (u.unit_id == unit_id) {
            return &u;
        }
    }
    return nullptr;
}

bool VjDecompEnemyDodgeAi::spawn_enemy(uint32_t unit_id, EnemyDodgeArchetype archetype, float pos_x) {
    if (unit_id == 0u || find_unit_mut(unit_id) != nullptr) {
        return false;
    }
    EnemyDodgeUnit u{};
    u.unit_id   = unit_id;
    u.archetype = archetype;
    u.state     = EnemyDodgeState::Idle;
    u.max_hp    = base_hp_for_archetype(archetype, difficulty_);
    u.hp        = u.max_hp;
    u.pos_x     = pos_x;
    u.shielded  = (archetype == EnemyDodgeArchetype::Rosky);
    units_.push_back(u);
    return true;
}

bool VjDecompEnemyDodgeAi::start_attack_telegraph(
    uint32_t unit_id,
    EnemyDodgeHeight height,
    uint32_t telegraph_frames
) {
    EnemyDodgeUnit* u = find_unit_mut(unit_id);
    if (u == nullptr || u->state == EnemyDodgeState::Defeated || height == EnemyDodgeHeight::None) {
        return false;
    }
    u->state             = EnemyDodgeState::Telegraph;
    u->attack_height     = height;
    u->skull_cue_visible = skulls_visible_for_difficulty(difficulty_);
    u->state_frames_left = (telegraph_frames == 0u) ? 18u : telegraph_frames;
    return true;
}

bool VjDecompEnemyDodgeAi::try_dodge_counter(
    uint32_t unit_id,
    EnemyDodgeHeight player_dodge,
    bool slow_active
) noexcept {
    EnemyDodgeUnit* u = find_unit_mut(unit_id);
    if (u == nullptr || u->state != EnemyDodgeState::Telegraph || player_dodge == EnemyDodgeHeight::None) {
        return false;
    }
    if (player_dodge != u->attack_height) {
        return false;
    }

    // Matching high/low dodge triggers Dizzy stun window (extended under VFX Slow)
    u->state             = EnemyDodgeState::Dizzy;
    u->skull_cue_visible = false;
    u->shielded          = false; // Dodge counter strips Rosky guard
    const uint32_t base_dizzy = slow_active ? 120u : 75u;
    u->dizzy_frames_left = (difficulty_ == EnemyDodgeDifficulty::UltraVRated) ? ((base_dizzy * 75u) / 100u) : base_dizzy;
    u->state_frames_left = u->dizzy_frames_left;
    ++dodge_counters_total_;
    return true;
}

EnemyDodgeBowlingResult VjDecompEnemyDodgeAi::launch_knockback_bowling(
    uint32_t unit_id,
    float launch_vel_x,
    int32_t impact_damage,
    bool slow_active
) {
    EnemyDodgeBowlingResult res{};
    res.launcher_unit_id = unit_id;

    EnemyDodgeUnit* launcher = find_unit_mut(unit_id);
    if (launcher == nullptr || launcher->state == EnemyDodgeState::Defeated || std::fabs(launch_vel_x) < 0.1f) {
        return res;
    }

    launcher->state             = EnemyDodgeState::KnockedFly;
    launcher->vel_x             = launch_vel_x;
    launcher->state_frames_left = 18u;
    launcher->skull_cue_visible = false;

    const float start_x   = launcher->pos_x;
    const float travel_dx = launch_vel_x * 18.0f;
    const float end_x     = start_x + travel_dx;
    const float lo_x      = (start_x < end_x) ? start_x : end_x;
    const float hi_x      = (start_x < end_x) ? end_x : start_x;
    const int32_t dmg     = slow_active ? ((impact_damage * 150) / 100) : impact_damage;

    for (auto& other : units_) {
        if (other.unit_id == unit_id || other.state == EnemyDodgeState::Defeated) {
            continue;
        }
        if (other.pos_x >= lo_x && other.pos_x <= hi_x) {
            ++res.chain_hits;
            other.hp -= (dmg < 1 ? 1 : dmg);
            other.shielded          = false;
            other.skull_cue_visible = false;
            if (other.hp <= 0) {
                other.hp    = 0;
                other.state = EnemyDodgeState::Defeated;
                ++res.enemies_defeated;
            } else {
                other.state             = EnemyDodgeState::Dizzy;
                other.dizzy_frames_left = slow_active ? 90u : 50u;
                other.state_frames_left = other.dizzy_frames_left;
                ++res.enemies_dizzied;
            }
        }
    }

    launcher->pos_x = end_x;
    if (res.chain_hits > 0u) {
        // Exponential Viewtiful bowling combo bonus: 50 * 2^(chain_hits - 1)
        const uint32_t mult = (res.chain_hits >= 6u) ? 32u : (uint32_t{1u} << (res.chain_hits - 1u));
        res.v_point_bonus = 50u * mult * (slow_active ? 2u : 1u);
        ++bowling_chains_total_;
        total_v_point_bonus_ += res.v_point_bonus;
    }
    return res;
}

void VjDecompEnemyDodgeAi::step_frame(const EnemyDodgePlayerAction& player_act) {
    if (player_act.target_unit_id != 0u && player_act.dodge_input != EnemyDodgeHeight::None) {
        (void)try_dodge_counter(player_act.target_unit_id, player_act.dodge_input, player_act.slow_active);
    }
    if (player_act.heavy_launch_hit && player_act.target_unit_id != 0u) {
        (void)launch_knockback_bowling(player_act.target_unit_id, player_act.launch_vel_x, 35, player_act.slow_active);
    }

    for (auto& u : units_) {
        if (u.state == EnemyDodgeState::Defeated || u.state == EnemyDodgeState::Idle) {
            continue;
        }
        if (u.state_frames_left > 0u) {
            --u.state_frames_left;
            if (u.state == EnemyDodgeState::Dizzy && u.dizzy_frames_left > 0u) {
                --u.dizzy_frames_left;
            }
        }
        if (u.state_frames_left == 0u) {
            if (u.state == EnemyDodgeState::Telegraph) {
                u.state             = EnemyDodgeState::Attacking;
                u.skull_cue_visible = false;
                u.state_frames_left = 12u;
            } else {
                u.state             = EnemyDodgeState::Idle;
                u.attack_height     = EnemyDodgeHeight::None;
                u.vel_x             = 0.0f;
                u.dizzy_frames_left = 0u;
            }
        }
    }
}

EnemyDodgeSquadStats VjDecompEnemyDodgeAi::stats() const noexcept {
    EnemyDodgeSquadStats s{};
    s.total_units          = units_.size();
    s.dodge_counters_total = dodge_counters_total_;
    s.bowling_chains_total = bowling_chains_total_;
    s.total_v_point_bonus  = total_v_point_bonus_;
    s.skulls_suppressed    = !skulls_visible_for_difficulty(difficulty_);
    for (const auto& u : units_) {
        if (u.state != EnemyDodgeState::Defeated) {
            ++s.alive_units;
        }
        if (u.state == EnemyDodgeState::Dizzy) {
            ++s.dizzy_units;
        }
    }
    return s;
}

} // namespace vj::decompiled
