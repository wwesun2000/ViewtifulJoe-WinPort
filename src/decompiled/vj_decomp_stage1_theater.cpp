#include "vj_decomp_stage1_theater.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

void VjDecompStage1Theater::reset() noexcept {
    frame_index_    = 0ull;
    theater_frames_ = 0u;
    beat_           = Stage1Beat::NotStarted;
    v_points_       = 0u;
    damage_taken_   = 0u;
    tutorial_gate_  = {};
    six_machine_    = {};
    chopper_        = {};
    rating_         = {};
}

bool VjDecompStage1Theater::start_episode() noexcept {
    reset();
    beat_ = Stage1Beat::MovieTheaterEntry;
    return true;
}

Stage1StepSnapshot VjDecompStage1Theater::step_frame(const Stage1FrameInput& input) noexcept {
    if (beat_ == Stage1Beat::NotStarted || beat_ == Stage1Beat::EpisodeCleared) {
        return snapshot();
    }

    frame_index_ += 1ull;

    switch (beat_) {
        case Stage1Beat::MovieTheaterEntry:
            step_movie_theater_entry(input);
            break;
        case Stage1Beat::CaptainBlueTutorialGate:
            step_captain_blue_gate(input);
            break;
        case Stage1Beat::CitySixMachineTunnel:
            step_six_machine_tunnel(input);
            break;
        case Stage1Beat::ChopperBossEncounter:
            step_chopper_boss(input);
            break;
        case Stage1Beat::NotStarted:
        case Stage1Beat::EpisodeCleared:
        default:
            break;
    }

    return snapshot();
}

void VjDecompStage1Theater::trigger_chopper_missile_volley() noexcept {
    if (beat_ == Stage1Beat::ChopperBossEncounter && !chopper_.defeated) {
        chopper_.missile_volley_active = true;
    }
}

Stage1StepSnapshot VjDecompStage1Theater::snapshot() const noexcept {
    Stage1StepSnapshot snap{};
    snap.frame_index   = frame_index_;
    snap.beat          = beat_;
    snap.v_points      = v_points_;
    snap.damage_taken  = damage_taken_;
    snap.tutorial_gate = tutorial_gate_;
    snap.six_machine   = six_machine_;
    snap.chopper       = chopper_;
    snap.rating        = rating_;
    return snap;
}

std::string_view VjDecompStage1Theater::beat_to_string(Stage1Beat beat) noexcept {
    switch (beat) {
        case Stage1Beat::NotStarted:              return "NotStarted";
        case Stage1Beat::MovieTheaterEntry:       return "MovieTheaterEntry";
        case Stage1Beat::CaptainBlueTutorialGate: return "CaptainBlueTutorialGate";
        case Stage1Beat::CitySixMachineTunnel:    return "CitySixMachineTunnel";
        case Stage1Beat::ChopperBossEncounter:    return "ChopperBossEncounter";
        case Stage1Beat::EpisodeCleared:          return "EpisodeCleared";
        default:                                  return "Unknown";
    }
}

std::string_view VjDecompStage1Theater::grade_to_string(Stage1ClearGrade grade) noexcept {
    switch (grade) {
        case Stage1ClearGrade::D:        return "D";
        case Stage1ClearGrade::C:        return "C";
        case Stage1ClearGrade::B:        return "B";
        case Stage1ClearGrade::A:        return "A";
        case Stage1ClearGrade::V:        return "V";
        case Stage1ClearGrade::RainbowV: return "RainbowV";
        default:                         return "D";
    }
}

void VjDecompStage1Theater::step_movie_theater_entry(const Stage1FrameInput& input) noexcept {
    theater_frames_ += 1u;
    if (input.strike_pressed || theater_frames_ >= 5u) {
        v_points_ += 300u;
        beat_ = Stage1Beat::CaptainBlueTutorialGate;
        tutorial_gate_.captain_blue_prompted = true;
    }
}

void VjDecompStage1Theater::step_captain_blue_gate(const Stage1FrameInput& input) noexcept {
    tutorial_gate_.captain_blue_prompted = true;
    if (input.slow_active) {
        tutorial_gate_.slow_hold_frames += 1u;
        if (input.strike_pressed) {
            tutorial_gate_.slow_strikes_landed += 1u;
            v_points_ += 250u;
        }
    }
    if (tutorial_gate_.slow_hold_frames >= kTutorialSlowFramesReq &&
        tutorial_gate_.slow_strikes_landed >= kTutorialStrikesReq) {
        tutorial_gate_.gate_unlocked = true;
        v_points_ += 500u;
        beat_ = Stage1Beat::CitySixMachineTunnel;
        six_machine_.launched = true;
    }
}

