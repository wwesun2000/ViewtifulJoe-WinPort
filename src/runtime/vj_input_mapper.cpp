#include "vj_input_mapper.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace vj::runtime {

namespace {

constexpr float kAxisMaxPositive = 32767.0f;
constexpr float kAxisMaxNegative = 32768.0f;

float normalize_i16_axis(int16_t v) noexcept {
    if (v >= 0) {
        return static_cast<float>(v) / kAxisMaxPositive;
    }
    return static_cast<float>(v) / kAxisMaxNegative;
}

int8_t clamp_i8_axis(float value, int8_t max_output) noexcept {
    const float limit = static_cast<float>(max_output > 0 ? max_output : 127);
    const float clamped = std::clamp(value, -limit, limit);
    return static_cast<int8_t>(std::lround(clamped));
}

int16_t winmm_u16_to_i16(uint32_t raw_u16, bool invert) noexcept {
    const int32_t clamped = static_cast<int32_t>(std::min<uint32_t>(raw_u16, 65535u));
    int32_t centered = clamped - 32768;
    if (invert) {
        centered = -centered;
    }
    return static_cast<int16_t>(std::clamp<int32_t>(centered, -32768, 32767));
}

XboxInputSource clamp_xbox_source(int raw, XboxInputSource fallback) noexcept {
    if (raw >= static_cast<int>(XboxInputSource::None) &&
        raw <= static_cast<int>(XboxInputSource::DpadRight)) {
        return static_cast<XboxInputSource>(raw);
    }
    return fallback;
}

GuideActionTarget clamp_guide_target(int raw) noexcept {
    if (raw >= static_cast<int>(GuideActionTarget::Disabled) &&
        raw <= static_cast<int>(GuideActionTarget::GcB)) {
        return static_cast<GuideActionTarget>(raw);
    }
    return GuideActionTarget::GcStart;
}

#ifdef _WIN32
struct RawXInputGamepad {
    WORD  wButtons;
    BYTE  bLeftTrigger;
    BYTE  bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
};

struct RawXInputState {
    DWORD            dwPacketNumber;
    RawXInputGamepad Gamepad;
};

using FnXInputGetState = DWORD (WINAPI*)(DWORD, RawXInputState*);
using FnJoyGetPosEx    = MMRESULT (WINAPI*)(UINT, LPJOYINFOEX);

FnXInputGetState resolve_xinput_get_state() noexcept {
    static const auto fn = []() -> FnXInputGetState {
        for (const char* name : {"xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll"}) {
            if (HMODULE mod = LoadLibraryA(name)) {
                auto proc = reinterpret_cast<FnXInputGetState>(GetProcAddress(mod, "XInputGetState"));
                if (proc) return proc;
                FreeLibrary(mod);
            }
        }
        return nullptr;
    }();
    return fn;
}

FnJoyGetPosEx resolve_winmm_joy_get_pos_ex() noexcept {
    static const auto fn = []() -> FnJoyGetPosEx {
        if (HMODULE mod = LoadLibraryA("winmm.dll")) {
            auto proc = reinterpret_cast<FnJoyGetPosEx>(GetProcAddress(mod, "joyGetPosEx"));
            if (proc) return proc;
            FreeLibrary(mod);
        }
        return nullptr;
    }();
    return fn;
}
#endif

} // namespace

