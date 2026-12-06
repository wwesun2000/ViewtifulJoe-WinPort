#pragma once

#include "vj_config.hpp"

#include <array>
#include <chrono>
#include <cstdint>

namespace vj::runtime {

// Standard GameCube PADStatus button bitmasks (Dolphin SDK PAD_BUTTON_*)
namespace gc_button {
constexpr uint16_t kLeft  = 0x0001u;
constexpr uint16_t kRight = 0x0002u;
constexpr uint16_t kDown  = 0x0004u;
constexpr uint16_t kUp    = 0x0008u;
constexpr uint16_t kZ     = 0x0010u; // VFX Zoom
constexpr uint16_t kR     = 0x0020u; // VFX Mach Speed
constexpr uint16_t kL     = 0x0040u; // VFX Slow
constexpr uint16_t kA     = 0x0100u; // Jump / Confirm
constexpr uint16_t kB     = 0x0200u; // Dodge / Cancel
constexpr uint16_t kX     = 0x0400u; // Kick
constexpr uint16_t kY     = 0x0800u; // Punch
constexpr uint16_t kStart = 0x1000u; // Pause / Start
} // namespace gc_button

// Standard XInput wButtons bitmasks (header-independent for cross-platform unit testing)
namespace xinput_button {
constexpr uint16_t kDpadUp        = 0x0001u;
constexpr uint16_t kDpadDown      = 0x0002u;
constexpr uint16_t kDpadLeft      = 0x0004u;
constexpr uint16_t kDpadRight     = 0x0008u;
constexpr uint16_t kStart         = 0x0010u;
constexpr uint16_t kBack          = 0x0020u;
constexpr uint16_t kLeftThumb     = 0x0040u;
constexpr uint16_t kRightThumb    = 0x0080u;
constexpr uint16_t kLeftShoulder  = 0x0100u;
constexpr uint16_t kRightShoulder = 0x0200u;
constexpr uint16_t kGuide         = 0x0400u;
constexpr uint16_t kA             = 0x1000u;
constexpr uint16_t kB             = 0x2000u;
constexpr uint16_t kX             = 0x4000u;
constexpr uint16_t kY             = 0x8000u;
} // namespace xinput_button

// Win32 virtual-key constants used by the Keyboard-WASD-JKL preset
namespace vk_code {
constexpr uint8_t kReturn = 0x0Du;
constexpr uint8_t kShift  = 0x10u;
constexpr uint8_t kSpace  = 0x20u;
constexpr uint8_t kLeft   = 0x25u;
constexpr uint8_t kUp     = 0x26u;
constexpr uint8_t kRight  = 0x27u;
constexpr uint8_t kDown   = 0x28u;
constexpr uint8_t kA      = 0x41u;
constexpr uint8_t kD      = 0x44u;
constexpr uint8_t kE      = 0x45u;
constexpr uint8_t kI      = 0x49u;
constexpr uint8_t kJ      = 0x4Au;
constexpr uint8_t kK      = 0x4Bu;
constexpr uint8_t kL      = 0x4Cu;
constexpr uint8_t kO      = 0x4Fu;
constexpr uint8_t kQ      = 0x51u;
constexpr uint8_t kS      = 0x53u;
constexpr uint8_t kU      = 0x55u;
constexpr uint8_t kW      = 0x57u;
constexpr uint8_t kLShift = 0xA0u;
constexpr uint8_t kRShift = 0xA1u;
} // namespace vk_code

// Standard 12-byte GameCube PADStatus representation (matches Dolphin SDK PADStatus stride = 12)
struct GcPadStatus {
    uint16_t button        = 0u;
    int8_t   stick_x       = 0;
    int8_t   stick_y       = 0;
    int8_t   substick_x    = 0;
    int8_t   substick_y    = 0;
    uint8_t  trigger_left  = 0u;
    uint8_t  trigger_right = 0u;
    uint8_t  analog_a      = 0u;
    uint8_t  analog_b      = 0u;
    int8_t   err           = 0; // 0=PAD_ERR_NONE, -1=NO_CONTROLLER, -2=NOT_READY, -3=TRANSFER
    uint8_t  reserved      = 0u;
};

static_assert(sizeof(GcPadStatus) == 12u, "GcPadStatus must match 12-byte Dolphin SDK PADStatus");

enum class ControlSchemePreset : int {
    StandardGc    = 0,
    BumperVfx     = 1,
    ClassicAction = 2
};

enum class PadMotorCommand : uint32_t {
    Stop     = 0u,
    Rumble   = 1u,
    StopHard = 2u
};

struct XInputSample {
    bool     connected     = false;
    uint16_t buttons       = 0u;
    uint8_t  left_trigger  = 0u;
    uint8_t  right_trigger = 0u;
    int16_t  thumb_lx      = 0;
    int16_t  thumb_ly      = 0;
    int16_t  thumb_rx      = 0;
    int16_t  thumb_ry      = 0;
};

// Cross-platform mirror of WinMM JOYINFOEX for zero-dependency HID gamepad fallback.
struct WinmmJoySample {
    bool     connected      = false;
    uint32_t x_pos          = 32768u; // 0..65535 (left..right)
    uint32_t y_pos          = 32768u; // 0..65535 (up..down in WinMM)
    uint32_t z_pos          = 32768u; // 0..65535 (RX or split triggers)
    uint32_t r_pos          = 32768u; // 0..65535 (RY)
    uint32_t u_pos          = 32768u; // 0..65535 (optional extra axis)
    uint32_t v_pos          = 32768u; // 0..65535 (optional extra axis)
    uint32_t buttons        = 0u;     // Bitmask of HID buttons 0..31
    uint32_t pov_centideg   = 0xFFFFu; // 0=N, 9000=E, 18000=S, 27000=W, 0xFFFF=centered
    bool     has_z_axis     = true;
    bool     has_r_axis     = true;
    bool     z_as_triggers  = false;  // True when Z-axis encodes split LT(>32768)/RT(<32768)
};

struct KeyboardSample {
    std::array<uint8_t, 256u> key_down{};

