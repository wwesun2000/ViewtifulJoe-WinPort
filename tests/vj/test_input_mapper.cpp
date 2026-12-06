#include "vj_input_mapper.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", name);
    }
}

void test_stick_deadzone_and_rescaling() {
    using namespace vj::runtime;

    const StickAxes inside = VjInputMapper::apply_radial_deadzone(3000, -3000, 0.15f);
    check(inside.x == 0 && inside.y == 0, "radial deadzone clamps interior noise to zero");

    const StickAxes edge = VjInputMapper::apply_radial_deadzone(4900, 0, 0.15f);
    check(edge.x == 0 && edge.y == 0, "radial deadzone clamps boundary to zero");

    const StickAxes full_right = VjInputMapper::apply_radial_deadzone(32767, 0, 0.15f);
    check(full_right.x == 127 && full_right.y == 0, "radial deadzone rescales full right to +127");

    const StickAxes full_down = VjInputMapper::apply_radial_deadzone(0, -32768, 0.15f);
    check(full_down.x == 0 && full_down.y == -127, "radial deadzone rescales full down to -127");

    const StickAxes mid = VjInputMapper::apply_radial_deadzone(18841, 0, 0.15f);
    check(mid.x >= 62 && mid.x <= 66 && mid.y == 0, "radial deadzone rescales mid-stick smoothly");

    const StickAxes diag = VjInputMapper::apply_radial_deadzone(32767, 32767, 0.15f);
    const double diag_mag = std::hypot(static_cast<double>(diag.x), static_cast<double>(diag.y));
    check(diag.x > 85 && diag.y > 85 && diag_mag <= 128.0, "radial deadzone normalizes diagonal to circular range");
}

void test_trigger_progressive_threshold_vfx() {
    using namespace vj::runtime;

    VjInputMapper mapper;
    KeyboardSample kb{};
    XInputSample pad{};
    pad.connected = true;

    pad.left_trigger = 169u;
    pad.right_trigger = 120u;
    GcPadStatus st_low = mapper.map_frame(pad, kb);
    check(st_low.trigger_left == 169u, "L trigger preserves analog byte below threshold");
    check((st_low.button & gc_button::kL) == 0u, "L trigger below 170 does not latch digital Slow bit");
    check(st_low.trigger_right == 120u, "R trigger preserves analog byte below threshold");
    check((st_low.button & gc_button::kR) == 0u, "R trigger below 170 does not latch digital Mach bit");

    pad.left_trigger = 170u;
    pad.right_trigger = 200u;
    GcPadStatus st_hi = mapper.map_frame(pad, kb);
    check(st_hi.trigger_left == 170u, "L trigger preserves analog byte at threshold");
    check((st_hi.button & gc_button::kL) != 0u, "L trigger >= 170 latches digital L bit (VFX Slow)");
    check(st_hi.trigger_right == 200u, "R trigger preserves analog byte above threshold");
    check((st_hi.button & gc_button::kR) != 0u, "R trigger >= 170 latches digital R bit (VFX Mach Speed)");

    // Linear progressive trigger rescaling with deadzone=15 and saturation=240
    InputMapperSettings prog{};
    prog.trigger_analog_deadzone   = 15u;
    prog.trigger_analog_saturation = 240u;
    mapper.configure(prog);

    check(VjInputMapper::apply_linear_trigger_curve(15u, 15u, 240u) == 0u,
          "linear trigger curve clamps bottom deadzone to 0");
    check(VjInputMapper::apply_linear_trigger_curve(240u, 15u, 240u) == 255u,
          "linear trigger curve saturates top ceiling to 255");
    const uint8_t mid_trig = VjInputMapper::apply_linear_trigger_curve(127u, 15u, 240u);
    check(mid_trig >= 125u && mid_trig <= 129u, "linear trigger curve rescales midpoint monotonically (~127)");

    // Raw 165 with [15..240] -> (150/225)*255 = 170 -> latches Slow!
    pad.left_trigger = 165u;
    pad.right_trigger = 10u;
    const GcPadStatus st_curve = mapper.map_frame(pad, kb);
    check(st_curve.trigger_left == 170u && (st_curve.button & gc_button::kL) != 0u,
          "linear trigger curve feeds scaled analog value into digital Slow latch");
    check(st_curve.trigger_right == 0u && (st_curve.button & gc_button::kR) == 0u,
          "linear trigger curve zeroes resting finger noise below deadzone");
}

