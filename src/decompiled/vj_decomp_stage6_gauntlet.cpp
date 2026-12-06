#include "vj_decomp_stage6_gauntlet.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompStage6Gauntlet::reset() noexcept {
    frame_index_             = 0ull;
    phase_                   = Stage6Phase::NotStarted;
    active_index_            = 0u;
    bosses_defeated_         = 0u;
    player_hp_               = 100.0f;
    vfx_gauge_               = 100.0f;
    v_points_                = 0u;
    cheeseburgers_collected_ = 0u;
    v_films_collected_       = 0u;
    cheeseburger_available_  = false;
    v_film_available_        = false;
    dark_alastor_enabled_    = false;
    dark_alastor_triggered_  = false;
    dark_alastor_defeated_   = false;

    const std::array<float, 6u> max_hps{300.0f, 350.0f, 400.0f, 450.0f, 500.0f, 400.0f};
    for (uint8_t i = 0u; i < 6u; ++i) {
        roster_[i].slot     = static_cast<Stage6BossSlot>(i);
        roster_[i].hp       = max_hps[i];
        roster_[i].max_hp   = max_hps[i];
        roster_[i].defeated = false;
    }
}

bool VjDecompStage6Gauntlet::start_gauntlet(bool enable_dark_alastor_bonus) noexcept {
    reset();
    dark_alastor_enabled_ = enable_dark_alastor_bonus;
    phase_                = Stage6Phase::BossActive;
    active_index_         = 0u;
    return true;
}

void VjDecompStage6Gauntlet::apply_player_damage(float dmg) noexcept {
    if (dmg > 0.0f) {
        player_hp_ = std::max<float>(1.0f, player_hp_ - dmg);
    }
}

Stage6StepSnapshot VjDecompStage6Gauntlet::step_frame(const Stage6FrameInput& input) noexcept {
    if (phase_ == Stage6Phase::NotStarted || phase_ == Stage6Phase::GauntletCleared) {
        return snapshot();
    }
    frame_index_ += 1ull;

    switch (phase_) {
        case Stage6Phase::BossActive:
            step_boss_fight(input, false);
            break;
        case Stage6Phase::InterRoundRecovery:
            step_inter_round_recovery(input);
            break;
        case Stage6Phase::DarkAlastorBonus:
            step_boss_fight(input, true);
            break;
        case Stage6Phase::NotStarted:
        case Stage6Phase::GauntletCleared:
        default:
            break;
    }

    return snapshot();
}

Stage6StepSnapshot VjDecompStage6Gauntlet::snapshot() const noexcept {
    Stage6StepSnapshot s{};
    s.frame_index             = frame_index_;
    s.phase                   = phase_;
    s.active_boss             = static_cast<Stage6BossSlot>(active_index_);
    s.bosses_defeated         = bosses_defeated_;
    s.player_hp               = player_hp_;
    s.vfx_gauge               = vfx_gauge_;
    s.v_points                = v_points_;
    s.cheeseburgers_collected = cheeseburgers_collected_;
    s.v_films_collected       = v_films_collected_;
    s.cheeseburger_available  = cheeseburger_available_;
    s.v_film_available        = v_film_available_;
    s.dark_alastor_triggered  = dark_alastor_triggered_;
    s.dark_alastor_defeated   = dark_alastor_defeated_;
    s.roster                  = roster_;
    return s;
}

std::string_view VjDecompStage6Gauntlet::boss_slot_to_string(Stage6BossSlot slot) noexcept {
    switch (slot) {
        case Stage6BossSlot::CharlesIII:   return "CharlesIII";
        case Stage6BossSlot::HulkDavidson: return "HulkDavidson";
        case Stage6BossSlot::GranBruce:    return "GranBruce";
        case Stage6BossSlot::AnotherJoe:   return "AnotherJoe";
        case Stage6BossSlot::FireLeo:      return "FireLeo";
        case Stage6BossSlot::DarkAlastor:  return "DarkAlastor";
        default:                           return "Unknown";
    }
}

std::string_view VjDecompStage6Gauntlet::phase_to_string(Stage6Phase phase) noexcept {
    switch (phase) {
        case Stage6Phase::NotStarted:         return "NotStarted";
        case Stage6Phase::BossActive:         return "BossActive";
        case Stage6Phase::InterRoundRecovery: return "InterRoundRecovery";
        case Stage6Phase::DarkAlastorBonus:   return "DarkAlastorBonus";
        case Stage6Phase::GauntletCleared:    return "GauntletCleared";
        default:                              return "Unknown";
    }
}

void VjDecompStage6Gauntlet::step_boss_fight(const Stage6FrameInput& input, bool is_bonus) noexcept {
    auto& boss = roster_[active_index_];

    if (input.slow_active || input.mach_speed_active || input.zoom_active) {
        vfx_gauge_ = std::max<float>(0.0f, vfx_gauge_ - 5.0f);
    } else {
        vfx_gauge_ = std::min<float>(100.0f, vfx_gauge_ + 4.0f);
    }

    if (input.strike_pressed) {
        const bool vfx_ok = (vfx_gauge_ > 0.0f);
        const float dmg = (vfx_ok && input.slow_active && input.zoom_active) ? 200.0f
                        : (vfx_ok && (input.slow_active || input.mach_speed_active)) ? 125.0f
                        : 60.0f;
        boss.hp = std::max<float>(0.0f, boss.hp - dmg);
        v_points_ += 250u;
    }

    if (boss.hp <= 0.0f) {
        boss.defeated = true;
        bosses_defeated_ += 1u;
        v_points_ += 1000u;

        if (is_bonus) {
            dark_alastor_defeated_ = true;
            v_points_ += 1500u;
            phase_ = Stage6Phase::GauntletCleared;
            return;
        }

        if (active_index_ + 1u < kMainGauntletCount) {
            cheeseburger_available_ = true;
            v_film_available_       = true;
            phase_                  = Stage6Phase::InterRoundRecovery;
        } else if (dark_alastor_enabled_) {
            cheeseburger_available_ = true;
            v_film_available_       = true;
            dark_alastor_triggered_ = true;
            phase_                  = Stage6Phase::InterRoundRecovery;
        } else {
            phase_ = Stage6Phase::GauntletCleared;
        }
    }
}

void VjDecompStage6Gauntlet::step_inter_round_recovery(const Stage6FrameInput& input) noexcept {
    if (input.collect_cheeseburger && cheeseburger_available_) {
        cheeseburger_available_  = false;
        player_hp_               = std::min<float>(100.0f, player_hp_ + 35.0f);
        cheeseburgers_collected_ += 1u;
    }
    if (input.collect_v_film && v_film_available_) {
        v_film_available_  = false;
        vfx_gauge_         = 100.0f;
        v_points_          += 500u;
        v_films_collected_ += 1u;
    }

    if (input.proceed_next_round) {
        cheeseburger_available_ = false;
        v_film_available_       = false;
        active_index_ += 1u;
        if (active_index_ < kMainGauntletCount) {
            phase_ = Stage6Phase::BossActive;
        } else {
            phase_ = Stage6Phase::DarkAlastorBonus;
        }
    }
}

} // namespace vj::decompiled