void InputMapperSettings::apply_preset(ControlSchemePreset p) noexcept {
    preset = p;
    switch (p) {
    case ControlSchemePreset::StandardGc:
        bind_gc_a     = XboxInputSource::BtnA;
        bind_gc_b     = XboxInputSource::BtnB;
        bind_gc_x     = XboxInputSource::BtnX;
        bind_gc_y     = XboxInputSource::BtnY;
        bind_gc_l     = XboxInputSource::TriggerLT;
        bind_gc_r     = XboxInputSource::TriggerRT;
        bind_gc_z     = XboxInputSource::BtnRB;
        bind_gc_start = XboxInputSource::BtnStart;
        break;
    case ControlSchemePreset::BumperVfx:
        bind_gc_a     = XboxInputSource::BtnA;
        bind_gc_b     = XboxInputSource::BtnB;
        bind_gc_x     = XboxInputSource::BtnX;
        bind_gc_y     = XboxInputSource::BtnY;
        bind_gc_l     = XboxInputSource::BtnLB;
        bind_gc_r     = XboxInputSource::BtnRB;
        bind_gc_z     = XboxInputSource::TriggerRT;
        bind_gc_start = XboxInputSource::BtnStart;
        break;
    case ControlSchemePreset::ClassicAction:
        bind_gc_a     = XboxInputSource::BtnA;
        bind_gc_b     = XboxInputSource::BtnB;
        bind_gc_x     = XboxInputSource::BtnY;
        bind_gc_y     = XboxInputSource::BtnX;
        bind_gc_l     = XboxInputSource::TriggerLT;
        bind_gc_r     = XboxInputSource::TriggerRT;
        bind_gc_z     = XboxInputSource::BtnRB;
        bind_gc_start = XboxInputSource::BtnStart;
        break;
    }
}

InputMapperSettings InputMapperSettings::from_runtime_config(const RuntimeConfig& cfg) noexcept {
    InputMapperSettings s{};
    const int preset_clamped = std::clamp(cfg.control_scheme_preset, 0, 2);
    s.apply_preset(static_cast<ControlSchemePreset>(preset_clamped));

    s.left_stick_deadzone  = std::clamp(cfg.left_stick_deadzone, 0.0f, 0.90f);
    s.right_stick_deadzone = std::clamp(cfg.right_stick_deadzone, 0.0f, 0.90f);

    // Keep digital L/R latch at >= 170 by default for reliable VFX Slow / Mach Speed
    // while allowing higher user-configured thresholds to take effect.
    const int cfg_thresh = static_cast<int>(std::lround(std::clamp(cfg.trigger_threshold, 0.0f, 1.0f) * 255.0f));
    s.trigger_digital_threshold = static_cast<uint8_t>(
        std::max(static_cast<int>(kDefaultTriggerDigitalThreshold), std::clamp(cfg_thresh, 0, 255))
    );

    s.enable_vibration   = cfg.enable_vibration;
    s.vibration_strength = std::clamp(cfg.vibration_strength, 0.0f, 1.0f);

    s.bind_gc_a         = clamp_xbox_source(cfg.bind_gc_a, s.bind_gc_a);
    s.bind_gc_b         = clamp_xbox_source(cfg.bind_gc_b, s.bind_gc_b);
    s.bind_gc_x         = clamp_xbox_source(cfg.bind_gc_x, s.bind_gc_x);
    s.bind_gc_y         = clamp_xbox_source(cfg.bind_gc_y, s.bind_gc_y);
    s.bind_gc_l         = clamp_xbox_source(cfg.bind_gc_l, s.bind_gc_l);
    s.bind_gc_r         = clamp_xbox_source(cfg.bind_gc_r, s.bind_gc_r);
    s.bind_gc_z         = clamp_xbox_source(cfg.bind_gc_z, s.bind_gc_z);
    s.bind_gc_start     = clamp_xbox_source(cfg.bind_gc_start, s.bind_gc_start);
    s.bind_guide_target = clamp_guide_target(cfg.bind_guide_target);
    return s;
}

VjInputMapper::VjInputMapper(const InputMapperSettings& settings) noexcept
    : settings_(settings) {}

