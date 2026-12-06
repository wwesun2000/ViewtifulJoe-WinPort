#include "vj_decomp_stage4_escape.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompStage4Escape::reset() noexcept {
    frame_index_  = 0ull;
    beat_         = Stage4Beat::NotStarted;
    v_points_     = 0u;
    damage_taken_ = 0u;
    searchlight_  = {};
    laser_gate_   = {};
    escape_run_   = {};
    another_joe_  = {};
}

bool VjDecompStage4Escape::start_episode() noexcept {
    reset();
    beat_ = Stage4Beat::PrisonSearchlightBlock;
    return true;
}

Stage4StepSnapshot VjDecompStage4Escape::step_frame(const Stage4FrameInput& input) noexcept {
    if (beat_ == Stage4Beat::NotStarted || beat_ == Stage4Beat::EpisodeCleared) {
        return snapshot();
    }
    frame_index_ += 1ull;

    switch (beat_) {
        case Stage4Beat::PrisonSearchlightBlock: step_searchlight(input); break;
        case Stage4Beat::ElectricLaserSwitches:  step_laser_switches(input); break;
        case Stage4Beat::SixMachinePrisonEscape: step_prison_escape(input); break;
        case Stage4Beat::AnotherJoeRooftopDuel:  step_another_joe(input); break;
        case Stage4Beat::NotStarted:
        case Stage4Beat::EpisodeCleared:
        default: break;
    }

    return snapshot();
}

Stage4StepSnapshot VjDecompStage4Escape::snapshot() const noexcept {
    Stage4StepSnapshot s{};
    s.frame_index  = frame_index_;
    s.beat         = beat_;
    s.v_points     = v_points_;
    s.damage_taken = damage_taken_;
    s.searchlight  = searchlight_;
    s.laser_gate   = laser_gate_;
    s.escape_run   = escape_run_;
    s.another_joe  = another_joe_;
    return s;
}

std::string_view VjDecompStage4Escape::beat_to_string(Stage4Beat beat) noexcept {
    switch (beat) {
        case Stage4Beat::NotStarted:             return "NotStarted";
        case Stage4Beat::PrisonSearchlightBlock: return "PrisonSearchlightBlock";
        case Stage4Beat::ElectricLaserSwitches:  return "ElectricLaserSwitches";
        case Stage4Beat::SixMachinePrisonEscape: return "SixMachinePrisonEscape";
        case Stage4Beat::AnotherJoeRooftopDuel:  return "AnotherJoeRooftopDuel";
        case Stage4Beat::EpisodeCleared:         return "EpisodeCleared";
        default:                                 return "Unknown";
    }
}

void VjDecompStage4Escape::step_searchlight(const Stage4FrameInput& input) noexcept {
    searchlight_.frozen_by_slow = input.slow_active;
    if (!input.slow_active) {
        searchlight_.sweep_angle_deg += 15.0f;
        if (searchlight_.sweep_angle_deg >= 360.0f) {
            searchlight_.sweep_angle_deg -= 360.0f;
        }
    }

    if (input.advance_move) {
        if (input.slow_active) {
            searchlight_.corridor_progress = std::min<float>(100.0f, searchlight_.corridor_progress + 25.0f);
            v_points_ += 120u;
        } else {
            searchlight_.alarm_triggers += 1u;
            damage_taken_ += 10u;
        }
    }

    if (searchlight_.corridor_progress >= 100.0f) {
        searchlight_.bypassed = true;
        v_points_ += 400u;
        beat_ = Stage4Beat::ElectricLaserSwitches;
    }
}

void VjDecompStage4Escape::step_laser_switches(const Stage4FrameInput& input) noexcept {
    if (laser_gate_.sync_timer_frames > 0u) {
        laser_gate_.sync_timer_frames -= 1u;
        if (laser_gate_.sync_timer_frames == 0u && laser_gate_.switches_hit < kRequiredLaserSwitches) {
            laser_gate_.switches_hit = 0u;
        }
    }

    if (input.trigger_switch) {
        if (input.mach_speed_active) {
            laser_gate_.switches_hit += 1u;
            laser_gate_.sync_timer_frames = kLaserSyncWindowFrames;
            v_points_ += 250u;
        } else {
            // Without Mach Speed, timer decays too fast to sync all 3 switches
            laser_gate_.switches_hit = 1u;
            laser_gate_.sync_timer_frames = 1u;
        }
    }

    if (laser_gate_.switches_hit >= kRequiredLaserSwitches) {
        laser_gate_.gates_synced = true;
        v_points_ += 500u;
        beat_ = Stage4Beat::SixMachinePrisonEscape;
    }
}

void VjDecompStage4Escape::step_prison_escape(const Stage4FrameInput& input) noexcept {
    const float step = input.mach_speed_active ? 200.0f : 100.0f;
    escape_run_.escape_distance = std::min<float>(kEscapeTargetDistance, escape_run_.escape_distance + step);
    if (input.strike_pressed) {
        escape_run_.turrets_cleared += 1u;
        v_points_ += 150u;
    }

    if (escape_run_.escape_distance >= kEscapeTargetDistance) {
        escape_run_.escaped = true;
        v_points_ += 600u;
        beat_ = Stage4Beat::AnotherJoeRooftopDuel;
        another_joe_.engaged = true;
    }
}

void VjDecompStage4Escape::step_another_joe(const Stage4FrameInput& input) noexcept {
    another_joe_.engaged = true;

    if (another_joe_.clones_active) {
        if ((input.slow_active || input.zoom_active) && input.strike_pressed) {
            another_joe_.clones_active = false;
            another_joe_.vfx_counters += 1u;
            another_joe_.hp = std::max<float>(0.0f, another_joe_.hp - 100.0f);
            v_points_ += 450u;
        } else if (!input.dodge_pressed) {
            damage_taken_ += 15u;
        }
    } else if (input.strike_pressed) {
        const float dmg = (input.slow_active && input.zoom_active) ? 150.0f
                        : (input.slow_active ? 100.0f : 50.0f);
        another_joe_.hp = std::max<float>(0.0f, another_joe_.hp - dmg);
        if (input.slow_active) {
            another_joe_.vfx_counters += 1u;
        }
        v_points_ += 300u;
    }

    if (another_joe_.hp <= 300.0f && another_joe_.phase == 1u) {
        another_joe_.phase = 2u;
        another_joe_.clones_active = true; // Phase 2 re-summons mirror clones
    }

    if (another_joe_.hp <= 0.0f) {
        another_joe_.defeated = true;
        v_points_ += 1800u;
        beat_ = Stage4Beat::EpisodeCleared;
    }
}

} // namespace vj::decompiled
