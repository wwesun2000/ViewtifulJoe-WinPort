#include "vj_decomp_stage_gimmicks.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompStageGimmicks::reset() noexcept {
    turbine_     = StageGimTurbineState{};
    press_       = StageGimPressChopperState{};
    crystal_     = StageGimSpotlightCrystal{};
    slot_        = StageGimSlotMachine{};
    six_machine_ = StageGimSixMachineState{};
}

StageGimTurbineState VjDecompStageGimmicks::step_mach_turbine(const StageGimVfxState& vfx) noexcept {
    if (vfx.mach_speed_active && vfx.strike_input) {
        turbine_.rpm        = std::min<float>(1000.0f, turbine_.rpm + 250.0f);
        turbine_.heat_level = std::min<float>(100.0f, turbine_.heat_level + 25.0f);
        if (turbine_.heat_level >= 100.0f) {
            turbine_.ignited     = true;
            turbine_.gate_opened = true;
        }
    } else if (!turbine_.gate_opened) {
        turbine_.rpm        = std::max<float>(0.0f, turbine_.rpm - 40.0f);
        turbine_.heat_level = std::max<float>(0.0f, turbine_.heat_level - 5.0f);
    }
    return turbine_;
}

StageGimPressChopperState VjDecompStageGimmicks::step_slow_press_and_chopper(const StageGimVfxState& vfx) noexcept {
    if (vfx.slow_active) {
        press_.counterweight_height = std::min<float>(100.0f, press_.counterweight_height + 20.0f);
        press_.chopper_altitude     = std::min<float>(100.0f, press_.chopper_altitude + 25.0f);
        if (press_.counterweight_height >= 100.0f) {
            press_.door_latched = true;
        }
    } else if (!press_.door_latched) {
        press_.counterweight_height = std::max<float>(0.0f, press_.counterweight_height - 10.0f);
        press_.chopper_altitude     = std::max<float>(0.0f, press_.chopper_altitude - 15.0f);
    }
    return press_;
}

StageGimSpotlightCrystal VjDecompStageGimmicks::step_zoom_crystal(const StageGimVfxState& vfx) noexcept {
    if (vfx.zoom_active) {
        crystal_.focus_charge = std::min<float>(100.0f, crystal_.focus_charge + 34.0f);
        if (crystal_.focus_charge >= 100.0f) {
            crystal_.activated = true;
        }
    } else if (!crystal_.activated) {
        crystal_.focus_charge = std::max<float>(0.0f, crystal_.focus_charge - 10.0f);
    }
    return crystal_;
}

void VjDecompStageGimmicks::start_slot_machine() noexcept {
    slot_.spinning = true;
}

StageGimSlotMachine VjDecompStageGimmicks::step_slot_machine(
    const StageGimVfxState& vfx,
    bool stop_reel_trigger
) noexcept {
    if (!slot_.spinning) {
        return slot_;
    }

    // Slow advances reel by 1 step; normal speed advances by 3 steps (harder to time)
    const uint32_t advance = vfx.slow_active ? 1u : 3u;
    slot_.reel_phase = (slot_.reel_phase + advance) % 4u;

    if (stop_reel_trigger) {
        slot_.spinning = false;
        ++slot_.spins_completed;
        switch (slot_.reel_phase) {
            case 0u:
                slot_.last_outcome     = StageGimSlotOutcome::Jackpot;
                slot_.v_points_earned += 1000u;
                slot_.hearts_restored += 5u;
                break;
            case 1u:
                slot_.last_outcome     = StageGimSlotOutcome::Cheeseburger;
                slot_.hearts_restored += 3u;
                break;
            case 2u:
                slot_.last_outcome     = StageGimSlotOutcome::VFilmBonus;
                slot_.v_points_earned += 500u;
                break;
            case 3u:
            default:
                slot_.last_outcome = StageGimSlotOutcome::BombTrap;
                break;
        }
    }
    return slot_;
}

void VjDecompStageGimmicks::enter_six_machine_section() noexcept {
    six_machine_        = StageGimSixMachineState{};
    six_machine_.active = true;
}

void VjDecompStageGimmicks::exit_six_machine_section() noexcept {
    six_machine_.active = false;
}

StageGimSixMachineState VjDecompStageGimmicks::step_six_machine(
    float move_dx,
    float move_dy,
    bool fire_cannon,
    bool fire_missile,
    const StageGimVfxState& vfx
) noexcept {
    if (!six_machine_.active) {
        return six_machine_;
    }

    const float speed_mult = vfx.mach_speed_active ? 1.5f : (vfx.slow_active ? 0.6f : 1.0f);
    six_machine_.pos_x = std::clamp<float>(six_machine_.pos_x + move_dx * speed_mult, -100.0f, 100.0f);
    six_machine_.pos_y = std::clamp<float>(six_machine_.pos_y + move_dy * speed_mult, -60.0f, 60.0f);

    if (six_machine_.missile_cooldown_fr > 0u) {
        --six_machine_.missile_cooldown_fr;
    }

    if (fire_cannon && !six_machine_.overheated) {
        ++six_machine_.cannon_shots_fired;
        const float heat_add = vfx.mach_speed_active ? 30.0f : 20.0f;
        six_machine_.cannon_heat = std::min<float>(100.0f, six_machine_.cannon_heat + heat_add);
        if (six_machine_.cannon_heat >= 100.0f) {
            six_machine_.overheated = true;
        }
    } else {
        const float cool_rate = vfx.slow_active ? 15.0f : 10.0f;
        six_machine_.cannon_heat = std::max<float>(0.0f, six_machine_.cannon_heat - cool_rate);
        if (six_machine_.overheated && six_machine_.cannon_heat <= 30.0f) {
            six_machine_.overheated = false;
        }
    }

    if (fire_missile && six_machine_.missile_cooldown_fr == 0u) {
        ++six_machine_.missiles_fired;
        six_machine_.missile_cooldown_fr = vfx.slow_active ? 45u : 30u;
    }

    return six_machine_;
}

} // namespace vj::decompiled