void VjInputMapper::configure(const InputMapperSettings& settings) noexcept {
    settings_ = settings;
    settings_.left_stick_deadzone    = std::clamp(settings_.left_stick_deadzone, 0.0f, 0.95f);
    settings_.right_stick_deadzone   = std::clamp(settings_.right_stick_deadzone, 0.0f, 0.95f);
    settings_.vibration_strength     = std::clamp(settings_.vibration_strength, 0.0f, 1.0f);
    settings_.rumble_decay_per_frame = std::clamp(settings_.rumble_decay_per_frame, 0.01f, 1.0f);
    if (settings_.trigger_analog_saturation <= settings_.trigger_analog_deadzone) {
        settings_.trigger_analog_deadzone   = 0u;
        settings_.trigger_analog_saturation = 255u;
    }
}

void VjInputMapper::configure_from_runtime_config(const RuntimeConfig& cfg) noexcept {
    configure(InputMapperSettings::from_runtime_config(cfg));
}

StickAxes VjInputMapper::apply_radial_deadzone(
    int16_t raw_x,
    int16_t raw_y,
    float deadzone_norm,
    int8_t max_output
) noexcept {
    const float dz = std::clamp(deadzone_norm, 0.0f, 0.95f);
    const float nx = normalize_i16_axis(raw_x);
    const float ny = normalize_i16_axis(raw_y);
    const float mag = std::hypot(nx, ny);

    if (mag <= dz || mag <= 1e-6f) {
        return StickAxes{0, 0};
    }

    const float denom = 1.0f - dz;
    const float scaled_mag = std::clamp((mag - dz) / denom, 0.0f, 1.0f);
    const float inv_mag = 1.0f / mag;
    const float limit = static_cast<float>(max_output > 0 ? max_output : 127);

    StickAxes out{};
    out.x = clamp_i8_axis((nx * inv_mag) * scaled_mag * limit, max_output);
    out.y = clamp_i8_axis((ny * inv_mag) * scaled_mag * limit, max_output);
    return out;
}

uint8_t VjInputMapper::apply_linear_trigger_curve(
    uint8_t raw_value,
    uint8_t deadzone_raw,
    uint8_t saturation_raw
) noexcept {
    if (deadzone_raw == 0u && saturation_raw == 255u) {
        return raw_value;
    }
    if (saturation_raw <= deadzone_raw) {
        return raw_value;
    }
    if (raw_value <= deadzone_raw) {
        return 0u;
    }
    if (raw_value >= saturation_raw) {
        return 255u;
    }
    const uint32_t span = static_cast<uint32_t>(saturation_raw - deadzone_raw);
    const uint32_t num  = static_cast<uint32_t>(raw_value - deadzone_raw) * 255u + (span / 2u);
    return static_cast<uint8_t>(std::min<uint32_t>(255u, num / span));
}

