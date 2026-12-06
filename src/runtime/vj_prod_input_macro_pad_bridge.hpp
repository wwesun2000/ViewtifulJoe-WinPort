#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production 4-Port Input, XInput/Keyboard Curves,
// VFX Toggle/Hold Macros, Octagonal PADClamp & MEM1 PAD/Rumble Bridge
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// ============================================================================

#include "runtime/vj_si_pad_controller.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace vj::runtime {

namespace prod_input_anchors {

// Verified GVFJ08 Rev 0 MEM1 addresses & offsets (from vj_lift_game_pad_rumble_hooks.hpp)
inline constexpr uint32_t kMem1CachedBase        = 0x80000000u;
inline constexpr uint32_t kAddrRawPadStatusArray = 0x802C6EF4u; // 4 x 12B
inline constexpr uint32_t kRawPadStatusStride    = 12u;
inline constexpr uint32_t kAddrStagingPadArray   = 0x8026FA80u; // 4 x 60B
inline constexpr uint32_t kStagingPadStride      = 60u;
inline constexpr uint32_t kAddrGamePadArray      = 0x8026F7A0u; // 4 x 0xB8B
inline constexpr uint32_t kGamePadStride         = 0xB8u;

inline constexpr uint32_t kSlotOffConnectedFlag   = 0x00u;
inline constexpr uint32_t kSlotOffStickX          = 0x04u;
inline constexpr uint32_t kSlotOffStickY          = 0x05u;
inline constexpr uint32_t kSlotOffSubstickX       = 0x06u;
inline constexpr uint32_t kSlotOffSubstickY       = 0x07u;
inline constexpr uint32_t kSlotOffTriggerL        = 0x08u;
inline constexpr uint32_t kSlotOffTriggerR        = 0x09u;
inline constexpr uint32_t kSlotOffErrCode         = 0x0Au;
inline constexpr uint32_t kSlotOffHeld            = 0x14u; // 0x8026F7B4 for port 0
inline constexpr uint32_t kSlotOffTrig            = 0x18u; // 0x8026F7B8 for port 0
inline constexpr uint32_t kSlotOffRelease         = 0x1Cu; // 0x8026F7BC for port 0
inline constexpr uint32_t kSlotOffRepeat          = 0x20u; // 0x8026F7C0 for port 0
inline constexpr uint32_t kSlotOffRumbleCmd       = 0x24u;
inline constexpr uint32_t kSlotOffRumbleRemaining = 0x28u;
inline constexpr uint32_t kSlotOffRumbleIntensity = 0x2Cu;

inline constexpr uint16_t kPort0LisHigh16         = 0x8027u;
inline constexpr int16_t  kPort0HeldSignedDisp    = -0x084C;
inline constexpr int16_t  kPort0TrigSignedDisp    = -0x0848;
inline constexpr int16_t  kPort0ReleaseSignedDisp = -0x0844;
inline constexpr int16_t  kPort0RepeatSignedDisp  = -0x0840;

// GameCube PADStatus button bitmasks
inline constexpr uint16_t kGcLeft  = 0x0001u;
inline constexpr uint16_t kGcRight = 0x0002u;
inline constexpr uint16_t kGcDown  = 0x0004u;
inline constexpr uint16_t kGcUp    = 0x0008u;
inline constexpr uint16_t kGcZ     = 0x0010u; // VFX Zoom
inline constexpr uint16_t kGcR     = 0x0020u; // VFX Mach Speed
inline constexpr uint16_t kGcL     = 0x0040u; // VFX Slow
inline constexpr uint16_t kGcA     = 0x0100u; // Jump / Confirm
inline constexpr uint16_t kGcB     = 0x0200u; // Dodge / Cancel
inline constexpr uint16_t kGcX     = 0x0400u; // Kick
inline constexpr uint16_t kGcY     = 0x0800u; // Punch
inline constexpr uint16_t kGcStart = 0x1000u; // Pause / Start

// XInput wButtons bitmasks
inline constexpr uint16_t kXiDpadUp        = 0x0001u;
inline constexpr uint16_t kXiDpadDown      = 0x0002u;
inline constexpr uint16_t kXiDpadLeft      = 0x0004u;
inline constexpr uint16_t kXiDpadRight     = 0x0008u;
inline constexpr uint16_t kXiStart         = 0x0010u;
inline constexpr uint16_t kXiBack          = 0x0020u;
inline constexpr uint16_t kXiLeftShoulder  = 0x0100u;
inline constexpr uint16_t kXiRightShoulder = 0x0200u;
inline constexpr uint16_t kXiA             = 0x1000u;
inline constexpr uint16_t kXiB             = 0x2000u;
inline constexpr uint16_t kXiX             = 0x4000u;
inline constexpr uint16_t kXiY             = 0x8000u;

// Win32 virtual-key constants for Keyboard-WASD-JKL
inline constexpr uint8_t kVkReturn = 0x0Du;
inline constexpr uint8_t kVkShift  = 0x10u;
inline constexpr uint8_t kVkSpace  = 0x20u;
inline constexpr uint8_t kVkLeft   = 0x25u;
inline constexpr uint8_t kVkUp     = 0x26u;
inline constexpr uint8_t kVkRight  = 0x27u;
inline constexpr uint8_t kVkDown   = 0x28u;
inline constexpr uint8_t kVkA      = 0x41u;
inline constexpr uint8_t kVkD      = 0x44u;
inline constexpr uint8_t kVkE      = 0x45u;
inline constexpr uint8_t kVkI      = 0x49u;
inline constexpr uint8_t kVkJ      = 0x4Au;
inline constexpr uint8_t kVkK      = 0x4Bu;
inline constexpr uint8_t kVkL      = 0x4Cu;
inline constexpr uint8_t kVkO      = 0x4Fu;
inline constexpr uint8_t kVkQ      = 0x51u;
inline constexpr uint8_t kVkS      = 0x53u;
inline constexpr uint8_t kVkU      = 0x55u;
inline constexpr uint8_t kVkW      = 0x57u;

} // namespace prod_input_anchors

