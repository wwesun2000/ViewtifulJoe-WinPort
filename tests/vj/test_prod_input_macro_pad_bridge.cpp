#include "runtime/vj_prod_input_macro_pad_bridge.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

uint32_t read_be32(const std::vector<uint8_t>& mem1, uint32_t vaddr) {
    const size_t off = static_cast<size_t>(vaddr - vj::runtime::prod_input_anchors::kMem1CachedBase);
    return (static_cast<uint32_t>(mem1[off]) << 24u) |
           (static_cast<uint32_t>(mem1[off + 1u]) << 16u) |
           (static_cast<uint32_t>(mem1[off + 2u]) << 8u) |
           static_cast<uint32_t>(mem1[off + 3u]);
}

float read_be_f32(const std::vector<uint8_t>& mem1, uint32_t vaddr) {
    const uint32_t bits = read_be32(mem1, vaddr);
    float val = 0.0f;
    std::memcpy(&val, &bits, sizeof(val));
    return val;
}

} // namespace

int main() {
    using namespace vj::runtime;
    using namespace vj::runtime::prod_input_anchors;

    // 1. Verified lis 0x8027 + signed displacement address resolution
    VJ_CHECK(VjProdInputMacroPadBridge::resolve_ppc_lis_signed_disp(kPort0LisHigh16, kPort0HeldSignedDisp) == 0x8026F7B4u);
    VJ_CHECK(VjProdInputMacroPadBridge::resolve_ppc_lis_signed_disp(kPort0LisHigh16, kPort0TrigSignedDisp) == 0x8026F7B8u);
    VJ_CHECK(VjProdInputMacroPadBridge::resolve_ppc_lis_signed_disp(kPort0LisHigh16, kPort0ReleaseSignedDisp) == 0x8026F7BCu);
    VJ_CHECK(VjProdInputMacroPadBridge::resolve_ppc_lis_signed_disp(kPort0LisHigh16, kPort0RepeatSignedDisp) == 0x8026F7C0u);

    // Allocate 3 MB MEM1 test buffer covering 0x80000000..0x802FFFFF
    std::vector<uint8_t> mem1(0x300000u, 0u);

    ProdInputCurveConfig cfg{};
    cfg.left_stick_deadzone    = 0.15f;
    cfg.stick_response_gamma   = 1.25f;
    cfg.rumble_decay_per_frame = 0.25f;
    VjProdInputMacroPadBridge bridge(cfg);

    // 2. 4-Port polling bitmask & std::popcount verification
    {
        std::array<ProdInputPortSample, kSiPadCtrlPortCount> samples{};
        samples[0].connected = true;
        samples[0].xinput.connected = true;
        samples[0].xinput.buttons   = kXiA;
        samples[2].connected = true;
        samples[2].xinput.connected = true;
        samples[2].xinput.buttons   = kXiStart;

        const auto out = bridge.step_frame(samples, mem1);
        VJ_CHECK(out.polled_port_mask == 0x05u); // bits 0 and 2
        VJ_CHECK(out.connected_ports == static_cast<uint8_t>(std::popcount(out.polled_port_mask)));
        VJ_CHECK(out.connected_ports == 2u);
        VJ_CHECK(out.mem1_synced);
        VJ_CHECK(out.ports[0].connected && !out.ports[1].connected && out.ports[2].connected && !out.ports[3].connected);
        VJ_CHECK((out.ports[0].edges.held & kGcA) != 0u);
        VJ_CHECK((out.ports[0].edges.trig & kGcA) != 0u);
        VJ_CHECK((out.ports[2].edges.held & kGcStart) != 0u);

        // Verify MEM1 Port 0 held/trig at 0x8026F7B4 / 0x8026F7B8
        VJ_CHECK(read_be32(mem1, 0x8026F7B4u) == kGcA);
        VJ_CHECK(read_be32(mem1, 0x8026F7B8u) == kGcA);
        // Verify MEM1 Port 2 held at 0x8026F7A0 + 2*0xB8 + 0x14
        VJ_CHECK(read_be32(mem1, kAddrGamePadArray + 2u * kGamePadStride + kSlotOffHeld) == kGcStart);
    }

    // 3. Toggle Slow / Mach mutual exclusion + Zoom toggle + 1-key Zoom+Slow macro
    {
        ProdInputMacroProfile mp{};
        mp.name                    = "toggle_vfx";
        mp.slow_mode               = ProdVfxLatchMode::Toggle;
        mp.mach_mode               = ProdVfxLatchMode::Toggle;
        mp.zoom_mode               = ProdVfxLatchMode::Toggle;
        mp.enable_zoom_slow_onekey = true;
        mp.slow_and_mach_mutually_ex = true;
        VJ_CHECK(bridge.set_port_macro_profile(0u, mp));
        VJ_CHECK(!bridge.set_port_macro_profile(5u, mp));

        std::array<ProdInputPortSample, kSiPadCtrlPortCount> samples{};
        samples[0].connected = true;
        samples[0].xinput.connected = true;

        // Press LT (Slow) -> latches Slow ON
        samples[0].xinput.left_trigger = 220u;
        auto f1 = bridge.step_frame(samples, mem1);
        VJ_CHECK(f1.ports[0].latches.slow_latched);
        VJ_CHECK((f1.ports[0].clamped_status.buttons & kGcL) != 0u);

        // Release LT -> Slow stays ON due to Toggle mode
        samples[0].xinput.left_trigger = 0u;
        auto f2 = bridge.step_frame(samples, mem1);
        VJ_CHECK(f2.ports[0].latches.slow_latched);
        VJ_CHECK((f2.ports[0].clamped_status.buttons & kGcL) != 0u);

        // Press RT (Mach) -> latches Mach ON and mutually excludes Slow OFF
        samples[0].xinput.right_trigger = 230u;
        auto f3 = bridge.step_frame(samples, mem1);
        VJ_CHECK(f3.ports[0].latches.mach_latched);
        VJ_CHECK(!f3.ports[0].latches.slow_latched);
        VJ_CHECK((f3.ports[0].clamped_status.buttons & kGcR) != 0u);
        VJ_CHECK((f3.ports[0].clamped_status.buttons & kGcL) == 0u);

        // Release RT, tap RB (Zoom) -> latches Zoom ON
        samples[0].xinput.right_trigger = 0u;
        samples[0].xinput.buttons       = kXiRightShoulder;
        auto f4 = bridge.step_frame(samples, mem1);
        VJ_CHECK(f4.ports[0].latches.zoom_latched);
        VJ_CHECK((f4.ports[0].clamped_status.buttons & kGcZ) != 0u);

        // 1-key Zoom+Slow combo overrides Mach and engages L+Z
        samples[0].xinput.buttons       = 0u;
        samples[0].macro_zoom_slow_pressed = true;
        auto f5 = bridge.step_frame(samples, mem1);
        VJ_CHECK((f5.ports[0].clamped_status.buttons & (kGcL | kGcZ)) == (kGcL | kGcZ));
        VJ_CHECK((f5.ports[0].clamped_status.buttons & kGcR) == 0u);
    }

    // 4. Radial deadzone, curve gamma, and Dolphin octagonal PADClamp
    {
        int8_t sx = 0, sy = 0;
        // Inside 15 percent deadzone -> (0, 0)
        VjProdInputMacroPadBridge::apply_stick_curve(3000, -2000, 0.15f, 1.25f, sx, sy);
        VJ_CHECK(sx == 0 && sy == 0);

        // Full diagonal (32767, 32767) -> octagonal clamp must bound diagonal to <= (xy_stick - min_stick) = 25
        int8_t ox = 127;
        int8_t oy = 127;
        VjProdInputMacroPadBridge::clamp_stick_octagonal(ox, oy, 72, 40, 15);
        VJ_CHECK(ox > 0 && oy > 0);
        VJ_CHECK(ox <= 25 && oy <= 25);

        // Cardinal right (127, 0) -> clamped to (max_stick - min_stick) = 57
        int8_t cx = 127;
        int8_t cy = 0;
        VjProdInputMacroPadBridge::clamp_stick_octagonal(cx, cy, 72, 40, 15);
        VJ_CHECK(cx == 57 && cy == 0);

        // Keyboard WASD + J/K/L/U/O/I mapping
        std::array<ProdInputPortSample, kSiPadCtrlPortCount> kb_samples{};
        kb_samples[1].connected = true;
        kb_samples[1].keyboard.set_key(kVkW, true);
        kb_samples[1].keyboard.set_key(kVkD, true);
        kb_samples[1].keyboard.set_key(kVkJ, true);
        kb_samples[1].keyboard.set_key(kVkK, true);
        auto fk = bridge.step_frame(kb_samples, mem1);
        VJ_CHECK(fk.polled_port_mask == 0x02u);
        VJ_CHECK(fk.connected_ports == 1u);
        VJ_CHECK((fk.ports[1].clamped_status.buttons & (kGcA | kGcY)) == (kGcA | kGcY));
        VJ_CHECK(fk.ports[1].clamped_status.stick_x > 0 && fk.ports[1].clamped_status.stick_y > 0);
        VJ_CHECK(fk.ports[1].clamped_status.stick_x <= 25 && fk.ports[1].clamped_status.stick_y <= 25);
    }

    // 5. MEM1 Rumble motor active duration, decay envelope, and StopHard
    {
        std::array<ProdInputPortSample, kSiPadCtrlPortCount> samples{};
        samples[0].connected = true;
        VJ_CHECK(bridge.request_rumble(0u, SiPadCtrlMotorCmd::Rumble, 2u));

        // Frame 1: spinning, remaining 1, intensity 1.0
        auto r1 = bridge.step_frame(samples, mem1);
        VJ_CHECK(r1.ports[0].motor.motor_spinning);
        VJ_CHECK(r1.ports[0].motor.remaining_frames == 1u);
        VJ_CHECK(std::fabs(read_be_f32(mem1, kAddrGamePadArray + kSlotOffRumbleIntensity) - 1.0f) < 1e-4f);

        // Frame 2: duration expires, transitions to Stop, intensity still 1.0 on expiration frame
        auto r2 = bridge.step_frame(samples, mem1);
        VJ_CHECK(!r2.ports[0].motor.motor_spinning);
        VJ_CHECK(r2.ports[0].motor.remaining_frames == 0u);

        // Frame 3..6: smooth decay 0.75 -> 0.50 -> 0.25 -> 0.0
        auto r3 = bridge.step_frame(samples, mem1);
        VJ_CHECK(std::fabs(r3.ports[0].motor.intensity - 0.75f) < 1e-4f);
        VJ_CHECK(std::fabs(read_be_f32(mem1, kAddrGamePadArray + kSlotOffRumbleIntensity) - 0.75f) < 1e-4f);

        auto r4 = bridge.step_frame(samples, mem1);
        VJ_CHECK(std::fabs(r4.ports[0].motor.intensity - 0.50f) < 1e-4f);

        // StopHard immediately zeros intensity
        VJ_CHECK(bridge.request_rumble(0u, SiPadCtrlMotorCmd::StopHard, 0u));
        auto r5 = bridge.step_frame(samples, mem1);
        VJ_CHECK(r5.ports[0].motor.intensity == 0.0f);
        VJ_CHECK(r5.ports[0].motor.hard_stops == 1ull);
        VJ_CHECK(read_be_f32(mem1, kAddrGamePadArray + kSlotOffRumbleIntensity) == 0.0f);
    }

    std::cout << "test_prod_input_macro_pad_bridge: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