XInputSample VjInputMapper::convert_winmm_joy_to_xinput(const WinmmJoySample& joy) noexcept {
    XInputSample out{};
    if (!joy.connected) {
        return out;
    }
    out.connected = true;

    // Left stick: WinMM Y-axis is 0=up, 65535=down -> invert to match XInput Y-up
    out.thumb_lx = winmm_u16_to_i16(joy.x_pos, false);
    out.thumb_ly = winmm_u16_to_i16(joy.y_pos, true);

    // Right stick or split analog triggers
    if (joy.z_as_triggers && joy.has_z_axis) {
        const int32_t z_delta = static_cast<int32_t>(std::min<uint32_t>(joy.z_pos, 65535u)) - 32768;
        if (z_delta > 0) {
            out.left_trigger = static_cast<uint8_t>(std::min<int32_t>(255, (z_delta * 255) / 32767));
        } else if (z_delta < 0) {
            out.right_trigger = static_cast<uint8_t>(std::min<int32_t>(255, ((-z_delta) * 255) / 32768));
        }
        if (joy.has_r_axis) {
            out.thumb_rx = winmm_u16_to_i16(joy.u_pos, false);
            out.thumb_ry = winmm_u16_to_i16(joy.r_pos, true);
        }
    } else {
        if (joy.has_z_axis) {
            out.thumb_rx = winmm_u16_to_i16(joy.z_pos, false);
        }
        if (joy.has_r_axis) {
            out.thumb_ry = winmm_u16_to_i16(joy.r_pos, true);
        }
    }

    // Standard 12-button USB HID gamepad bit mapping (DirectInput/WinMM convention)
    const uint32_t b = joy.buttons;
    if ((b & (1u << 0u)) != 0u) { out.buttons |= xinput_button::kA; }
    if ((b & (1u << 1u)) != 0u) { out.buttons |= xinput_button::kB; }
    if ((b & (1u << 2u)) != 0u) { out.buttons |= xinput_button::kX; }
    if ((b & (1u << 3u)) != 0u) { out.buttons |= xinput_button::kY; }
    if ((b & (1u << 4u)) != 0u) { out.buttons |= xinput_button::kLeftShoulder; }
    if ((b & (1u << 5u)) != 0u) { out.buttons |= xinput_button::kRightShoulder; }
    if ((b & (1u << 6u)) != 0u) {
        out.buttons |= xinput_button::kBack;
        if (!joy.z_as_triggers && out.left_trigger == 0u) {
            out.left_trigger = 255u;
        }
    }
    if ((b & (1u << 7u)) != 0u) {
        out.buttons |= xinput_button::kStart;
        if (!joy.z_as_triggers && out.right_trigger == 0u) {
            out.right_trigger = 255u;
        }
    }
    if ((b & (1u << 8u)) != 0u)  { out.buttons |= xinput_button::kBack; }
    if ((b & (1u << 9u)) != 0u)  { out.buttons |= xinput_button::kStart; }
    if ((b & (1u << 10u)) != 0u) { out.buttons |= xinput_button::kLeftThumb; }
    if ((b & (1u << 11u)) != 0u) { out.buttons |= xinput_button::kRightThumb; }

    // POV hat (centidegrees: 0=Up, 9000=Right, 18000=Down, 27000=Left, 0xFFFF=centered)
    if (joy.pov_centideg < 36000u) {
        const uint32_t deg = joy.pov_centideg;
        if (deg <= 4500u || deg >= 31500u)  { out.buttons |= xinput_button::kDpadUp; }
        if (deg >= 4500u && deg <= 13500u)  { out.buttons |= xinput_button::kDpadRight; }
        if (deg >= 13500u && deg <= 22500u) { out.buttons |= xinput_button::kDpadDown; }
        if (deg >= 22500u && deg <= 31500u) { out.buttons |= xinput_button::kDpadLeft; }
    }

    return out;
}

bool VjInputMapper::poll_winmm_joystick(uint32_t joy_index, WinmmJoySample& out_sample) noexcept {
    out_sample = WinmmJoySample{};
#ifdef _WIN32
    FnJoyGetPosEx fn = resolve_winmm_joy_get_pos_ex();
    if (fn == nullptr || joy_index >= 16u) {
        return false;
    }
    JOYINFOEX info{};
    info.dwSize  = sizeof(JOYINFOEX);
    info.dwFlags = JOY_RETURNALL;
    if (fn(static_cast<UINT>(joy_index), &info) != JOYERR_NOERROR) {
        return false;
    }
    out_sample.connected    = true;
    out_sample.x_pos        = info.dwXpos;
    out_sample.y_pos        = info.dwYpos;
    out_sample.z_pos        = info.dwZpos;
    out_sample.r_pos        = info.dwRpos;
    out_sample.u_pos        = info.dwUpos;
    out_sample.v_pos        = info.dwVpos;
    out_sample.buttons      = info.dwButtons;
    out_sample.pov_centideg = info.dwPOV;
    return true;
#else
    (void)joy_index;
    return false;
#endif
}

