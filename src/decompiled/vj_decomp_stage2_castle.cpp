#include "vj_decomp_stage2_castle.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompStage2Castle::reset() noexcept {
    frame_index_    = 0ull;
    rescue_frames_  = 0u;
    beat_           = Stage2Beat::NotStarted;
    v_points_       = 0u;
    damage_taken_   = 0u;
    silvia_rescued_ = false;
    drawbridge_     = {};
    fireplaces_     = {};
    spike_lift_     = {};
    charles_        = {};
}

bool VjDecompStage2Castle::start_episode() noexcept {
    reset();
    beat_ = Stage2Beat::DrawbridgeGearPuzzle;
    return true;
}

Stage2StepSnapshot VjDecompStage2Castle::step_frame(const Stage2FrameInput& input) noexcept {
    if (beat_ == Stage2Beat::NotStarted || beat_ == Stage2Beat::EpisodeCleared) {
        return snapshot();
    }
    frame_index_ += 1ull;

    switch (beat_) {
        case Stage2Beat::DrawbridgeGearPuzzle: step_drawbridge(input); break;
        case Stage2Beat::MachFireplaceHall:    step_fireplaces(input); break;
        case Stage2Beat::SpikeCeilingLift:     step_spike_lift(input); break;
        case Stage2Beat::CharlesIIIBoss:       step_charles_boss(input); break;
        case Stage2Beat::SilviaRescueScene:    step_silvia_rescue(input); break;
        case Stage2Beat::NotStarted:
        case Stage2Beat::EpisodeCleared:
        default: break;
    }

    return snapshot();
}

void VjDecompStage2Castle::trigger_charles_sonic_wave() noexcept {
    if (beat_ == Stage2Beat::CharlesIIIBoss && !charles_.defeated) {
        charles_.sonic_attack_active = true;
    }
}

Stage2StepSnapshot VjDecompStage2Castle::snapshot() const noexcept {
    Stage2StepSnapshot s{};
    s.frame_index    = frame_index_;
    s.beat           = beat_;
    s.v_points       = v_points_;
    s.damage_taken   = damage_taken_;
    s.silvia_rescued = silvia_rescued_;
    s.drawbridge     = drawbridge_;
    s.fireplaces     = fireplaces_;
    s.spike_lift     = spike_lift_;
    s.charles        = charles_;
    return s;
}

std::string_view VjDecompStage2Castle::beat_to_string(Stage2Beat beat) noexcept {
    switch (beat) {
        case Stage2Beat::NotStarted:           return "NotStarted";
        case Stage2Beat::DrawbridgeGearPuzzle: return "DrawbridgeGearPuzzle";
        case Stage2Beat::MachFireplaceHall:    return "MachFireplaceHall";
        case Stage2Beat::SpikeCeilingLift:     return "SpikeCeilingLift";
        case Stage2Beat::CharlesIIIBoss:       return "CharlesIIIBoss";
        case Stage2Beat::SilviaRescueScene:    return "SilviaRescueScene";
        case Stage2Beat::EpisodeCleared:       return "EpisodeCleared";
        default:                               return "Unknown";
    }
}

void VjDecompStage2Castle::step_drawbridge(const Stage2FrameInput& input) noexcept {
    if (input.slow_active) {
        drawbridge_.gear_tension = std::min<float>(100.0f, drawbridge_.gear_tension + 25.0f);
    } else {
        drawbridge_.gear_tension = std::max<float>(0.0f, drawbridge_.gear_tension - 10.0f);
    }
    if (drawbridge_.gear_tension >= 100.0f) {
        drawbridge_.bridge_lowered = true;
        v_points_ += 400u;
        beat_ = Stage2Beat::MachFireplaceHall;
    }
}

void VjDecompStage2Castle::step_fireplaces(const Stage2FrameInput& input) noexcept {
    if (input.mach_speed_active && input.strike_pressed) {
        fireplaces_.current_heat += 50.0f;
        if (fireplaces_.current_heat >= 100.0f) {
            fireplaces_.current_heat = 0.0f;
            fireplaces_.ignited_count += 1u;
            v_points_ += 300u;
        }
    } else {
        fireplaces_.current_heat = std::max<float>(0.0f, fireplaces_.current_heat - 5.0f);
    }

    if (fireplaces_.ignited_count >= kRequiredFireplaces) {
        fireplaces_.hall_unlocked = true;
        v_points_ += 500u;
        beat_ = Stage2Beat::SpikeCeilingLift;
    }
}

void VjDecompStage2Castle::step_spike_lift(const Stage2FrameInput& input) noexcept {
    if (input.slow_active) {
        spike_lift_.platform_height  = std::min<float>(100.0f, spike_lift_.platform_height + 25.0f);
        spike_lift_.ceiling_distance = std::min<float>(80.0f, spike_lift_.ceiling_distance + 10.0f);
    } else {
        spike_lift_.ceiling_distance = std::max<float>(0.0f, spike_lift_.ceiling_distance - 20.0f);
        if (spike_lift_.ceiling_distance <= 0.0f && !input.dodge_pressed) {
            spike_lift_.hazard_hits += 1u;
            damage_taken_ += 15u;
            spike_lift_.ceiling_distance = 30.0f;
        }
    }

    if (spike_lift_.platform_height >= 100.0f) {
        spike_lift_.chamber_cleared = true;
        v_points_ += 600u;
        beat_ = Stage2Beat::CharlesIIIBoss;
        charles_.engaged = true;
    }
}

void VjDecompStage2Castle::step_charles_boss(const Stage2FrameInput& input) noexcept {
    charles_.engaged = true;

    if (charles_.hanging_on_ceiling) {
        if ((input.mach_speed_active || input.slow_active) && input.strike_pressed) {
            charles_.hanging_on_ceiling = false;
            charles_.hp = std::max<float>(0.0f, charles_.hp - 50.0f);
            charles_.vfx_counters_landed += 1u;
            v_points_ += 350u;
        }
    } else if (charles_.sonic_attack_active) {
        if (input.slow_active && input.dodge_pressed) {
            charles_.sonic_attack_active = false;
            charles_.vfx_counters_landed += 1u;
            v_points_ += 400u;
        } else if (input.slow_active && input.strike_pressed) {
            charles_.sonic_attack_active = false;
            charles_.hp = std::max<float>(0.0f, charles_.hp - 125.0f);
            charles_.vfx_counters_landed += 1u;
            v_points_ += 500u;
        } else {
            charles_.sonic_attack_active = false;
            damage_taken_ += 20u;
        }
    } else if (input.strike_pressed) {
        const float dmg = input.zoom_active ? 100.0f : (input.slow_active ? 75.0f : 40.0f);
        charles_.hp = std::max<float>(0.0f, charles_.hp - dmg);
        v_points_ += input.zoom_active ? 300u : 150u;
    }

    if (charles_.hp <= 0.0f) {
        charles_.defeated = true;
        v_points_ += 1500u;
        beat_ = Stage2Beat::SilviaRescueScene;
    }
}

void VjDecompStage2Castle::step_silvia_rescue(const Stage2FrameInput& input) noexcept {
    rescue_frames_ += 1u;
    if (input.strike_pressed || input.jump_pressed || rescue_frames_ >= 3u) {
        silvia_rescued_ = true;
        v_points_ += 800u;
        beat_ = Stage2Beat::EpisodeCleared;
    }
}

} // namespace vj::decompiled