void test_xinput_presets_and_pad_serialization() {
    using namespace vj::runtime;

    InputMapperSettings settings{};
    settings.apply_preset(ControlSchemePreset::StandardGc);
    VjInputMapper mapper(settings);

    XInputSample pad{};
    pad.connected = true;
    pad.buttons = static_cast<uint16_t>(
        xinput_button::kA | xinput_button::kY | xinput_button::kRightShoulder | xinput_button::kStart
    );
    pad.thumb_lx = 32767;
    pad.thumb_ry = -32768;
    pad.left_trigger = 255u;

    KeyboardSample kb{};
    const GcPadStatus st = mapper.map_frame(pad, kb);
    check((st.button & gc_button::kA) != 0u, "StandardGc maps XInput A -> GC A");
    check((st.button & gc_button::kY) != 0u, "StandardGc maps XInput Y -> GC Y");
    check((st.button & gc_button::kZ) != 0u, "StandardGc maps XInput RB -> GC Z (Zoom)");
    check((st.button & gc_button::kStart) != 0u, "StandardGc maps XInput Start -> GC Start");
    check((st.button & gc_button::kL) != 0u && st.trigger_left == 255u, "StandardGc maps LT -> GC L");
    check(st.stick_x == 127 && st.substick_y == -127, "StandardGc maps left stick and right C-stick");

    const auto raw = VjInputMapper::serialize_pad_status_be(st);
    check(raw[0] == static_cast<uint8_t>(st.button >> 8u) && raw[1] == static_cast<uint8_t>(st.button & 0xFFu),
          "PADStatus big-endian button serialization matches GC layout");
    const GcPadStatus roundtrip = VjInputMapper::deserialize_pad_status_be(raw);
    check(roundtrip.button == st.button &&
          roundtrip.stick_x == st.stick_x &&
          roundtrip.substick_y == st.substick_y &&
          roundtrip.trigger_left == st.trigger_left &&
          roundtrip.err == 0,
          "PADStatus big-endian round-trip preserves all fields");

    settings.apply_preset(ControlSchemePreset::BumperVfx);
    mapper.configure(settings);
    XInputSample bumper_pad{};
    bumper_pad.connected = true;
    bumper_pad.buttons = static_cast<uint16_t>(xinput_button::kLeftShoulder | xinput_button::kRightShoulder);
    const GcPadStatus st_bumper = mapper.map_frame(bumper_pad, kb);
    check((st_bumper.button & gc_button::kL) != 0u && st_bumper.trigger_left == 255u,
          "BumperVfx maps LB -> GC L + full analog");
    check((st_bumper.button & gc_button::kR) != 0u && st_bumper.trigger_right == 255u,
          "BumperVfx maps RB -> GC R + full analog");
}

void test_keyboard_wasd_jkl_and_vfx_combos() {
    using namespace vj::runtime;

    VjInputMapper mapper;
    XInputSample disconnected{};
    disconnected.connected = false;

    // 1. Full WASD-JKL mapping
    KeyboardSample kb{};
    kb.set_key(vk_code::kW, true);
    kb.set_key(vk_code::kD, true);
    kb.set_key(vk_code::kLShift, true); // Slow (L)
    kb.set_key(vk_code::kL, true);      // Mach Speed (R)
    kb.set_key(vk_code::kJ, true);      // Punch (Y)
    kb.set_key(vk_code::kK, true);      // Kick (X)
    kb.set_key(vk_code::kSpace, true);  // Jump (A)
    kb.set_key(vk_code::kU, true);      // Dodge (B)
    kb.set_key(vk_code::kI, true);      // Zoom (Z)
    kb.set_key(vk_code::kReturn, true); // Start

    const GcPadStatus st = mapper.map_frame(disconnected, kb);
    check(st.stick_x >= 88 && st.stick_x <= 92 && st.stick_y >= 88 && st.stick_y <= 92,
          "Keyboard W+D normalizes diagonal stick to ~(+90, +90)");
    check((st.button & gc_button::kL) != 0u && st.trigger_left == 255u, "Keyboard Shift triggers VFX Slow (L)");
    check((st.button & gc_button::kR) != 0u && st.trigger_right == 255u, "Keyboard L triggers VFX Mach Speed (R)");
    check((st.button & gc_button::kY) != 0u, "Keyboard J triggers Punch (Y)");
    check((st.button & gc_button::kX) != 0u, "Keyboard K triggers Kick (X)");
    check((st.button & gc_button::kA) != 0u, "Keyboard Space triggers Jump (A)");
    check((st.button & gc_button::kB) != 0u, "Keyboard U triggers Dodge (B)");
    check((st.button & gc_button::kZ) != 0u, "Keyboard I triggers Zoom (Z)");
    check((st.button & gc_button::kStart) != 0u, "Keyboard Enter triggers Start");

    // 2. VFX Combo A: Slow(L) + Zoom(Z) + Punch(Y) (Red Hot One Hundred / Slow Zoom Power Attack)
    KeyboardSample kb_sz{};
    kb_sz.set_key(vk_code::kLShift, true);
    kb_sz.set_key(vk_code::kO, true);
    kb_sz.set_key(vk_code::kJ, true);
    const GcPadStatus st_sz = mapper.map_frame(disconnected, kb_sz);
    check((st_sz.button & (gc_button::kL | gc_button::kZ | gc_button::kY)) ==
              (gc_button::kL | gc_button::kZ | gc_button::kY) &&
          st_sz.trigger_left == 255u && st_sz.trigger_right == 0u,
          "Concurrent Slow(L) + Zoom(Z) + Punch(Y) combo preserves all bits without R bleed");

    // 3. VFX Combo B: Mach Speed(R) + Kick(X) + Forward Stick(D)
    KeyboardSample kb_ma{};
    kb_ma.set_key(vk_code::kE, true);
    kb_ma.set_key(vk_code::kK, true);
    kb_ma.set_key(vk_code::kD, true);
    const GcPadStatus st_ma = mapper.map_frame(disconnected, kb_ma);
    check((st_ma.button & (gc_button::kR | gc_button::kX)) == (gc_button::kR | gc_button::kX) &&
          st_ma.trigger_right == 255u && st_ma.trigger_left == 0u && st_ma.stick_x == 127,
          "Concurrent Mach(R) + Kick(X) + Forward combo preserves all bits without L bleed");
}