XInputSample VjInputMapper::poll_cascaded_gamepad(
    uint32_t port,
    bool enable_xinput,
    bool enable_winmm_fallback
) noexcept {
    XInputSample sample{};
#ifdef _WIN32
    if (port >= kMaxPorts) return sample;
    static thread_local std::array<GamepadProbe, kMaxPorts> xinput_probes{}, winmm_probes{};
    const auto now = GamepadProbe::Clock::now();
    if (enable_xinput && xinput_probes[port].poll(now, [&] {
        FnXInputGetState fn = resolve_xinput_get_state();
        if (fn != nullptr) {
            RawXInputState raw{};
            if (fn(static_cast<DWORD>(port), &raw) == ERROR_SUCCESS) {
                sample.connected     = true;
                sample.buttons       = raw.Gamepad.wButtons;
                sample.left_trigger  = raw.Gamepad.bLeftTrigger;
                sample.right_trigger = raw.Gamepad.bRightTrigger;
                sample.thumb_lx      = raw.Gamepad.sThumbLX;
                sample.thumb_ly      = raw.Gamepad.sThumbLY;
                sample.thumb_rx      = raw.Gamepad.sThumbRX;
                sample.thumb_ry      = raw.Gamepad.sThumbRY;
                return true;
            }
        }
        return false;
    })) return sample;
    if (enable_winmm_fallback) {
        WinmmJoySample joy{};
        if (winmm_probes[port].poll(now, [&] { return poll_winmm_joystick(port, joy); })) {
            return convert_winmm_joy_to_xinput(joy);
        }
    }
#else
    (void)port;
    (void)enable_xinput;
    (void)enable_winmm_fallback;
#endif
    return sample;
}

std::array<uint8_t, 12u> VjInputMapper::serialize_pad_status_be(const GcPadStatus& st) noexcept {
    std::array<uint8_t, 12u> raw{};
    raw[0]  = static_cast<uint8_t>((st.button >> 8u) & 0xFFu);
    raw[1]  = static_cast<uint8_t>(st.button & 0xFFu);
    raw[2]  = static_cast<uint8_t>(st.stick_x);
    raw[3]  = static_cast<uint8_t>(st.stick_y);
    raw[4]  = static_cast<uint8_t>(st.substick_x);
    raw[5]  = static_cast<uint8_t>(st.substick_y);
    raw[6]  = st.trigger_left;
    raw[7]  = st.trigger_right;
    raw[8]  = st.analog_a;
    raw[9]  = st.analog_b;
    raw[10] = static_cast<uint8_t>(st.err);
    raw[11] = st.reserved;
    return raw;
}

GcPadStatus VjInputMapper::deserialize_pad_status_be(const std::array<uint8_t, 12u>& raw) noexcept {
    GcPadStatus st{};
    st.button        = static_cast<uint16_t>((static_cast<uint16_t>(raw[0]) << 8u) | raw[1]);
    st.stick_x       = static_cast<int8_t>(raw[2]);
    st.stick_y       = static_cast<int8_t>(raw[3]);
    st.substick_x    = static_cast<int8_t>(raw[4]);
    st.substick_y    = static_cast<int8_t>(raw[5]);
    st.trigger_left  = raw[6];
    st.trigger_right = raw[7];
    st.analog_a      = raw[8];
    st.analog_b      = raw[9];
    st.err           = static_cast<int8_t>(raw[10]);
    st.reserved      = raw[11];
    return st;
}

