#include "vj_decomp_vfx_combat_sim.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace vj::decompiled;

namespace {

bool approx_eq(double a, double b, double eps = 1e-4) noexcept {
    return std::fabs(a - b) <= eps;
}

void test_vfx_modes_bitmasks_and_time_dilation() {
    VfxCombatSim sim;

    // Normal
    auto r0 = sim.step_frame(CombatFrameInput{});
    assert(r0.active_mode == VfxMode::Normal);
    assert(r0.vfx_bitmask == kVfxMaskNone);
    assert(approx_eq(r0.time_dilation, 1.00));

    // Slow (L)
    auto r1 = sim.step_frame(CombatFrameInput{kPadButtonSlow, 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    assert(r1.active_mode == VfxMode::Slow);
    assert(r1.vfx_bitmask == (kVfxMaskSlow | kVfxMaskFilmFrame));
    assert(approx_eq(r1.time_dilation, 0.35));

    // Mach Speed (R)
    auto r2 = sim.step_frame(CombatFrameInput{kPadButtonMach, 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    assert(r2.active_mode == VfxMode::MachSpeed);
    assert(r2.vfx_bitmask == (kVfxMaskMachSpeed | kVfxMaskFilmFrame));
    assert(approx_eq(r2.time_dilation, 1.75));

    // Zoom In (Z)
    auto r3 = sim.step_frame(CombatFrameInput{kPadButtonZoom, 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    assert(r3.active_mode == VfxMode::ZoomIn);
    assert(r3.vfx_bitmask == (kVfxMaskZoomIn | kVfxMaskFilmFrame));
    assert(approx_eq(r3.time_dilation, 0.85));

    // Slow + Zoom (L + Z)
    auto r4 = sim.step_frame(CombatFrameInput{
        static_cast<uint16_t>(kPadButtonSlow | kPadButtonZoom), 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    assert(r4.active_mode == VfxMode::SlowZoom);
    assert(r4.vfx_bitmask == (kVfxMaskSlow | kVfxMaskZoomIn | kVfxMaskFilmFrame));
    assert(approx_eq(r4.time_dilation, 0.25));
    assert(vfx_mode_to_string(r4.active_mode) == "Slow+Zoom");

    // Mach + Zoom (R + Z)
    auto r5 = sim.step_frame(CombatFrameInput{
        static_cast<uint16_t>(kPadButtonMach | kPadButtonZoom), 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    assert(r5.active_mode == VfxMode::MachZoom);
    assert(r5.vfx_bitmask == (kVfxMaskMachSpeed | kVfxMaskZoomIn | kVfxMaskFilmFrame));
    assert(approx_eq(r5.time_dilation, 1.60));
    assert(vfx_mode_to_string(r5.active_mode) == "Mach+Zoom");

    // Priority: L + R held together resolves to Slow
    auto r6 = sim.step_frame(CombatFrameInput{
        static_cast<uint16_t>(kPadButtonSlow | kPadButtonMach), 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    assert(r6.active_mode == VfxMode::Slow);
}

void test_burnout_penalty_and_recovery_cycle() {
    VfxCombatSim sim;
    sim.force_gauge(1.0f);

    // Hold Slow+Zoom (drains 0.45 + 0.35 + 0.20 = 1.00 per frame) -> triggers burnout immediately
    auto b0 = sim.step_frame(CombatFrameInput{
        static_cast<uint16_t>(kPadButtonSlow | kPadButtonZoom), 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    assert(b0.burnout_triggered_this_frame);
    assert(b0.burned_out);
    assert(b0.active_mode == VfxMode::Normal);
    assert(approx_eq(b0.gauge_remaining, 0.0));

    // While burned out, holding Slow is ignored and incoming hit deals 1.5x burnout penalty damage
    auto b1 = sim.step_frame(CombatFrameInput{
        kPadButtonSlow, 0u, DodgeDirection::None, AttackHeight::High, 20.0f});
    assert(b1.burned_out);
    assert(b1.active_mode == VfxMode::Normal);
    assert(approx_eq(b1.damage_taken_this_frame, 30.0));

    // Step until recovery (needs >= 45 frames AND gauge >= 35.0 at 0.30/frame -> ~117 frames)
    bool recovered = false;
    uint32_t frames = 1u;
    for (; frames < 300u; ++frames) {
        auto r = sim.step_frame(CombatFrameInput{kPadButtonSlow, 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
        if (r.burnout_recovered_this_frame) {
            recovered = true;
            assert(!r.burned_out);
            assert(r.gauge_remaining >= 35.0f);
            break;
        }
    }
    assert(recovered);
    assert(frames >= 115u && frames <= 125u);

    // Next frame can immediately re-engage Slow
    auto post = sim.step_frame(CombatFrameInput{kPadButtonSlow, 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    assert(post.active_mode == VfxMode::Slow);
    assert(!post.burned_out);
}

void test_dodge_dodge_counter_window_and_world_clock() {
    VfxCombatSim sim;
    sim.force_gauge(50.0f);

    // 1st dodge: incoming High attack dodged Low
    auto d1 = sim.step_frame(CombatFrameInput{
        0u, 0u, DodgeDirection::Low, AttackHeight::High, 15.0f});
    assert(d1.dodge_succeeded);
    assert(d1.counter_window_active);
    assert(d1.consecutive_dodges == 1u);
    assert(approx_eq(d1.damage_taken_this_frame, 0.0));
    assert(d1.v_points_awarded == 50u);

    // 2nd consecutive dodge (Dodge-Dodge chain): incoming Low attack dodged High
    auto d2 = sim.step_frame(CombatFrameInput{
        0u, 0u, DodgeDirection::High, AttackHeight::Low, 15.0f});
    assert(d2.dodge_succeeded);
    assert(d2.counter_window_active);
    assert(d2.consecutive_dodges == 2u);
    assert(d2.v_points_awarded == 100u);

    // Execute Slow+Zoom Kick counter inside the Dodge-Dodge counter window
    // base_kick=14.0, SlowZoom=2.50, chain_mult=1.50 + 0.25*2 = 2.00 -> 70.0 damage!
    auto c1 = sim.step_frame(CombatFrameInput{
        static_cast<uint16_t>(kPadButtonSlow | kPadButtonZoom),
        kPadButtonKick,
        DodgeDirection::None,
        AttackHeight::None,
        0.0f});
    assert(c1.counter_hit_triggered);
    assert(approx_eq(c1.strike_damage_dealt, 70.0));
    assert(c1.v_points_awarded == 240u);
    assert(!c1.counter_window_active);
    assert(c1.consecutive_dodges == 0u);
    assert(sim.total_v_points() == 390u);

    // Deterministic world clock check over 60 frames of Slow (0.35x -> 0.35s)
    VfxCombatSim clock_sim;
    for (int i = 0; i < 60; ++i) {
        (void)clock_sim.step_frame(CombatFrameInput{kPadButtonSlow, 0u, DodgeDirection::None, AttackHeight::None, 0.0f});
    }
    assert(approx_eq(clock_sim.world_sim_time_seconds(), 0.35, 1e-3));

    // Gauge level upgrade scaling (level 4 -> 1.75x capacity = 175.0)
    clock_sim.set_gauge_level(4u);
    assert(approx_eq(clock_sim.gauge_capacity(), 175.0));
}

} // namespace

int main() {
    test_vfx_modes_bitmasks_and_time_dilation();
    test_burnout_penalty_and_recovery_cycle();
    test_dodge_dodge_counter_window_and_world_clock();
    std::cout << "test_decomp_vfx_combat_sim PASSED (3/3 suites)\n";
    return 0;
}