void test_winmm_joygetposex_fallback_cascade() {
    using namespace vj::runtime;

    VjInputMapper mapper;
    KeyboardSample kb{};

    // 1. Disconnected XInput + connected WinMM HID gamepad with split Z-axis triggers & POV diagonal
    XInputSample x_off{};
    x_off.connected = false;

    WinmmJoySample joy{};
    joy.connected     = true;
    joy.x_pos         = 65535u; // full right -> +127
    joy.y_pos         = 0u;     // WinMM top (0) -> inverted to +127 (up)
    joy.z_as_triggers = true;
    joy.z_pos         = 65535u; // full left trigger (LT = 255 -> Slow)
    joy.buttons       = (1u << 0u) | (1u << 5u); // HID btn0=A, btn5=RB (Zoom)
    joy.pov_centideg  = 4500u;  // Up + Right

    const GcPadStatus st_winmm = mapper.map_frame_with_fallback(x_off, joy, kb);
    check(st_winmm.stick_x > 85 && st_winmm.stick_y > 85,
          "WinMM fallback maps X/Y axes with Y-axis inversion into GC stick");
    check((st_winmm.button & gc_button::kA) != 0u, "WinMM fallback maps HID button 0 -> GC A");
    check((st_winmm.button & gc_button::kZ) != 0u, "WinMM fallback maps HID RB -> GC Z (Zoom)");
    check((st_winmm.button & gc_button::kL) != 0u && st_winmm.trigger_left == 255u,
          "WinMM fallback maps split Z-axis LT -> GC L (Slow)");
    check((st_winmm.button & (gc_button::kUp | gc_button::kRight)) == (gc_button::kUp | gc_button::kRight),
          "WinMM fallback maps POV 4500 centideg -> Dpad Up+Right");

    // 2. When XInput IS connected, XInput takes strict priority over WinMM fallback
    XInputSample x_on{};
    x_on.connected = true;
    x_on.buttons   = xinput_button::kY;
    const GcPadStatus st_prio = mapper.map_frame_with_fallback(x_on, joy, kb);
    check((st_prio.button & gc_button::kY) != 0u && (st_prio.button & gc_button::kA) == 0u,
          "Cascaded mapper prioritizes connected XInput over WinMM fallback");

    // 3. WinMM split Z-axis right trigger (z_pos = 0 -> RT = 255 -> Mach Speed)
    joy.z_pos = 0u;
    const XInputSample conv_rt = VjInputMapper::convert_winmm_joy_to_xinput(joy);
    check(conv_rt.right_trigger == 255u && conv_rt.left_trigger == 0u,
          "WinMM split Z-axis negative deflection maps to right_trigger=255");
}

void test_virtual_pad_override_merge() {
    using namespace vj::runtime;

    VjInputMapper mapper;
    XInputSample pad{};
    pad.connected = true;
    pad.buttons = xinput_button::kA;
    pad.thumb_lx = 32767;

    KeyboardSample kb{};
    VirtualPadOverride ov{};
    ov.active = true;
    ov.button_mask_or = gc_button::kStart;
    ov.override_stick = true;
    ov.stick_x = -64;
    ov.stick_y = 64;
    ov.override_triggers = true;
    ov.trigger_left = 200u;

    const GcPadStatus st = mapper.map_frame(pad, kb, &ov);
    check((st.button & gc_button::kA) != 0u, "Virtual override preserves live XInput A button");
    check((st.button & gc_button::kStart) != 0u, "Virtual override merges injected Start button");
    check((st.button & gc_button::kL) != 0u && st.trigger_left == 200u,
          "Virtual override trigger >= 170 synchronizes digital L bit");
    check(st.stick_x == -64 && st.stick_y == 64, "Virtual override replaces stick axes when enabled");
}

