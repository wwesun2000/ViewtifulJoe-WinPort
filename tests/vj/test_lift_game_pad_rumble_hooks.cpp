#include "decompiled/vj_lift_game_pad_rumble_hooks.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_true(bool cond, const char* msg) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

void check_near(float a, float b, float eps, const char* msg) {
    const bool ok = std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= eps;
    if (ok) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] " << msg << " (got=" << a << ", expected=" << b << ")\n";
    }
}

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::decompiled::pad_rumble_anchors;
    using vj::runtime::Memory;
    using vj::runtime::SiPadCtrlMotorCmd;
    using vj::runtime::SiPadCtrlRawInput;
    using vj::runtime::SiPadCtrlRepeatConfig;

    // ---- 1. Verified -0x84C(r9) Signed Displacement Resolution ----
    static_assert(VjLiftGamePadRumbleHooks::resolve_ppc_lis_signed_disp(kPort0LisHigh16, kPort0HeldSignedDisp) ==
                  abi_anchors::kPort0HeldAddr);
    static_assert(VjLiftGamePadRumbleHooks::resolve_ppc_lis_signed_disp(kPort0LisHigh16, kPort0TrigSignedDisp) ==
                  abi_anchors::kPort0TrigAddr);
    static_assert(VjLiftGamePadRumbleHooks::resolve_ppc_lis_signed_disp(kPort0LisHigh16, kPort0ReleaseSignedDisp) ==
                  abi_anchors::kPort0ReleaseAddr);
    static_assert(VjLiftGamePadRumbleHooks::resolve_ppc_lis_signed_disp(kPort0LisHigh16, kPort0RepeatSignedDisp) ==
                  abi_anchors::kPort0RepeatAddr);

    check_true(VjLiftGamePadRumbleHooks::resolve_ppc_lis_signed_disp(0x8027u, -0x084C) == 0x8026F7B4u,
               "lis 0x8027 + (-0x84C) == 0x8026F7B4 (not 0x8027F7B4)");
    check_true(VjLiftGamePadRumbleHooks::resolve_ppc_lis_signed_disp(0x8027u, -0x0848) == 0x8026F7B8u,
               "lis 0x8027 + (-0x848) == 0x8026F7B8");
    check_true(VjLiftGamePadRumbleHooks::game_pad_slot_addr(0u) + kSlotOffHeld == abi_anchors::kPort0HeldAddr,
               "Port0 slot held offset == 0x8026F7B4");
    check_true(VjLiftGamePadRumbleHooks::game_pad_slot_addr(1u) == 0x8026F7A0u + 0xB8u,
               "Port1 stride == 0xB8");

    // ---- 2. Init (0x800F9404) & 4-Port Setup ----
    Memory mem;
    VjLiftGamePadRumbleHooks lifter;
    SiPadCtrlRepeatConfig repeat_cfg{};
    repeat_cfg.initial_delay_frames = 3u;
    repeat_cfg.repeat_period_frames = 2u;
    lifter.controller().set_repeat_config(repeat_cfg);
    lifter.controller().set_rumble_decay_step(0.25f);

    check_true(lifter.lift_pad_init(mem, 0x0Fu), "lift_pad_init connects all 4 ports");
    GcPadStateView port0 = GcPadStateView::port0(mem);
    check_true(port0.is_valid(), "Port0 GcPadStateView valid");
    check_true(port0.held() == 0u && port0.trig() == 0u && port0.release() == 0u, "Port0 zeroed after init");

    // ---- 3. Slow (0x0040), Mach (0x0020), Zoom (0x0010), A (0x0100), Start (0x1000) MEM1 Roundtrip ----
    SiPadCtrlRawInput p0_in{};
    p0_in.buttons = static_cast<uint16_t>(kPadBtnSlowL | kPadBtnA);
    p0_in.stick_x = 200u;
    p0_in.stick_y = 128u;
    p0_in.trigger_l = 160u;
    check_true(lifter.controller().set_raw_input(0u, p0_in), "set Port0 Slow+A");

    SiPadCtrlRawInput p1_in{};
    p1_in.buttons = static_cast<uint16_t>(kPadBtnMachR | kPadBtnZoomZ | kPadBtnStart);
    check_true(lifter.controller().set_raw_input(1u, p1_in), "set Port1 Mach+Zoom+Start");

    check_true(lifter.lift_pad_poll_and_process(mem), "poll frame 1");
    check_true(port0.held() == (kPadBtnSlowL | kPadBtnA), "Port0 held Slow|A in MEM1");
    check_true(port0.trig() == (kPadBtnSlowL | kPadBtnA), "Port0 trig Slow|A on frame 1");
    check_true(port0.release() == 0u, "Port0 release 0 on frame 1");
    check_true(mem.read_u16(kAddrRawPadStatusArray) == (kPadBtnSlowL | kPadBtnA), "raw_pad_status_array[0] BE buttons");
    check_true(mem.read_u32(kAddrStagingPadArray + 0x10u) == (kPadBtnSlowL | kPadBtnA), "staging_pad_array[0] held");

    GcPadStateView port1(mem, VjLiftGamePadRumbleHooks::game_pad_slot_addr(1u) + kSlotOffHeld);
    check_true(port1.held() == (kPadBtnMachR | kPadBtnZoomZ | kPadBtnStart), "Port1 held Mach|Zoom|Start");
    check_true(port1.trig() == (kPadBtnMachR | kPadBtnZoomZ | kPadBtnStart), "Port1 trig Mach|Zoom|Start");

    // ---- 4. Repeat & Release Parity Across Subsequent Frames ----
    lifter.controller().set_repeat_config(SiPadCtrlRepeatConfig{3u, 1u});
    check_true(lifter.lift_pad_poll_and_process(mem), "poll frame 2 (still held)");
    check_true(port0.held() == (kPadBtnSlowL | kPadBtnA), "Port0 held persists frame 2");
    check_true(port0.trig() == 0u, "Port0 trig clears on frame 2");

    check_true(lifter.lift_pad_poll_and_process(mem), "poll frame 3 (repeat trigger)");
    check_true((port0.repeat() & kPadBtnSlowL) != 0u && (port0.repeat() & kPadBtnA) != 0u, "Port0 repeat fires on frame 3");

    // Release Slow+A, press Mach+Zoom+Start on Port 0
    p0_in.buttons = static_cast<uint16_t>(kPadBtnMachR | kPadBtnZoomZ | kPadBtnStart);
    check_true(lifter.controller().set_raw_input(0u, p0_in), "switch Port0 to Mach+Zoom+Start");
    check_true(lifter.lift_pad_poll_and_process(mem), "poll frame 4");
    check_true(port0.held() == (kPadBtnMachR | kPadBtnZoomZ | kPadBtnStart), "Port0 held Mach|Zoom|Start");
    check_true(port0.trig() == (kPadBtnMachR | kPadBtnZoomZ | kPadBtnStart), "Port0 trig Mach|Zoom|Start");
    check_true(port0.release() == (kPadBtnSlowL | kPadBtnA), "Port0 release Slow|A");

    // ---- 5. Rumble Motor Activation & Frame Decay (0x800F9A00) ----
    check_true(lifter.request_rumble(0u, SiPadCtrlMotorCmd::Rumble, 2u, true), "start Port0 rumble (2 frames)");
    check_true(lifter.lift_pad_rumble_update(mem), "rumble step 1");
    const uint32_t p0_slot = VjLiftGamePadRumbleHooks::game_pad_slot_addr(0u);
    check_near(mem.read_f32(p0_slot + kSlotOffRumbleIntensity), 1.0f, 1e-4f, "rumble intensity 1.0 while spinning");

    check_true(lifter.lift_pad_rumble_update(mem), "rumble step 2 (duration expires -> stops spinning)");
    check_true(lifter.lift_pad_rumble_update(mem), "rumble step 3 (decays)");
    const float decayed1 = mem.read_f32(p0_slot + kSlotOffRumbleIntensity);
    check_true(decayed1 < 1.0f && decayed1 >= 0.0f, "rumble intensity decays after stop");

    check_true(lifter.request_rumble(0u, SiPadCtrlMotorCmd::StopHard, 0u, true), "StopHard Port0 rumble");
    check_true(lifter.lift_pad_rumble_update(mem), "rumble step after StopHard");
    check_near(mem.read_f32(p0_slot + kSlotOffRumbleIntensity), 0.0f, 1e-5f, "StopHard zeroes rumble intensity immediately");

    // ---- 6. DecompDispatchRegistry Verification ----
    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    check_true(reg.register_known_entry_point(kFnPadInitWrapper, "sub_800F9404"), "reg 0x800F9404");
    check_true(reg.register_known_entry_point(kFnPadPollAndProcess, "sub_800F944C"), "reg 0x800F944C");
    check_true(reg.register_known_entry_point(kFnPadRumbleUpdate, "sub_800F9A00"), "reg 0x800F9A00");
    check_true(lifter.register_hooks(reg), "register 3 pad/rumble hooks");

    LiftPadDispatchCtx dctx{&lifter, &mem};
    int32_t rc = -99;
    check_true(reg.dispatch(kFnPadInitWrapper, &dctx, 0x03u, 0u, rc) && rc == 0, "dispatch 0x800F9404");
    check_true(reg.dispatch(kFnPadPollAndProcess, &dctx, 0u, 0u, rc) && rc == 0, "dispatch 0x800F944C");
    check_true(reg.dispatch(kFnPadRumbleUpdate, &dctx, 0u, 0u, rc) && rc == 0, "dispatch 0x800F9A00");
    check_true(lifter.stats().init_calls >= 2ull && lifter.stats().poll_calls >= 5ull &&
               lifter.stats().rumble_update_calls >= 5ull, "pad/rumble stats tracked");

    std::cout << "test_lift_game_pad_rumble_hooks: PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    return (g_fail == 0) ? 0 : 1;
}
