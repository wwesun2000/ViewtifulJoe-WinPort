#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Stage VFX Puzzles, Film-Reel Gimmicks,
// Slot-Machine Checkpoints & Six Machine Rail-Shooter Physics State
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct StageGim* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp and vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include <cstdint>

namespace vj::decompiled {

enum class StageGimSlotOutcome : uint8_t {
    None       = 0u,
    Cheeseburger = 1u, // Restores hearts
    VFilmBonus = 2u,   // +500 V-Points
    BombTrap   = 3u,   // Shocking hazard
    Jackpot    = 4u    // Full heal + 1000 V-Points
};

struct StageGimVfxState {
    bool slow_active       = false;
    bool mach_speed_active = false;
    bool zoom_active       = false;
    bool strike_input      = false;
};

struct StageGimTurbineState {
    float rpm             = 0.0f;
    float heat_level      = 0.0f; // Reaches 100.0f -> ignited!
    bool  ignited         = false;
    bool  gate_opened     = false;
};

struct StageGimPressChopperState {
    float counterweight_height = 0.0f; // Rises under Slow heavy press
    float chopper_altitude     = 0.0f; // Lifts when Slow slows rotor drag / weight
    bool  door_latched         = false;
};

struct StageGimSpotlightCrystal {
    float focus_charge = 0.0f; // Charges under Zoom spotlight
    bool  activated    = false;
};

struct StageGimSlotMachine {
    bool                spinning        = false;
    uint32_t            reel_phase      = 0u;
    StageGimSlotOutcome last_outcome    = StageGimSlotOutcome::None;
    uint32_t            v_points_earned = 0u;
    uint32_t            hearts_restored = 0u;
    uint32_t            spins_completed = 0u;
};

struct StageGimSixMachineState {
    bool     active                = false;
    float    pos_x                 = 0.0f;
    float    pos_y                 = 0.0f;
    float    cannon_heat           = 0.0f; // 0..100; >= 100 triggers overheat lockout
    bool     overheated            = false;
    uint32_t missile_cooldown_fr   = 0u;
    uint32_t missiles_fired        = 0u;
    uint32_t cannon_shots_fired    = 0u;
};

class VjDecompStageGimmicks {
public:
    VjDecompStageGimmicks() noexcept = default;

    void reset() noexcept;

    // 1. Mach Speed turbine spin & heat ignition puzzle
    StageGimTurbineState step_mach_turbine(const StageGimVfxState& vfx) noexcept;

    // 2. Slow heavy press counterweight & chopper lift puzzle
    StageGimPressChopperState step_slow_press_and_chopper(const StageGimVfxState& vfx) noexcept;

    // 3. Zoom spotlight crystal activation puzzle
    StageGimSpotlightCrystal step_zoom_crystal(const StageGimVfxState& vfx) noexcept;

    // 4. Slot-Machine checkpoint bonus crate yields (Slow slows reel to lock desired symbol)
    void start_slot_machine() noexcept;
    StageGimSlotMachine step_slot_machine(const StageGimVfxState& vfx, bool stop_reel_trigger) noexcept;

    // 5. Six Machine rail-shooter flight, cannon heat & missile cooldown state
    void enter_six_machine_section() noexcept;
    void exit_six_machine_section() noexcept;
    StageGimSixMachineState step_six_machine(
        float move_dx,
        float move_dy,
        bool fire_cannon,
        bool fire_missile,
        const StageGimVfxState& vfx
    ) noexcept;

    [[nodiscard]] const StageGimTurbineState& turbine() const noexcept { return turbine_; }
    [[nodiscard]] const StageGimPressChopperState& press_chopper() const noexcept { return press_; }
    [[nodiscard]] const StageGimSpotlightCrystal& crystal() const noexcept { return crystal_; }
    [[nodiscard]] const StageGimSlotMachine& slot_machine() const noexcept { return slot_; }
    [[nodiscard]] const StageGimSixMachineState& six_machine() const noexcept { return six_machine_; }

private:
    StageGimTurbineState      turbine_{};
    StageGimPressChopperState press_{};
    StageGimSpotlightCrystal  crystal_{};
    StageGimSlotMachine       slot_{};
    StageGimSixMachineState   six_machine_{};
};

} // namespace vj::decompiled