bool VjInputMapper::is_xbox_source_active(const XInputSample& xinput, XboxInputSource src) const noexcept {
    const uint16_t b = xinput.buttons;
    switch (src) {
    case XboxInputSource::None:      return false;
    case XboxInputSource::BtnA:      return (b & xinput_button::kA) != 0u;
    case XboxInputSource::BtnB:      return (b & xinput_button::kB) != 0u;
    case XboxInputSource::BtnX:      return (b & xinput_button::kX) != 0u;
    case XboxInputSource::BtnY:      return (b & xinput_button::kY) != 0u;
    case XboxInputSource::BtnLB:     return (b & xinput_button::kLeftShoulder) != 0u;
    case XboxInputSource::BtnRB:     return (b & xinput_button::kRightShoulder) != 0u;
    case XboxInputSource::TriggerLT:
        return apply_linear_trigger_curve(xinput.left_trigger, settings_.trigger_analog_deadzone, settings_.trigger_analog_saturation)
               >= settings_.trigger_digital_threshold;
    case XboxInputSource::TriggerRT:
        return apply_linear_trigger_curve(xinput.right_trigger, settings_.trigger_analog_deadzone, settings_.trigger_analog_saturation)
               >= settings_.trigger_digital_threshold;
    case XboxInputSource::BtnBack:   return (b & xinput_button::kBack) != 0u;
    case XboxInputSource::BtnStart:  return (b & xinput_button::kStart) != 0u;
    case XboxInputSource::BtnGuide:  return (b & xinput_button::kGuide) != 0u;
    case XboxInputSource::BtnLStick: return (b & xinput_button::kLeftThumb) != 0u;
    case XboxInputSource::BtnRStick: return (b & xinput_button::kRightThumb) != 0u;
    case XboxInputSource::DpadUp:    return (b & xinput_button::kDpadUp) != 0u;
    case XboxInputSource::DpadDown:  return (b & xinput_button::kDpadDown) != 0u;
    case XboxInputSource::DpadLeft:  return (b & xinput_button::kDpadLeft) != 0u;
    case XboxInputSource::DpadRight: return (b & xinput_button::kDpadRight) != 0u;
    }
    return false;
}

uint8_t VjInputMapper::sample_xbox_trigger_analog(const XInputSample& xinput, XboxInputSource src) const noexcept {
    if (src == XboxInputSource::TriggerLT) {
        return apply_linear_trigger_curve(
            xinput.left_trigger, settings_.trigger_analog_deadzone, settings_.trigger_analog_saturation
        );
    }
    if (src == XboxInputSource::TriggerRT) {
        return apply_linear_trigger_curve(
            xinput.right_trigger, settings_.trigger_analog_deadzone, settings_.trigger_analog_saturation
        );
    }
    return is_xbox_source_active(xinput, src) ? 255u : 0u;
}

uint16_t VjInputMapper::guide_target_to_gc_button(GuideActionTarget target) noexcept {
    switch (target) {
    case GuideActionTarget::Disabled: return 0u;
    case GuideActionTarget::GcStart:  return gc_button::kStart;
    case GuideActionTarget::GcZ:      return gc_button::kZ;
    case GuideActionTarget::GcY:      return gc_button::kY;
    case GuideActionTarget::GcX:      return gc_button::kX;
    case GuideActionTarget::GcL:      return gc_button::kL;
    case GuideActionTarget::GcR:      return gc_button::kR;
    case GuideActionTarget::GcA:      return gc_button::kA;
    case GuideActionTarget::GcB:      return gc_button::kB;
    }
    return 0u;
}

