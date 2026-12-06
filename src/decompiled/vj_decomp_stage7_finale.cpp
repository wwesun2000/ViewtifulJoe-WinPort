#include "vj_decomp_stage7_finale.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompStage7Finale::reset() noexcept {
    frame_index_  = 0ull;
    beat_         = Stage7Beat::NotStarted;
    difficulty_   = Stage7Difficulty::Adult;
    v_points_     = 0u;
    damage_taken_ = 0u;
    elevator_     = {};
    omni_six_     = {};
    king_blue_    = {};
    unlocks_      = {};
}

bool VjDecompStage7Finale::start_finale(
    Stage7Difficulty difficulty,
    uint32_t existing_unlock_flags
) noexcept {
    reset();
    difficulty_ = difficulty;
    unlocks_.difficulty_unlock_flags = existing_unlock_flags;
    unlocks_.v_rated_unlocked        = (existing_unlock_flags & kStage7UnlockVRatedBit) != 0u;
    unlocks_.ultra_v_rated_unlocked  = (existing_unlock_flags & kStage7UnlockUltraVRatedBit) != 0u;
    beat_ = Stage7Beat::OrbitalSpaceElevator;
    return true;
}

Stage7StepSnapshot VjDecompStage7Finale::step_frame(const Stage7FrameInput& input) noexcept {
    if (beat_ == Stage7Beat::NotStarted || beat_ == Stage7Beat::CampaignEnding) {
        return snapshot();
    }
    frame_index_ += 1ull;

    switch (beat_) {
        case Stage7Beat::OrbitalSpaceElevator: step_orbital_elevator(input); break;
        case Stage7Beat::OmniSixSpaceMech:     step_omni_six(input); break;
        case Stage7Beat::KingBlueFinale:       step_king_blue(input); break;
        case Stage7Beat::NotStarted:
        case Stage7Beat::CampaignEnding:
        default: break;
    }

    return snapshot();
}

void VjDecompStage7Finale::trigger_omni_six_barrage() noexcept {
    if (beat_ == Stage7Beat::OmniSixSpaceMech && !omni_six_.defeated) {
        omni_six_.barrage_active = true;
    }
}

void VjDecompStage7Finale::trigger_king_blue_lightning() noexcept {
    if (beat_ == Stage7Beat::KingBlueFinale && !king_blue_.defeated) {
        king_blue_.lightning_bolt_active = true;
    }
}

Stage7StepSnapshot VjDecompStage7Finale::snapshot() const noexcept {
    Stage7StepSnapshot s{};
    s.frame_index  = frame_index_;
    s.beat         = beat_;
    s.difficulty   = difficulty_;
    s.v_points     = v_points_;
    s.damage_taken = damage_taken_;
    s.elevator     = elevator_;
    s.omni_six     = omni_six_;
    s.king_blue    = king_blue_;
    s.unlocks      = unlocks_;
    return s;
}

std::string_view VjDecompStage7Finale::beat_to_string(Stage7Beat beat) noexcept {
    switch (beat) {
        case Stage7Beat::NotStarted:           return "NotStarted";
        case Stage7Beat::OrbitalSpaceElevator: return "OrbitalSpaceElevator";
        case Stage7Beat::OmniSixSpaceMech:     return "OmniSixSpaceMech";
        case Stage7Beat::KingBlueFinale:       return "KingBlueFinale";
        case Stage7Beat::CampaignEnding:       return "CampaignEnding";
        default:                               return "Unknown";
    }
}

void VjDecompStage7Finale::step_orbital_elevator(const Stage7FrameInput& input) noexcept {
    const float climb = input.mach_speed_active ? 35.0f : 20.0f;
    elevator_.altitude_km = std::min<float>(100.0f, elevator_.altitude_km + climb);
    if (input.strike_pressed) {
        v_points_ += 150u;
    }
    if (elevator_.altitude_km >= 100.0f) {
        elevator_.orbit_reached = true;
        v_points_ += 500u;
        beat_ = Stage7Beat::OmniSixSpaceMech;
        omni_six_.engaged = true;
    }
}

