#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Lifted GVFJ08 PAD Init / Poll / Rumble & Game Pad
// Array Hooks (0x800F9404, 0x800F944C, 0x800F9A00)
// Populates verified MEM1 buffers:
//   - 0x802C6EF4 (raw_pad_status_array, 4 x 12B)
//   - 0x8026FA80 (staging_pad_array,    4 x 60B)
//   - 0x8026F7A0 (game_pad_array,       4 x 0xB8B; Port 0 held/trig/release/repeat
//                 at 0x8026F7B4..0x8026F7C0 via lis 0x8027 + signed -0x84C..-0x840)
// Standalone C++20 (/W4 clean), zero <windows.h>, zero fabricated addresses.
// ============================================================================

#include <array>
#include <cstdint>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"
#include "runtime/vj_si_pad_controller.hpp"

namespace vj::decompiled {

namespace pad_rumble_anchors {

// Verified .text entry points (re_anchors_batch01.json & vj_text_symbols.json)
inline constexpr uint32_t kFnPadInitWrapper       = 0x800F9404u;
inline constexpr uint32_t kFnPadPollAndProcess    = 0x800F944Cu;
inline constexpr uint32_t kFnPadRumbleUpdate      = 0x800F9A00u;

// Verified Dolphin SDK PAD symbols
inline constexpr uint32_t kSdkPadInit             = 0x801CFAF0u;
inline constexpr uint32_t kSdkPadReset            = 0x801CF8ECu;
inline constexpr uint32_t kSdkPadRead             = 0x801CFD08u;
inline constexpr uint32_t kSdkPadClamp            = 0x801CEF78u;
inline constexpr uint32_t kSdkPadControlMotor     = 0x801D00D4u;

// Verified MEM1 PAD arrays & strides
inline constexpr uint32_t kAddrRawPadStatusArray  = 0x802C6EF4u;
inline constexpr uint32_t kRawPadStatusStride     = 12u;

inline constexpr uint32_t kAddrStagingPadArray    = 0x8026FA80u;
inline constexpr uint32_t kStagingPadStride       = 60u;

inline constexpr uint32_t kAddrGamePadArray       = 0x8026F7A0u;
inline constexpr uint32_t kGamePadStride          = 0xB8u; // 184 bytes

// Offsets inside each 0xB8-byte game_pad_array slot
inline constexpr uint32_t kSlotOffConnectedFlag   = 0x00u; // u32 (1=connected, 0=disconnected)
inline constexpr uint32_t kSlotOffStickX          = 0x04u; // s8
inline constexpr uint32_t kSlotOffStickY          = 0x05u; // s8
inline constexpr uint32_t kSlotOffSubstickX       = 0x06u; // s8
inline constexpr uint32_t kSlotOffSubstickY       = 0x07u; // s8
inline constexpr uint32_t kSlotOffTriggerL        = 0x08u; // u8
inline constexpr uint32_t kSlotOffTriggerR        = 0x09u; // u8
inline constexpr uint32_t kSlotOffErrCode         = 0x0Au; // s8
inline constexpr uint32_t kSlotOffHeld            = 0x14u; // 0x8026F7B4 for port 0
inline constexpr uint32_t kSlotOffTrig            = 0x18u; // 0x8026F7B8 for port 0
inline constexpr uint32_t kSlotOffRelease         = 0x1Cu; // 0x8026F7BC for port 0
inline constexpr uint32_t kSlotOffRepeat          = 0x20u; // 0x8026F7C0 for port 0
inline constexpr uint32_t kSlotOffRumbleCmd       = 0x24u; // u32 (SiPadCtrlMotorCmd)
inline constexpr uint32_t kSlotOffRumbleRemaining = 0x28u; // u32 (remaining frames)
inline constexpr uint32_t kSlotOffRumbleIntensity = 0x2Cu; // f32 [0..1]

// Signed-displacement verification constants (lis r9, 0x8027 + addi/lwz -0x84C..-0x840)
inline constexpr uint16_t kPort0LisHigh16         = 0x8027u;
inline constexpr int16_t  kPort0HeldSignedDisp    = -0x084C; // -> 0x8026F7B4
inline constexpr int16_t  kPort0TrigSignedDisp    = -0x0848; // -> 0x8026F7B8
inline constexpr int16_t  kPort0ReleaseSignedDisp = -0x0844; // -> 0x8026F7BC
inline constexpr int16_t  kPort0RepeatSignedDisp  = -0x0840; // -> 0x8026F7C0

// GameCube / Viewtiful Joe button masks
inline constexpr uint16_t kPadBtnLeft             = 0x0001u;
inline constexpr uint16_t kPadBtnRight            = 0x0002u;
inline constexpr uint16_t kPadBtnDown             = 0x0004u;
inline constexpr uint16_t kPadBtnUp               = 0x0008u;
inline constexpr uint16_t kPadBtnZoomZ            = 0x0010u;
inline constexpr uint16_t kPadBtnMachR            = 0x0020u;
inline constexpr uint16_t kPadBtnSlowL            = 0x0040u;
inline constexpr uint16_t kPadBtnA                = 0x0100u;
inline constexpr uint16_t kPadBtnB                = 0x0200u;
inline constexpr uint16_t kPadBtnX                = 0x0400u;
inline constexpr uint16_t kPadBtnY                = 0x0800u;
inline constexpr uint16_t kPadBtnStart            = 0x1000u;

} // namespace pad_rumble_anchors

struct LiftPadRumbleStats {
    uint64_t init_calls          = 0ull;
    uint64_t poll_calls          = 0ull;
    uint64_t rumble_update_calls = 0ull;
    uint64_t mem1_sync_writes    = 0ull;
};

class VjLiftGamePadRumbleHooks {
public:
    VjLiftGamePadRumbleHooks() noexcept = default;