GcPadStatus VjInputMapper::map_frame(
    const XInputSample& xinput,
    const KeyboardSample& keyboard,
    const VirtualPadOverride* virtual_override
) const noexcept {
    GcPadStatus out{};
    out.err = 0;

    // 1. XInput (or cascaded WinMM) controller mapping
    if (xinput.connected) {
        if ((xinput.buttons & xinput_button::kDpadUp) != 0u)    { out.button |= gc_button::kUp; }
        if ((xinput.buttons & xinput_button::kDpadDown) != 0u)  { out.button |= gc_button::kDown; }
        if ((xinput.buttons & xinput_button::kDpadLeft) != 0u)  { out.button |= gc_button::kLeft; }
        if ((xinput.buttons & xinput_button::kDpadRight) != 0u) { out.button |= gc_button::kRight; }

        if (is_xbox_source_active(xinput, settings_.bind_gc_a))     { out.button |= gc_button::kA; }
        if (is_xbox_source_active(xinput, settings_.bind_gc_b))     { out.button |= gc_button::kB; }
        if (is_xbox_source_active(xinput, settings_.bind_gc_x))     { out.button |= gc_button::kX; }
        if (is_xbox_source_active(xinput, settings_.bind_gc_y))     { out.button |= gc_button::kY; }
        if (is_xbox_source_active(xinput, settings_.bind_gc_z))     { out.button |= gc_button::kZ; }
        if (is_xbox_source_active(xinput, settings_.bind_gc_start)) { out.button |= gc_button::kStart; }

        if ((xinput.buttons & xinput_button::kGuide) != 0u) {
            out.button |= guide_target_to_gc_button(settings_.bind_guide_target);
        }

        // Preserve full 0..255 progressive analog trigger bytes and synchronize digital L/R bits at >= threshold
        out.trigger_left  = sample_xbox_trigger_analog(xinput, settings_.bind_gc_l);
        out.trigger_right = sample_xbox_trigger_analog(xinput, settings_.bind_gc_r);
        if (out.trigger_left >= settings_.trigger_digital_threshold) {
            out.button |= gc_button::kL;
        }
        if (out.trigger_right >= settings_.trigger_digital_threshold) {
            out.button |= gc_button::kR;
        }

        const StickAxes left_stick = apply_radial_deadzone(
            xinput.thumb_lx, xinput.thumb_ly, settings_.left_stick_deadzone
        );
        const StickAxes right_stick = apply_radial_deadzone(
            xinput.thumb_rx, xinput.thumb_ry, settings_.right_stick_deadzone
        );
        out.stick_x    = left_stick.x;
        out.stick_y    = left_stick.y;
        out.substick_x = right_stick.x;
        out.substick_y = right_stick.y;
    }

    // 2. Keyboard-WASD-JKL preset merge (supports concurrent Slow+Zoom / Mach+Attack combos)
    if (settings_.enable_keyboard_preset) {
        int kb_x = 0;
        int kb_y = 0;
        if (keyboard.is_down(vk_code::kA)) { kb_x -= 1; }
        if (keyboard.is_down(vk_code::kD)) { kb_x += 1; }
        if (keyboard.is_down(vk_code::kW)) { kb_y += 1; }
        if (keyboard.is_down(vk_code::kS)) { kb_y -= 1; }

        if (kb_x != 0 || kb_y != 0) {
            const float fx = static_cast<float>(kb_x);
            const float fy = static_cast<float>(kb_y);
            const float inv = 1.0f / std::hypot(fx, fy);
            out.stick_x = clamp_i8_axis(fx * inv * 127.0f, 127);
            out.stick_y = clamp_i8_axis(fy * inv * 127.0f, 127);
        }

        if (keyboard.is_down(vk_code::kUp))    { out.button |= gc_button::kUp; }
        if (keyboard.is_down(vk_code::kDown))  { out.button |= gc_button::kDown; }
        if (keyboard.is_down(vk_code::kLeft))  { out.button |= gc_button::kLeft; }
        if (keyboard.is_down(vk_code::kRight)) { out.button |= gc_button::kRight; }

        if (keyboard.is_down(vk_code::kSpace))  { out.button |= gc_button::kA; }
        if (keyboard.is_down(vk_code::kU) || keyboard.is_down(vk_code::kQ)) {
            out.button |= gc_button::kB;
        }
        if (keyboard.is_down(vk_code::kK))      { out.button |= gc_button::kX; }
        if (keyboard.is_down(vk_code::kJ))      { out.button |= gc_button::kY; }
        if (keyboard.is_down(vk_code::kI) || keyboard.is_down(vk_code::kO)) {
            out.button |= gc_button::kZ;
        }
        if (keyboard.is_down(vk_code::kReturn)) { out.button |= gc_button::kStart; }

        const bool kb_slow = keyboard.is_down(vk_code::kShift) ||
                             keyboard.is_down(vk_code::kLShift) ||
                             keyboard.is_down(vk_code::kRShift);
        if (kb_slow) {
            out.button |= gc_button::kL;
            out.trigger_left = 255u;
        }

        const bool kb_mach = keyboard.is_down(vk_code::kL) || keyboard.is_down(vk_code::kE);
        if (kb_mach) {
            out.button |= gc_button::kR;
            out.trigger_right = 255u;
        }
    }

    // 3. Virtual PAD override merge (--mcp-stdio inject_pad)
    if (virtual_override != nullptr && virtual_override->active) {
        out.button = static_cast<uint16_t>((out.button & ~virtual_override->button_mask_clear) |
                                           virtual_override->button_mask_or);
        if (virtual_override->override_stick) {
            out.stick_x = virtual_override->stick_x;
            out.stick_y = virtual_override->stick_y;
        }
        if (virtual_override->override_substick) {
            out.substick_x = virtual_override->substick_x;
            out.substick_y = virtual_override->substick_y;
        }
        if (virtual_override->override_triggers) {
            out.trigger_left  = virtual_override->trigger_left;
            out.trigger_right = virtual_override->trigger_right;
            if (out.trigger_left >= settings_.trigger_digital_threshold &&
                (virtual_override->button_mask_clear & gc_button::kL) == 0u) {
                out.button |= gc_button::kL;
            }
            if (out.trigger_right >= settings_.trigger_digital_threshold &&
                (virtual_override->button_mask_clear & gc_button::kR) == 0u) {
                out.button |= gc_button::kR;
            }
        }
    }

    return out;
}