    void clear() noexcept { key_down.fill(0u); }
    void set_key(uint8_t vk, bool pressed) noexcept { key_down[vk] = pressed ? 1u : 0u; }
    bool is_down(uint8_t vk) const noexcept { return key_down[vk] != 0u; }
};

struct VirtualPadOverride {
    bool     active            = false;
    uint16_t button_mask_or    = 0u;
    uint16_t button_mask_clear = 0u;
    bool     override_stick    = false;
    int8_t   stick_x           = 0;
    int8_t   stick_y           = 0;
    bool     override_substick = false;
    int8_t   substick_x        = 0;
    int8_t   substick_y        = 0;
    bool     override_triggers = false;
    uint8_t  trigger_left      = 0u;
    uint8_t  trigger_right     = 0u;
};

struct StickAxes {
    int8_t x = 0;
    int8_t y = 0;
};

struct XInputRumbleOutput {
    uint16_t left_motor_speed  = 0u;
    uint16_t right_motor_speed = 0u;
};

struct InputMapperSettings {
    static constexpr uint8_t kDefaultTriggerDigitalThreshold = 170u;

    ControlSchemePreset preset                    = ControlSchemePreset::StandardGc;
    float               left_stick_deadzone       = 0.15f;
    float               right_stick_deadzone      = 0.15f;
    uint8_t             trigger_digital_threshold = kDefaultTriggerDigitalThreshold;
    uint8_t             trigger_analog_deadzone   = 0u;
    uint8_t             trigger_analog_saturation = 255u;
    bool                enable_keyboard_preset    = true;
    bool                enable_winmm_fallback     = true;
    bool                enable_vibration          = true;
    float               vibration_strength        = 1.0f;
    float               rumble_decay_per_frame    = 0.25f;

    // Customizable bindings (mirrors RuntimeConfig)
    XboxInputSource     bind_gc_a                 = XboxInputSource::BtnA;
    XboxInputSource     bind_gc_b                 = XboxInputSource::BtnB;
    XboxInputSource     bind_gc_x                 = XboxInputSource::BtnX;
    XboxInputSource     bind_gc_y                 = XboxInputSource::BtnY;
    XboxInputSource     bind_gc_l                 = XboxInputSource::TriggerLT;
    XboxInputSource     bind_gc_r                 = XboxInputSource::TriggerRT;
    XboxInputSource     bind_gc_z                 = XboxInputSource::BtnRB;
    XboxInputSource     bind_gc_start             = XboxInputSource::BtnStart;
    GuideActionTarget   bind_guide_target         = GuideActionTarget::GcStart;

