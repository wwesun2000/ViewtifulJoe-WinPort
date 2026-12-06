#include "vj_decomp_stage5_thunder.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompStage5Thunder::reset() noexcept {
    frame_index_  = 0ull;
    beat_         = Stage5Beat::NotStarted;
    v_points_     = 0u;
    damage_taken_ = 0u;
    elevator_     = {};
    pulley_       = {};
    rocket_fuse_  = {};
    fire_leo_     = {};
}

bool VjDecompStage5Thunder::start_episode() noexcept {
    reset();
    beat_ = Stage5Beat::VerticalElevatorShaft;
    elevator_.current_floor     = 1u;
    elevator_.wave_enemies_left = 3u;
    return true;
}

Stage5StepSnapshot VjDecompStage5Thunder::step_frame(const Stage5FrameInput& input) noexcept {
    if (beat_ == Stage5Beat::NotStarted || beat_ == Stage5Beat::EpisodeCleared) {
        return snapshot();
    }
    frame_index_ += 1ull;

    switch (beat_) {
        case Stage5Beat::VerticalElevatorShaft: step_elevator(input); break;
        case Stage5Beat::CounterweightPulley:   step_pulley(input); break;
        case Stage5Beat::RocketFuseIgnition:    step_rocket_fuse(input); break;
        case Stage5Beat::FireLeoCalderaArena:   step_fire_leo(input); break;
        case Stage5Beat::NotStarted:
        case Stage5Beat::EpisodeCleared:
        default: break;
    }

    return snapshot();
}

void VjDecompStage5Thunder::trigger_caldera_lava_surge() noexcept {
    if (beat_ == Stage5Beat::FireLeoCalderaArena && !fire_leo_.defeated) {
        fire_leo_.lava_surge_active = true;
    }
}

Stage5StepSnapshot VjDecompStage5Thunder::snapshot() const noexcept {
    Stage5StepSnapshot s{};
    s.frame_index  = frame_index_;
    s.beat         = beat_;
    s.v_points     = v_points_;
    s.damage_taken = damage_taken_;
    s.elevator     = elevator_;
    s.pulley       = pulley_;
    s.rocket_fuse  = rocket_fuse_;
    s.fire_leo     = fire_leo_;
    return s;
}

std::string_view VjDecompStage5Thunder::beat_to_string(Stage5Beat beat) noexcept {
    switch (beat) {
        case Stage5Beat::NotStarted:            return "NotStarted";
        case Stage5Beat::VerticalElevatorShaft: return "VerticalElevatorShaft";
        case Stage5Beat::CounterweightPulley:   return "CounterweightPulley";
        case Stage5Beat::RocketFuseIgnition:    return "RocketFuseIgnition";
        case Stage5Beat::FireLeoCalderaArena:   return "FireLeoCalderaArena";
        case Stage5Beat::EpisodeCleared:        return "EpisodeCleared";
        default:                                return "Unknown";
    }
}

void VjDecompStage5Thunder::step_elevator(const Stage5FrameInput& input) noexcept {
    if (input.strike_pressed && elevator_.wave_enemies_left > 0u) {
        const uint32_t kos = (input.slow_active || input.mach_speed_active) ? 2u : 1u;
        elevator_.wave_enemies_left = (elevator_.wave_enemies_left > kos)
            ? (elevator_.wave_enemies_left - kos) : 0u;
        v_points_ += kos * 150u;
    }
    if (elevator_.wave_enemies_left == 0u) {
        elevator_.floors_cleared += 1u;
        v_points_ += 300u;
        if (elevator_.floors_cleared >= kTotalElevatorFloors) {
            elevator_.shaft_cleared = true;
            beat_ = Stage5Beat::CounterweightPulley;
        } else {
            elevator_.current_floor += 1u;
            elevator_.wave_enemies_left = 3u;
        }
    }
}

void VjDecompStage5Thunder::step_pulley(const Stage5FrameInput& input) noexcept {
    if (input.slow_active) {
        pulley_.counterweight_drop = std::min<float>(100.0f, pulley_.counterweight_drop + 25.0f);
    } else {
        pulley_.counterweight_drop = std::max<float>(0.0f, pulley_.counterweight_drop - 10.0f);
    }
    if (pulley_.counterweight_drop >= 100.0f) {
        pulley_.pulley_locked = true;
        v_points_ += 400u;
        beat_ = Stage5Beat::RocketFuseIgnition;
    }
}

void VjDecompStage5Thunder::step_rocket_fuse(const Stage5FrameInput& input) noexcept {
    if (input.mach_speed_active && input.strike_pressed) {
        rocket_fuse_.fuse_heat = std::min<float>(100.0f, rocket_fuse_.fuse_heat + 50.0f);
        v_points_ += 250u;
    } else {
        rocket_fuse_.fuse_heat = std::max<float>(0.0f, rocket_fuse_.fuse_heat - 10.0f);
    }
    if (rocket_fuse_.fuse_heat >= 100.0f) {
        rocket_fuse_.rocket_launched = true;
        v_points_ += 600u;
        beat_ = Stage5Beat::FireLeoCalderaArena;
        fire_leo_.engaged = true;
    }
}

void VjDecompStage5Thunder::step_fire_leo(const Stage5FrameInput& input) noexcept {
    fire_leo_.engaged = true;

    if (fire_leo_.lava_surge_active) {
        fire_leo_.lava_surge_active = false;
        if (input.jump_pressed || input.dodge_pressed) {
            v_points_ += 200u;
        } else {
            damage_taken_ += 25u;
        }
    }

    if (fire_leo_.flame_shield_active) {
        if ((input.slow_active && input.dodge_pressed) || (input.mach_speed_active && input.strike_pressed)) {
            fire_leo_.flame_shield_active = false;
            fire_leo_.shield_breaks += 1u;
            v_points_ += 400u;
        } else if (input.strike_pressed) {
            // Striking flame shield directly deals burn recoil
            damage_taken_ += 15u;
        }
    } else if (input.strike_pressed) {
        const float dmg = (input.slow_active && input.zoom_active) ? 200.0f
                        : (input.slow_active ? 140.0f : 70.0f);
        fire_leo_.hp = std::max<float>(0.0f, fire_leo_.hp - dmg);
        v_points_ += 350u;
        if (fire_leo_.hp > 0.0f && fire_leo_.hp <= 350.0f && fire_leo_.shield_breaks == 1u) {
            fire_leo_.flame_shield_active = true; // Re-ignites flame cloak at half HP
        }
    }

    if (fire_leo_.hp <= 0.0f) {
        fire_leo_.defeated = true;
        v_points_ += 2000u;
        beat_ = Stage5Beat::EpisodeCleared;
    }
}

} // namespace vj::decompiled
