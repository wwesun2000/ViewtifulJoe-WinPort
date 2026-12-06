#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj::decompiled {

// Verified GVFJ08 Rev 0 anchors strictly from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kVjV8PadAddrPollProcess  = 0x800F944Cu;
inline constexpr uint32_t kVjV8PadAddrPort0Held    = 0x8026F7B4u;
inline constexpr uint32_t kVjV8PadAddrPort0Trig    = 0x8026F7B8u;
inline constexpr uint32_t kVjV8PadAddrPort0Release = 0x8026F7BCu;
inline constexpr uint32_t kVjV8PadAddrPort0Repeat  = 0x8026F7C0u;
inline constexpr uint32_t kVjV8CardAddrWorkPtr     = 0x80338EE0u;
inline constexpr uint32_t kVjV8DiscAddrResetGate   = 0x800E529Cu;

inline constexpr uint8_t kVjV8PadStickDeadzone     = 18u;
inline constexpr uint8_t kVjV8PadTriggerThreshold  = 110u;
inline constexpr uint16_t kVjV8PadBitL             = 0x0040u;
inline constexpr uint16_t kVjV8PadBitR             = 0x0020u;

enum class VjV8CardMountStatus : uint8_t {
    NoCard = 0u,
    Mounting = 1u,
    Ready = 2u,
    BrokenChecksum = 3u,
    WrongDevice = 4u
};

struct VjV8PadRawInput {
    uint16_t buttons = 0u;
    int8_t stick_x = 0;
    int8_t stick_y = 0;
    uint8_t trigger_l = 0u;
    uint8_t trigger_r = 0u;
};

struct VjV8PadPort0State {
    uint32_t held = 0u;
    uint32_t trig = 0u;
    uint32_t release = 0u;
    uint32_t repeat = 0u;
    float norm_stick_x = 0.0f;
    float norm_stick_y = 0.0f;
    uint32_t hold_frames = 0u;
    float rumble_intensity = 0.0f;
};

struct VjV8CardExiSlotState {
    uint8_t slot_index = 0u; // 0=SlotA, 1=SlotB
    bool inserted = false;
    VjV8CardMountStatus status = VjV8CardMountStatus::NoCard;
    uint32_t last_checksum = 0u;
    uint32_t mount_ticks = 0u;
};

struct VjV8PadCardExiState {
    VjV8PadPort0State port0{};
    std::array<VjV8CardExiSlotState, 2> card_slots{};
    bool soft_reset_requested = false;
};

using VjV8Slice9Handler = void (*)(VjV8PadCardExiState& state, const VjV8PadRawInput& raw, float dt_sec) noexcept;

struct VjV8RecompSlice9Entry {
    uint32_t verified_guest_va = 0u;
    const char* symbol_name = "";
    VjV8Slice9Handler handler = nullptr;
};

[[nodiscard]] uint32_t vj_v8_card_compute_checksum(const uint8_t* data, size_t len) noexcept;
void vj_v8_pad_set_rumble(VjV8PadCardExiState& state, float intensity) noexcept;
void vj_v8_card_insert_and_mount(VjV8PadCardExiState& state, uint8_t slot_idx, const uint8_t* payload, size_t len, uint32_t expected_checksum) noexcept;

void vj_v8_recomp_pad_poll_tick(VjV8PadCardExiState& state, const VjV8PadRawInput& raw, float dt_sec) noexcept;
void vj_v8_recomp_card_exi_tick(VjV8PadCardExiState& state, const VjV8PadRawInput& raw, float dt_sec) noexcept;

[[nodiscard]] const std::array<VjV8RecompSlice9Entry, 3>& vj_v8_get_slice9_dispatch_table() noexcept;
[[nodiscard]] bool vj_v8_dispatch_slice9_va(uint32_t guest_va, VjV8PadCardExiState& state, const VjV8PadRawInput& raw, float dt_sec) noexcept;

} // namespace vj::decompiled