    static InputMapperSettings from_runtime_config(const RuntimeConfig& cfg) noexcept;
    void apply_preset(ControlSchemePreset p) noexcept;
};

class GamepadProbe {
public:
    using Clock = std::chrono::steady_clock;
    template<class Poll>
    bool poll(Clock::time_point now, Poll read) noexcept {
        if (now < retry_at_) return false;
        const bool connected = read();
        retry_at_ = connected ? Clock::time_point::min() : now + std::chrono::seconds(1);
        return connected;
    }
private:
    Clock::time_point retry_at_ = Clock::time_point::min();
};

class VjInputMapper {
public:
    static constexpr uint32_t kMaxPorts = 4u;

    VjInputMapper() = default;
    explicit VjInputMapper(const InputMapperSettings& settings) noexcept;

    void configure(const InputMapperSettings& settings) noexcept;
    void configure_from_runtime_config(const RuntimeConfig& cfg) noexcept;
    const InputMapperSettings& settings() const noexcept { return settings_; }

    // Radial deadzone with smooth linear rescaling into [-max_output, +max_output]
    static StickAxes apply_radial_deadzone(
        int16_t raw_x,
        int16_t raw_y,
        float deadzone_norm,
        int8_t max_output = 127
    ) noexcept;

    // Linear progressive analog trigger rescaling from [deadzone_raw..saturation_raw] -> [0..255]
    static uint8_t apply_linear_trigger_curve(
        uint8_t raw_value,
        uint8_t deadzone_raw,
        uint8_t saturation_raw = 255u
    ) noexcept;

    // Zero-external-dependency WinMM joyGetPosEx conversion & runtime cascade polling
    static XInputSample convert_winmm_joy_to_xinput(const WinmmJoySample& joy) noexcept;
    static bool poll_winmm_joystick(uint32_t joy_index, WinmmJoySample& out_sample) noexcept;
    static XInputSample poll_cascaded_gamepad(
        uint32_t port,
        bool enable_xinput = true,
        bool enable_winmm_fallback = true
    ) noexcept;

    // Big-endian serialization matching GameCube PADStatus memory layout (12 bytes)
    static std::array<uint8_t, 12u> serialize_pad_status_be(const GcPadStatus& st) noexcept;
    static GcPadStatus deserialize_pad_status_be(const std::array<uint8_t, 12u>& raw) noexcept;

    // Evaluates XInput + Keyboard-WASD-JKL + optional VirtualPadOverride into GcPadStatus
    GcPadStatus map_frame(
        const XInputSample& xinput,
        const KeyboardSample& keyboard,
        const VirtualPadOverride* virtual_override = nullptr
    ) const noexcept;

    // Cascading evaluation: XInput primary -> WinMM joyGetPosEx fallback -> Keyboard -> Virtual override
    GcPadStatus map_frame_with_fallback(
        const XInputSample& xinput,
        const WinmmJoySample& winmm_fallback,
        const KeyboardSample& keyboard,
        const VirtualPadOverride* virtual_override = nullptr
    ) const noexcept;

    // Rumble motor control (Dolphin SDK PADControlMotor) with smooth decay envelope
    void set_motor_command(uint32_t port, PadMotorCommand cmd) noexcept;
    XInputRumbleOutput step_rumble_frame(uint32_t port) noexcept;
    void reset_rumble() noexcept;

private:
    struct RumbleChannelState {
        PadMotorCommand command  = PadMotorCommand::Stop;
        float           envelope = 0.0f;
    };

    bool is_xbox_source_active(const XInputSample& xinput, XboxInputSource src) const noexcept;
    uint8_t sample_xbox_trigger_analog(const XInputSample& xinput, XboxInputSource src) const noexcept;
    static uint16_t guide_target_to_gc_button(GuideActionTarget target) noexcept;

    InputMapperSettings settings_{};
    std::array<RumbleChannelState, kMaxPorts> rumble_{};
};

} // namespace vj::runtime
