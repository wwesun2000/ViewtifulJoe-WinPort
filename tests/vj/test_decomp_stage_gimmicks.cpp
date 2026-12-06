#include "vj_decomp_stage_gimmicks.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_vfx_stage_puzzles() {
    vj::decompiled::VjDecompStageGimmicks gim;

    // 1. Mach Speed turbine ignores non-Mach strikes
    vj::decompiled::StageGimVfxState plain{};
    plain.strike_input = true;
    auto turb = gim.step_mach_turbine(plain);
    VJ_EXPECT(!turb.ignited && turb.heat_level == 0.0f);

    // 4 Mach Speed strikes ignite turbine and open gate
    vj::decompiled::StageGimVfxState mach{};
    mach.mach_speed_active = true;
    mach.strike_input      = true;
    for (int i = 0; i < 4; ++i) {
        turb = gim.step_mach_turbine(mach);
    }
    VJ_EXPECT(turb.ignited);
    VJ_EXPECT(turb.gate_opened);
    VJ_EXPECT(std::fabs(turb.heat_level - 100.0f) < 1e-4f);

    // 2. Slow heavy press counterweight & chopper lift
    vj::decompiled::StageGimVfxState slow{};
    slow.slow_active = true;
    auto press = gim.step_slow_press_and_chopper(plain);
    VJ_EXPECT(!press.door_latched && press.chopper_altitude == 0.0f);
    for (int i = 0; i < 5; ++i) {
        press = gim.step_slow_press_and_chopper(slow);
    }
    VJ_EXPECT(press.door_latched);
    VJ_EXPECT(std::fabs(press.counterweight_height - 100.0f) < 1e-4f);
    VJ_EXPECT(std::fabs(press.chopper_altitude - 100.0f) < 1e-4f);

    // 3. Zoom spotlight crystal activation (3 frames of Zoom -> 100%)
    vj::decompiled::StageGimVfxState zoom{};
    zoom.zoom_active = true;
    auto crys = gim.step_zoom_crystal(plain);
    VJ_EXPECT(!crys.activated);
    for (int i = 0; i < 3; ++i) {
        crys = gim.step_zoom_crystal(zoom);
    }
    VJ_EXPECT(crys.activated);
    VJ_EXPECT(std::fabs(crys.focus_charge - 100.0f) < 1e-4f);
}

void test_slot_machine_and_six_machine() {
    vj::decompiled::VjDecompStageGimmicks gim;
    vj::decompiled::StageGimVfxState slow{};
    slow.slow_active = true;

    // Spin slot machine under Slow: phase advances 0 -> 1 -> 2 -> 3 -> 0 (Jackpot)
    gim.start_slot_machine();
    gim.step_slot_machine(slow, false); // phase 1
    gim.step_slot_machine(slow, false); // phase 2
    gim.step_slot_machine(slow, false); // phase 3
    const auto res = gim.step_slot_machine(slow, true); // wraps to 0 -> Jackpot
    VJ_EXPECT(!res.spinning);
    VJ_EXPECT(res.last_outcome == vj::decompiled::StageGimSlotOutcome::Jackpot);
    VJ_EXPECT(res.v_points_earned == 1000u);
    VJ_EXPECT(res.hearts_restored == 5u);
    VJ_EXPECT(res.spins_completed == 1u);

    // Spin again and stop at phase 1 -> Cheeseburger
    gim.start_slot_machine();
    const auto res2 = gim.step_slot_machine(slow, true);
    VJ_EXPECT(res2.last_outcome == vj::decompiled::StageGimSlotOutcome::Cheeseburger);
    VJ_EXPECT(res2.hearts_restored == 8u);

    // Six Machine rail-shooter section
    gim.enter_six_machine_section();
    VJ_EXPECT(gim.six_machine().active);

    vj::decompiled::StageGimVfxState neutral{};
    // Fire cannon 5 times (20 heat each -> 100 -> overheat lockout)
    for (int i = 0; i < 5; ++i) {
        gim.step_six_machine(5.0f, 2.0f, true, false, neutral);
    }
    VJ_EXPECT(gim.six_machine().overheated);
    VJ_EXPECT(gim.six_machine().cannon_shots_fired == 5u);

    // Additional cannon trigger while overheated does not fire
    gim.step_six_machine(0.0f, 0.0f, true, false, neutral);
    VJ_EXPECT(gim.six_machine().cannon_shots_fired == 5u);

    // Cool down below 30 heat clears overheat
    for (int i = 0; i < 7; ++i) {
        gim.step_six_machine(0.0f, 0.0f, false, false, neutral);
    }
    VJ_EXPECT(!gim.six_machine().overheated);

    // Fire missile -> sets 30-frame cooldown; immediate second missile blocked
    gim.step_six_machine(0.0f, 0.0f, false, true, neutral);
    VJ_EXPECT(gim.six_machine().missiles_fired == 1u);
    VJ_EXPECT(gim.six_machine().missile_cooldown_fr == 30u);
    gim.step_six_machine(0.0f, 0.0f, false, true, neutral);
    VJ_EXPECT(gim.six_machine().missiles_fired == 1u);

    gim.exit_six_machine_section();
    VJ_EXPECT(!gim.six_machine().active);
}

} // namespace

int main() {
    test_vfx_stage_puzzles();
    test_slot_machine_and_six_machine();

    std::cout << "test_decomp_stage_gimmicks: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