void test_rumble_decay_envelope_and_bounds() {
    using namespace vj::runtime;

    InputMapperSettings settings{};
    settings.enable_vibration = true;
    settings.vibration_strength = 0.8f;
    settings.rumble_decay_per_frame = 0.25f;
    VjInputMapper mapper(settings);

    mapper.set_motor_command(0u, PadMotorCommand::Rumble);
    const XInputRumbleOutput r0 = mapper.step_rumble_frame(0u);
    check(r0.left_motor_speed > 50000u && r0.right_motor_speed > 35000u,
          "PADControlMotor Rumble drives XInput motors scaled by vibration_strength");

    mapper.set_motor_command(0u, PadMotorCommand::Stop);
    const XInputRumbleOutput r1 = mapper.step_rumble_frame(0u);
    const XInputRumbleOutput r2 = mapper.step_rumble_frame(0u);
    const XInputRumbleOutput r3 = mapper.step_rumble_frame(0u);
    const XInputRumbleOutput r4 = mapper.step_rumble_frame(0u);
    check(r1.left_motor_speed < r0.left_motor_speed &&
          r2.left_motor_speed < r1.left_motor_speed &&
          r3.left_motor_speed < r2.left_motor_speed &&
          r4.left_motor_speed == 0u && r4.right_motor_speed == 0u,
          "PADControlMotor Stop decays smoothly to zero over configured frames");

    mapper.set_motor_command(0u, PadMotorCommand::Rumble);
    (void)mapper.step_rumble_frame(0u);
    mapper.set_motor_command(0u, PadMotorCommand::StopHard);
    const XInputRumbleOutput r_hard = mapper.step_rumble_frame(0u);
    check(r_hard.left_motor_speed == 0u && r_hard.right_motor_speed == 0u,
          "PADControlMotor StopHard brakes motors immediately to zero");

    // Out-of-range port & over-unity vibration_strength boundary clamp
    settings.vibration_strength = 3.5f;
    mapper.configure(settings);
    mapper.set_motor_command(99u, PadMotorCommand::Rumble);
    const XInputRumbleOutput r_oob = mapper.step_rumble_frame(99u);
    check(r_oob.left_motor_speed == 0u && r_oob.right_motor_speed == 0u,
          "Out-of-range port returns zero rumble cleanly");

    mapper.set_motor_command(0u, PadMotorCommand::Rumble);
    const XInputRumbleOutput r_max = mapper.step_rumble_frame(0u);
    check(r_max.left_motor_speed == 65535u, "Over-unity vibration_strength clamps cleanly to 65535");

    settings.enable_vibration = false;
    mapper.configure(settings);
    mapper.set_motor_command(0u, PadMotorCommand::Rumble);
    const XInputRumbleOutput r_off = mapper.step_rumble_frame(0u);
    check(r_off.left_motor_speed == 0u && r_off.right_motor_speed == 0u,
          "Disabled vibration suppresses motor output");
}

} // namespace

int main() {
    using Probe = vj::runtime::GamepadProbe;
    Probe xinput, winmm;
    auto now = Probe::Clock::time_point{};
    int probes = 0;
    auto missing = [&] { ++probes; return false; };
    for (int i = 0; i < 100; ++i) {
        xinput.poll(now + std::chrono::milliseconds(i*10), missing);
        winmm.poll(now + std::chrono::milliseconds(i*10), missing);
    }
    check(probes == 2, "Disconnected backends probe once per second, independently");
    now += std::chrono::seconds(1);
    auto connected = [&] { ++probes; return true; };
    check(xinput.poll(now, connected) && xinput.poll(now, connected), "Hotplug and connected polling");
    xinput.poll(now, missing);
    xinput.poll(now, missing);
    check(probes == 5, "Unplug restarts the retry interval");
    test_stick_deadzone_and_rescaling();
    test_trigger_progressive_threshold_vfx();
    test_xinput_presets_and_pad_serialization();
    test_keyboard_wasd_jkl_and_vfx_combos();
    test_winmm_joygetposex_fallback_cascade();
    test_virtual_pad_override_merge();
    test_rumble_decay_envelope_and_bounds();

    std::printf("[test_input_mapper] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
