#include "vj_decomp_boss_ai_act1.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

float VjBossAiAct1Model::difficulty_aggression_scale(BossAct1Difficulty diff) noexcept {
    switch (diff) {
        case BossAct1Difficulty::Sweet:       return 0.70f;
        case BossAct1Difficulty::Kids:        return 0.85f;
        case BossAct1Difficulty::Adult:       return 1.00f;
        case BossAct1Difficulty::VRated:      return 1.30f;
        case BossAct1Difficulty::UltraVRated: return 1.65f;
        default:                              return 1.00f;
    }
}

float VjBossAiAct1Model::compute_vfx_damage_multiplier(
    BossAct1Phase phase,
    const BossAct1VfxInput& vfx
) noexcept {
    float mult = 1.0f;
    if (phase == BossAct1Phase::Stunned) {
        mult *= 1.50f;
    } else if (phase == BossAct1Phase::Vulnerable) {
        mult *= 1.20f;
    } else if (phase == BossAct1Phase::Attack) {
        mult *= 0.50f; // Armored during active attack frames
    }

    if (vfx.slow_active && vfx.zoom_active) {
        mult *= 1.75f; // Classic Slow+Zoom Red Hot One Hundred / heavy punish bonus
    } else if (vfx.slow_active) {
        mult *= 1.35f;
    } else if (vfx.zoom_active) {
        mult *= 1.30f;
    }
    return mult;
}

void VjBossAiAct1Model::init_encounter(BossAct1Kind boss, BossAct1Difficulty difficulty) noexcept {
    boss_       = boss;
    difficulty_ = difficulty;
    phase_      = BossAct1Phase::Idle;
    active_move_ = BossAct1Move::None;

    switch (boss) {
        case BossAct1Kind::CharlesIII:
            total_bars_ = 3u;
            hp_per_bar_ = 100;
            break;
        case BossAct1Kind::HulkDavidson:
            total_bars_ = 4u;
            hp_per_bar_ = 120;
            break;
        case BossAct1Kind::GranBruce:
            total_bars_ = 4u;
            hp_per_bar_ = 130;
            break;
    }

    if (difficulty == BossAct1Difficulty::UltraVRated) {
        ++total_bars_;
    } else if (difficulty == BossAct1Difficulty::Sweet) {
        hp_per_bar_ = (hp_per_bar_ * 80) / 100;
    }

    max_hp_            = static_cast<int32_t>(total_bars_) * hp_per_bar_;
    current_hp_        = max_hp_;
    remaining_bars_    = total_bars_;
    phase_frames_left_ = (difficulty == BossAct1Difficulty::UltraVRated) ? 10u : 20u;
    stun_frames_left_  = 0u;
    move_cycle_index_  = 0u;
    total_frames_      = 0ull;
    stuns_inflicted_   = 0u;
    last_damage_taken_ = 0;
}

BossAct1Move VjBossAiAct1Model::choose_next_move() const noexcept {
    switch (boss_) {
        case BossAct1Kind::CharlesIII:
            return ((move_cycle_index_ % 2u) == 0u)
                       ? BossAct1Move::CharlesBatDive
                       : BossAct1Move::CharlesCeilingHang;
        case BossAct1Kind::HulkDavidson: {
            const uint32_t m = move_cycle_index_ % 3u;
            if (m == 0u) return BossAct1Move::HulkAxeSweep;
            if (m == 1u) return BossAct1Move::HulkWallCharge;
            return BossAct1Move::HulkRocketBarrage;
        }
        case BossAct1Kind::GranBruce:
            return ((move_cycle_index_ % 2u) == 0u)
                       ? BossAct1Move::BruceUnderwaterDash
                       : BossAct1Move::BruceSeaMineDrop;
    }
    return BossAct1Move::None;
}

uint32_t VjBossAiAct1Model::telegraph_duration_for(BossAct1Move move) const noexcept {
    uint32_t base = 30u;
    switch (move) {
        case BossAct1Move::CharlesBatDive:      base = 24u; break;
        case BossAct1Move::CharlesCeilingHang:  base = 36u; break;
        case BossAct1Move::HulkAxeSweep:        base = 28u; break;
        case BossAct1Move::HulkWallCharge:      base = 32u; break;
        case BossAct1Move::HulkRocketBarrage:   base = 34u; break;
        case BossAct1Move::BruceUnderwaterDash: base = 26u; break;
        case BossAct1Move::BruceSeaMineDrop:    base = 36u; break;
        case BossAct1Move::None:
        default:                                base = 20u; break;
    }
    const float scale  = difficulty_aggression_scale(difficulty_);
    const uint32_t adj = static_cast<uint32_t>(std::lround(static_cast<float>(base) / scale));
    return (adj < 10u) ? 10u : adj;
}

uint32_t VjBossAiAct1Model::attack_duration_for(BossAct1Move move) const noexcept {
    switch (move) {
        case BossAct1Move::CharlesCeilingHang:
        case BossAct1Move::HulkRocketBarrage:
        case BossAct1Move::BruceSeaMineDrop:
            return 24u;
        default:
            return 18u;
    }
}

bool VjBossAiAct1Model::is_slow_counter_vulnerable(BossAct1Move move) const noexcept {
    return move == BossAct1Move::CharlesCeilingHang ||
           move == BossAct1Move::HulkRocketBarrage  ||
           move == BossAct1Move::HulkWallCharge     ||
           move == BossAct1Move::BruceSeaMineDrop;
}