GcPadStatus VjInputMapper::map_frame_with_fallback(
    const XInputSample& xinput,
    const WinmmJoySample& winmm_fallback,
    const KeyboardSample& keyboard,
    const VirtualPadOverride* virtual_override
) const noexcept {
    if (xinput.connected || !settings_.enable_winmm_fallback || !winmm_fallback.connected) {
        return map_frame(xinput, keyboard, virtual_override);
    }
    const XInputSample converted = convert_winmm_joy_to_xinput(winmm_fallback);
    return map_frame(converted, keyboard, virtual_override);
}

void VjInputMapper::set_motor_command(uint32_t port, PadMotorCommand cmd) noexcept {
    if (port >= kMaxPorts) {
        return;
    }
    RumbleChannelState& ch = rumble_[port];
    ch.command = cmd;
    if (cmd == PadMotorCommand::Rumble) {
        ch.envelope = 1.0f;
    } else if (cmd == PadMotorCommand::StopHard) {
        ch.envelope = 0.0f;
    }
}

XInputRumbleOutput VjInputMapper::step_rumble_frame(uint32_t port) noexcept {
    if (port >= kMaxPorts) {
        return XInputRumbleOutput{};
    }
    RumbleChannelState& ch = rumble_[port];
    if (ch.command == PadMotorCommand::Rumble) {
        ch.envelope = 1.0f;
    } else if (ch.command == PadMotorCommand::StopHard) {
        ch.envelope = 0.0f;
    } else {
        ch.envelope = std::max(0.0f, ch.envelope - settings_.rumble_decay_per_frame);
    }

    if (!settings_.enable_vibration || settings_.vibration_strength <= 0.0f || ch.envelope <= 0.0f) {
        return XInputRumbleOutput{0u, 0u};
    }

    const float scaled = std::clamp(ch.envelope * settings_.vibration_strength, 0.0f, 1.0f);
    const uint16_t left_speed  = static_cast<uint16_t>(std::lround(scaled * 65535.0f));
    const uint16_t right_speed = static_cast<uint16_t>(std::lround(scaled * 0.75f * 65535.0f));
    return XInputRumbleOutput{left_speed, right_speed};
}

void VjInputMapper::reset_rumble() noexcept {
    for (auto& ch : rumble_) {
        ch.command  = PadMotorCommand::StopHard;
        ch.envelope = 0.0f;
    }
}

} // namespace vj::runtime