    // PowerPC lis + signed 16-bit displacement address resolver.
    // Verifies lis 0x8027 + (-0x84C) == 0x8026F7B4 (NOT 0x8027F7B4).
    [[nodiscard]] static constexpr uint32_t resolve_ppc_lis_signed_disp(
        uint16_t lis_upper16,
        int16_t signed_disp
    ) noexcept {
        const uint32_t base = static_cast<uint32_t>(lis_upper16) << 16u;
        const int32_t  disp = static_cast<int32_t>(signed_disp);
        return static_cast<uint32_t>(static_cast<int64_t>(base) + static_cast<int64_t>(disp));
    }

    [[nodiscard]] static constexpr uint32_t game_pad_slot_addr(uint8_t port) noexcept {
        return pad_rumble_anchors::kAddrGamePadArray +
               (static_cast<uint32_t>(port) * pad_rumble_anchors::kGamePadStride);
    }

    [[nodiscard]] static constexpr uint32_t raw_pad_slot_addr(uint8_t port) noexcept {
        return pad_rumble_anchors::kAddrRawPadStatusArray +
               (static_cast<uint32_t>(port) * pad_rumble_anchors::kRawPadStatusStride);
    }

    [[nodiscard]] static constexpr uint32_t staging_pad_slot_addr(uint8_t port) noexcept {
        return pad_rumble_anchors::kAddrStagingPadArray +
               (static_cast<uint32_t>(port) * pad_rumble_anchors::kStagingPadStride);
    }

    // Direct controller access for injecting inputs / configuring repeat & decay
    [[nodiscard]] vj::runtime::VjSiPadController& controller() noexcept { return controller_; }
    [[nodiscard]] const vj::runtime::VjSiPadController& controller() const noexcept { return controller_; }

    // Lifted hook 0x800F9404: Initializes controller & zeros all 3 MEM1 pad tables.
    // connect_mask bit i (0..3) connects port i (default 0x01 = port 0 connected).
    bool lift_pad_init(vj::runtime::Memory& mem, uint32_t connect_mask = 0x01u);

    // Lifted hook 0x800F944C: Polls all 4 ports and mirrors raw, staging, and game pad arrays to MEM1.
    bool lift_pad_poll_and_process(vj::runtime::Memory& mem);

    // Lifted hook 0x800F9A00: Steps rumble motors across all 4 ports and mirrors motor state to MEM1.
    bool lift_pad_rumble_update(vj::runtime::Memory& mem);

    // Convenience helper to enqueue or apply rumble motor commands on a specific port.
    bool request_rumble(
        uint8_t port,
        vj::runtime::SiPadCtrlMotorCmd cmd,
        uint16_t duration_frames = 0u,
        bool immediate = true
    );

    // Registers verified .text hooks (0x800F9404, 0x800F944C, 0x800F9A00) in DecompDispatchRegistry.
    [[nodiscard]] bool register_hooks(DecompDispatchRegistry& registry, bool allow_override = false);

    [[nodiscard]] const LiftPadRumbleStats& stats() const noexcept { return stats_; }

private:
    bool sync_port_to_mem1(vj::runtime::Memory& mem, uint8_t port);
    bool sync_motor_to_mem1(vj::runtime::Memory& mem, uint8_t port);

    vj::runtime::VjSiPadController controller_{};
    LiftPadRumbleStats             stats_{};
};

// Context passed as void* user_ctx to DecompDispatchRegistry::dispatch()
struct LiftPadDispatchCtx {
    VjLiftGamePadRumbleHooks* lifter = nullptr;
    vj::runtime::Memory*      memory = nullptr;
};

} // namespace vj::decompiled