enum class ProdInputScheme : uint8_t {
    StandardGc    = 0u,
    BumperVfx     = 1u,
    ClassicAction = 2u
};

enum class ProdVfxLatchMode : uint8_t {
    Hold   = 0u,
    Toggle = 1u
};

struct ProdInputCurveConfig {
    ProdInputScheme      scheme                    = ProdInputScheme::StandardGc;
    float                left_stick_deadzone       = 0.15f;
    float                right_stick_deadzone      = 0.15f;
    float                stick_response_gamma      = 1.20f; // >= 1.0 softens center, < 1.0 sharpens
    uint8_t              trigger_analog_deadzone   = 10u;
    uint8_t              trigger_analog_saturation = 245u;
    uint8_t              trigger_digital_threshold = 170u;
    bool                 enable_keyboard           = true;
    SiPadCtrlClampRegion clamp_region{};
    SiPadCtrlRepeatConfig repeat_cfg{};
    float                rumble_decay_per_frame    = 0.25f;
};

struct ProdInputMacroProfile {
    std::string      name                      = "default";
    ProdVfxLatchMode slow_mode                 = ProdVfxLatchMode::Hold;
    ProdVfxLatchMode mach_mode                 = ProdVfxLatchMode::Hold;
    ProdVfxLatchMode zoom_mode                 = ProdVfxLatchMode::Hold;
    bool             enable_zoom_slow_onekey   = true;
    bool             slow_and_mach_mutually_ex = true;
};

struct ProdInputDesktopGamepad {
    bool     connected     = false;
    uint16_t buttons       = 0u;
    uint8_t  left_trigger  = 0u;
    uint8_t  right_trigger = 0u;
    int16_t  thumb_lx      = 0;
    int16_t  thumb_ly      = 0;
    int16_t  thumb_rx      = 0;
    int16_t  thumb_ry      = 0;
};

struct ProdInputDesktopKeyboard {
    std::array<uint8_t, 256u> key_down{};

    void clear() noexcept { key_down.fill(0u); }
    void set_key(uint8_t vk, bool pressed) noexcept { key_down[vk] = pressed ? 1u : 0u; }
    [[nodiscard]] bool is_down(uint8_t vk) const noexcept { return key_down[vk] != 0u; }
};

struct ProdInputPortSample {
    bool                     connected               = false;
    ProdInputDesktopGamepad  xinput{};
    ProdInputDesktopKeyboard keyboard{};
    bool                     macro_zoom_slow_pressed = false;
};

struct ProdInputLatchState {
    bool slow_latched = false;
    bool mach_latched = false;
    bool zoom_latched = false;
};

struct ProdInputPortOutput {
    bool                connected      = false;
    SiPadCtrlStatus     raw_status{};
    SiPadCtrlStatus     clamped_status{};
    SiPadCtrlEdgeState  edges{};
    ProdInputLatchState latches{};
    SiPadCtrlMotorState motor{};
};

struct ProdInputFrameOutput {
    uint64_t                                             frame_index        = 0ull;
    uint8_t                                              polled_port_mask   = 0u; // 4-bit bitmask
    uint8_t                                              connected_ports    = 0u; // std::popcount(polled_port_mask)
    bool                                                 mem1_synced        = false;
    std::array<ProdInputPortOutput, kSiPadCtrlPortCount> ports{};
};