void VjDecompStage1Theater::step_six_machine_tunnel(const Stage1FrameInput& input) noexcept {
    six_machine_.launched = true;
    const float clamped_dy = std::clamp<float>(input.move_y, -1.0f, 1.0f);
    six_machine_.altitude = std::clamp<float>(six_machine_.altitude + clamped_dy * 2.5f, -10.0f, 10.0f);

    const float speed = input.mach_speed_active ? 160.0f : (input.slow_active ? 50.0f : 100.0f);
    six_machine_.tunnel_distance += speed;

    if (input.fire_cannon || input.fire_missile) {
        six_machine_.obstacles_cleared += 1u;
        v_points_ += input.fire_missile ? 200u : 120u;
        if (input.fire_missile) {
            six_machine_.missiles_fired += 1u;
        }
    } else if (!input.dodge_pressed && std::fabs(six_machine_.altitude) < 1.0f) {
        six_machine_.tunnel_hits_taken += 1u;
        damage_taken_ += 10u;
    }

    if (six_machine_.tunnel_distance >= kTunnelTargetDistance) {
        six_machine_.tunnel_distance = kTunnelTargetDistance;
        six_machine_.tunnel_completed = true;
        v_points_ += 800u;
        beat_ = Stage1Beat::ChopperBossEncounter;
        chopper_.engaged = true;
    }
}

void VjDecompStage1Theater::step_chopper_boss(const Stage1FrameInput& input) noexcept {
    chopper_.engaged = true;

    // Slow drops Giant Helicopter rotor lift altitude to expose chassis
    if (input.slow_active) {
        chopper_.rotor_altitude = std::max<float>(10.0f, chopper_.rotor_altitude - 25.0f);
    } else {
        chopper_.rotor_altitude = std::min<float>(100.0f, chopper_.rotor_altitude + 15.0f);
    }
    chopper_.exposed_for_counter = (chopper_.rotor_altitude <= kChopperExposedCeiling);

    if (chopper_.missile_volley_active) {
        if (input.slow_active && input.strike_pressed) {
            // Deflect missile back into Giant Helicopter!
            chopper_.missile_volley_active = false;
            chopper_.slow_counters_landed += 1u;
            const float counter_dmg = input.zoom_active ? 140.0f : 100.0f;
            chopper_.hp = std::max<float>(0.0f, chopper_.hp - counter_dmg);
            v_points_ += 600u;
        } else if (input.dodge_pressed) {
            chopper_.missile_volley_active = false;
            v_points_ += 100u;
        } else {
            chopper_.missile_volley_active = false;
            damage_taken_ += 20u;
        }
    } else if (input.strike_pressed && chopper_.exposed_for_counter) {
        const float dmg = input.slow_active ? (input.zoom_active ? 80.0f : 60.0f) : 25.0f;
        chopper_.hp = std::max<float>(0.0f, chopper_.hp - dmg);
        v_points_ += input.slow_active ? 250u : 100u;
        if (input.slow_active) {
            chopper_.slow_counters_landed += 1u;
        }
    }

    if (chopper_.hp <= 200.0f && chopper_.phases_cleared == 0u) {
        chopper_.phases_cleared = 1u;
    }
    if (chopper_.hp <= 0.0f) {
        chopper_.phases_cleared = 2u;
        chopper_.defeated = true;
        v_points_ += 1200u;
        beat_ = Stage1Beat::EpisodeCleared;
        finalize_clear_rating();
    }
}

void VjDecompStage1Theater::finalize_clear_rating() noexcept {
    const uint32_t elapsed_sec = static_cast<uint32_t>((frame_index_ + 59ull) / 60ull);
    rating_.clear_seconds = elapsed_sec;
    rating_.damage_taken  = damage_taken_;
    rating_.v_points      = v_points_;
    rating_.slow_counters = chopper_.slow_counters_landed;

    // Time grade
    if (elapsed_sec <= kParClearSeconds) {
        rating_.time_grade = Stage1ClearGrade::V;
    } else if (elapsed_sec <= kParClearSeconds + 120u) {
        rating_.time_grade = Stage1ClearGrade::A;
    } else if (elapsed_sec <= kParClearSeconds + 240u) {
        rating_.time_grade = Stage1ClearGrade::B;
    } else {
        rating_.time_grade = Stage1ClearGrade::C;
    }

    // Defense grade
    if (damage_taken_ == 0u) {
        rating_.defense_grade = Stage1ClearGrade::V;
    } else if (damage_taken_ <= 20u) {
        rating_.defense_grade = Stage1ClearGrade::A;
    } else if (damage_taken_ <= 50u) {
        rating_.defense_grade = Stage1ClearGrade::B;
    } else {
        rating_.defense_grade = Stage1ClearGrade::C;
    }

    // V-Points grade
    if (v_points_ >= kParVPoints) {
        rating_.vpoints_grade = Stage1ClearGrade::V;
    } else if (v_points_ >= 2500u) {
        rating_.vpoints_grade = Stage1ClearGrade::A;
    } else if (v_points_ >= 1500u) {
        rating_.vpoints_grade = Stage1ClearGrade::B;
    } else {
        rating_.vpoints_grade = Stage1ClearGrade::C;
    }

    if (rating_.time_grade == Stage1ClearGrade::V &&
        rating_.defense_grade == Stage1ClearGrade::V &&
        rating_.vpoints_grade == Stage1ClearGrade::V) {
        rating_.overall_grade = Stage1ClearGrade::RainbowV;
    } else {
        const uint32_t sum =
            static_cast<uint32_t>(rating_.time_grade) +
            static_cast<uint32_t>(rating_.defense_grade) +
            static_cast<uint32_t>(rating_.vpoints_grade);
        const uint32_t avg = sum / 3u;
        rating_.overall_grade = static_cast<Stage1ClearGrade>(std::min<uint32_t>(avg, 4u));
    }
}

} // namespace vj::decompiled