void VjDecompStage7Finale::step_omni_six(const Stage7FrameInput& input) noexcept {
    omni_six_.engaged = true;
    if (input.transform_six_majin && !omni_six_.six_majin_active) {
        omni_six_.six_majin_active = true;
        v_points_ += 600u;
    }

    if (omni_six_.barrage_active) {
        omni_six_.barrage_active = false;
        if (input.slow_active && input.strike_pressed) {
            omni_six_.barrages_countered += 1u;
            const float counter_dmg = omni_six_.six_majin_active ? 220.0f : 120.0f;
            omni_six_.hp = std::max<float>(0.0f, omni_six_.hp - counter_dmg);
            v_points_ += 600u;
        } else if (!input.dodge_pressed) {
            damage_taken_ += 20u;
        }
    } else if (input.strike_pressed) {
        const float base = omni_six_.six_majin_active ? 150.0f : 75.0f;
        const float dmg = input.zoom_active ? (base + 50.0f) : base;
        omni_six_.hp = std::max<float>(0.0f, omni_six_.hp - dmg);
        v_points_ += 250u;
    }

    if (omni_six_.hp <= 0.0f) {
        omni_six_.defeated = true;
        v_points_ += 1500u;
        beat_ = Stage7Beat::KingBlueFinale;
        king_blue_.engaged = true;
    }
}

void VjDecompStage7Finale::step_king_blue(const Stage7FrameInput& input) noexcept {
    king_blue_.engaged = true;

    if (king_blue_.lightning_bolt_active) {
        king_blue_.lightning_bolt_active = false;
        if (input.dodge_pressed || input.slow_active) {
            v_points_ += 250u;
        } else {
            damage_taken_ += 25u;
        }
    }

    if (king_blue_.lightning_shield_active) {
        if ((input.slow_active && input.zoom_active && input.strike_pressed) ||
            (input.mach_speed_active && input.strike_pressed)) {
            king_blue_.lightning_shield_active = false;
            king_blue_.shield_breaks += 1u;
            king_blue_.hp = std::max<float>(0.0f, king_blue_.hp - 100.0f);
            v_points_ += 500u;
        } else if (input.strike_pressed) {
            damage_taken_ += 15u; // Shock recoil
        }
    } else if (input.strike_pressed) {
        const float dmg = (input.slow_active && input.zoom_active) ? 250.0f
                        : (input.slow_active ? 175.0f : 90.0f);
        king_blue_.hp = std::max<float>(0.0f, king_blue_.hp - dmg);
        v_points_ += 400u;
        if (king_blue_.hp > 0.0f && king_blue_.hp <= 375.0f && king_blue_.shield_breaks == 1u) {
            king_blue_.lightning_shield_active = true;
        }
    }

    if (king_blue_.hp <= 0.0f) {
        king_blue_.defeated = true;
        v_points_ += 3000u;
        beat_ = Stage7Beat::CampaignEnding;
        propagate_post_campaign_unlocks();
    }
}

void VjDecompStage7Finale::propagate_post_campaign_unlocks() noexcept {
    switch (difficulty_) {
        case Stage7Difficulty::Adult:
            unlocks_.difficulty_unlock_flags |= kStage7UnlockVRatedBit;
            unlocks_.v_rated_unlocked        = true;
            unlocks_.silvia_unlocked         = true;
            break;
        case Stage7Difficulty::VRated:
            unlocks_.difficulty_unlock_flags |= (kStage7UnlockVRatedBit | kStage7UnlockUltraVRatedBit);
            unlocks_.v_rated_unlocked        = true;
            unlocks_.ultra_v_rated_unlocked  = true;
            unlocks_.silvia_unlocked         = true;
            unlocks_.alastor_unlocked        = true;
            break;
        case Stage7Difficulty::UltraVRated:
            unlocks_.difficulty_unlock_flags |= (kStage7UnlockVRatedBit | kStage7UnlockUltraVRatedBit);
            unlocks_.v_rated_unlocked        = true;
            unlocks_.ultra_v_rated_unlocked  = true;
            unlocks_.silvia_unlocked         = true;
            unlocks_.alastor_unlocked        = true;
            unlocks_.super_joe_unlocked      = true;
            break;
        case Stage7Difficulty::Sweet:
        case Stage7Difficulty::Kids:
        default:
            break;
    }
}

} // namespace vj::decompiled