class VjProdInputMacroPadBridge {
public:
    explicit VjProdInputMacroPadBridge(const ProdInputCurveConfig& cfg = ProdInputCurveConfig{});

    void reset() noexcept;
    void configure_curves(const ProdInputCurveConfig& cfg) noexcept;
    [[nodiscard]] const ProdInputCurveConfig& curve_config() const noexcept { return cfg_; }

    bool set_port_macro_profile(uint8_t port, const ProdInputMacroProfile& profile);
    [[nodiscard]] ProdInputMacroProfile port_macro_profile(uint8_t port) const;
    void reset_all_latches() noexcept;

    // Rumble motor control (Dolphin SDK PADControlMotor semantics + decay envelope)
    bool request_rumble(uint8_t port, SiPadCtrlMotorCmd cmd, uint16_t duration_frames = 0u) noexcept;

    // Steps one full frame across all 4 ports:
    // Desktop XInput/Keyboard -> Curves -> Toggle/Hold VFX Macros -> Octagonal PADClamp
    // -> Edge State Machine -> Rumble Decay -> Big-Endian MEM1 Global Slot Writeback.
    ProdInputFrameOutput step_frame(
        const std::array<ProdInputPortSample, kSiPadCtrlPortCount>& port_samples,
        std::span<uint8_t> mem1_buffer = {}
    );

    // Pure math helpers (exposed for unit verification)
    static void apply_stick_curve(
        int16_t raw_x,
        int16_t raw_y,
        float deadzone_norm,
        float gamma,
        int8_t& out_x,
        int8_t& out_y
    ) noexcept;

    static uint8_t apply_trigger_curve(
        uint8_t raw_val,
        uint8_t deadzone_raw,
        uint8_t saturation_raw
    ) noexcept;

    static void clamp_stick_octagonal(
        int8_t& px,
        int8_t& py,
        int8_t max_axis,
        int8_t xy_diag,
        int8_t min_deadzone
    ) noexcept;

    [[nodiscard]] static constexpr uint32_t resolve_ppc_lis_signed_disp(
        uint16_t lis_upper16,
        int16_t signed_disp
    ) noexcept {
        const uint32_t base = static_cast<uint32_t>(lis_upper16) << 16u;
        const int32_t  disp = static_cast<int32_t>(signed_disp);
        return static_cast<uint32_t>(static_cast<int64_t>(base) + static_cast<int64_t>(disp));
    }

    [[nodiscard]] uint64_t frames_processed() const noexcept { return frame_index_; }
    [[nodiscard]] uint64_t mem1_sync_writes() const noexcept { return mem1_sync_writes_; }

private:
    struct InternalPortState {
        bool                      connected    = false;
        ProdInputMacroProfile     macro{};
        ProdInputLatchState       latches{};
        bool                      prev_slow_in = false;
        bool                      prev_mach_in = false;
        bool                      prev_zoom_in = false;
        SiPadCtrlStatus           raw_status{};
        SiPadCtrlStatus           clamped_status{};
        SiPadCtrlEdgeState        edges{};
        std::array<uint16_t, 16u> hold_frames{};
        SiPadCtrlMotorState       motor{};
    };

    SiPadCtrlStatus map_desktop_to_raw(const ProdInputPortSample& sample) const noexcept;
    void apply_macros(InternalPortState& st, SiPadCtrlStatus& raw, bool zoom_slow_combo) noexcept;
    SiPadCtrlStatus apply_pad_clamp(const SiPadCtrlStatus& raw) const noexcept;
    void update_edges(InternalPortState& st, uint16_t buttons) noexcept;
    void step_motor(InternalPortState& st) noexcept;
    bool write_port_to_mem1(std::span<uint8_t> mem1, uint8_t port, const InternalPortState& st) noexcept;

    static bool write_mem1_u8(std::span<uint8_t> mem1, uint32_t vaddr, uint8_t val) noexcept;
    static bool write_mem1_u16_be(std::span<uint8_t> mem1, uint32_t vaddr, uint16_t val) noexcept;
    static bool write_mem1_u32_be(std::span<uint8_t> mem1, uint32_t vaddr, uint32_t val) noexcept;
    static bool write_mem1_f32_be(std::span<uint8_t> mem1, uint32_t vaddr, float val) noexcept;

    ProdInputCurveConfig                             cfg_{};
    std::array<InternalPortState, kSiPadCtrlPortCount> ports_{};
    uint64_t                                         frame_index_      = 0ull;
    uint64_t                                         mem1_sync_writes_ = 0ull;
};

} // namespace vj::runtime