void VjBossAiAct1Model::enter_stun(uint32_t base_stun_frames) noexcept {
    phase_ = BossAct1Phase::Stunned;
    const uint32_t scaled = (difficulty_ == BossAct1Difficulty::UltraVRated)
                                ? ((base_stun_frames * 70u) / 100u)
                                : base_stun_frames;
    stun_frames_left_  = (scaled < 30u) ? 30u : scaled;
    phase_frames_left_ = stun_frames_left_;
    ++stuns_inflicted_;
}

void VjBossAiAct1Model::recompute_bars() noexcept {
    if (current_hp_ <= 0) {
        current_hp_        = 0;
        remaining_bars_    = 0u;
        phase_             = BossAct1Phase::Defeated;
        phase_frames_left_ = 0u;
        stun_frames_left_  = 0u;
        return;
    }
    remaining_bars_ = static_cast<uint32_t>((current_hp_ + hp_per_bar_ - 1) / hp_per_bar_);
}

bool VjBossAiAct1Model::trigger_move_telegraph(BossAct1Move move) noexcept {
    if (phase_ == BossAct1Phase::Defeated || move == BossAct1Move::None) {
        return false;
    }
    active_move_       = move;
    phase_             = BossAct1Phase::Telegraph;
    phase_frames_left_ = telegraph_duration_for(move);
    stun_frames_left_  = 0u;
    return true;
}

BossAct1StateSnapshot VjBossAiAct1Model::step_frame(const BossAct1VfxInput& vfx) noexcept {
    ++total_frames_;
    if (phase_ == BossAct1Phase::Defeated) {
        return snapshot();
    }

    // Slow counter mechanics during active signature moves
    if (phase_ == BossAct1Phase::Attack &&
        vfx.slow_active &&
        vfx.counter_strike &&
        is_slow_counter_vulnerable(active_move_)) {
        // Charles III stalactite drop / Hulk rocket deflect or wall-stun / Gran Bruce sea-mine shockwave
        enter_stun(90u);
        return snapshot();
    }

    if (phase_frames_left_ > 0u) {
        --phase_frames_left_;
        if (phase_ == BossAct1Phase::Stunned && stun_frames_left_ > 0u) {
            --stun_frames_left_;
        }
    }

    if (phase_frames_left_ == 0u) {
        switch (phase_) {
            case BossAct1Phase::Idle:
                active_move_       = choose_next_move();
                ++move_cycle_index_;
                phase_             = BossAct1Phase::Telegraph;
                phase_frames_left_ = telegraph_duration_for(active_move_);
                break;
            case BossAct1Phase::Telegraph:
                phase_             = BossAct1Phase::Attack;
                phase_frames_left_ = attack_duration_for(active_move_);
                break;
            case BossAct1Phase::Attack:
                if (active_move_ == BossAct1Move::HulkWallCharge) {
                    // Hulk Davidson slams into arena wall and becomes briefly stunned
                    enter_stun(60u);
                } else {
                    phase_             = BossAct1Phase::Vulnerable;
                    phase_frames_left_ = (difficulty_ == BossAct1Difficulty::UltraVRated) ? 14u : 28u;
                }
                break;
            case BossAct1Phase::Vulnerable:
            case BossAct1Phase::Stunned:
                phase_             = BossAct1Phase::Idle;
                active_move_       = BossAct1Move::None;
                stun_frames_left_  = 0u;
                phase_frames_left_ = (difficulty_ == BossAct1Difficulty::UltraVRated) ? 8u : 18u;
                break;
            case BossAct1Phase::Defeated:
                break;
        }
    }

    return snapshot();
}

int32_t VjBossAiAct1Model::apply_player_hit(int32_t base_damage, const BossAct1VfxInput& vfx) noexcept {
    if (phase_ == BossAct1Phase::Defeated || base_damage <= 0) {
        last_damage_taken_ = 0;
        return 0;
    }

    const float mult   = compute_vfx_damage_multiplier(phase_, vfx);
    const int32_t dmg  = static_cast<int32_t>(std::lround(static_cast<float>(base_damage) * mult));
    const int32_t dealt = (dmg < 1) ? 1 : dmg;

    current_hp_ -= dealt;
    last_damage_taken_ = dealt;
    recompute_bars();
    return dealt;
}

BossAct1StateSnapshot VjBossAiAct1Model::snapshot() const noexcept {
    BossAct1StateSnapshot s{};
    s.boss              = boss_;
    s.difficulty        = difficulty_;
    s.phase             = phase_;
    s.active_move       = active_move_;
    s.total_bars        = total_bars_;
    s.hp_per_bar        = hp_per_bar_;
    s.current_hp        = current_hp_;
    s.max_hp            = max_hp_;
    s.remaining_bars    = remaining_bars_;
    s.phase_frames_left = phase_frames_left_;
    s.stun_frames_left  = stun_frames_left_;
    s.aggression_scale  = difficulty_aggression_scale(difficulty_);
    s.skull_hint_shown  = (difficulty_ != BossAct1Difficulty::UltraVRated);
    s.total_frames      = total_frames_;
    s.stuns_inflicted   = stuns_inflicted_;
    s.last_damage_taken = last_damage_taken_;
    return s;
}

} // namespace vj::decompiled
