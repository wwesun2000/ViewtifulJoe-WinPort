#pragma once

#include <array>
#include <cstdint>

namespace vj::decompiled {

// Verified GVFJ08 Rev 0 anchors strictly from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kVjV8PwfAddrVfxDispatch0   = 0x801AA990u;
inline constexpr uint32_t kVjV8PwfAddrVfxDispatch1   = 0x801AAA30u;
inline constexpr uint32_t kVjV8PwfAddrVfxDispatch2   = 0x801AAAD0u;
inline constexpr uint32_t kVjV8PwfAddrFiberTick      = 0x800E389Cu;
inline constexpr uint32_t kVjV8PwfOffGSysVfxBitmask  = 0x0AB8u;

inline constexpr uint32_t kVjV8PwfBitSlow            = 0x00000001u;
inline constexpr uint32_t kVjV8PwfBitMach            = 0x00000002u;
inline constexpr uint32_t kVjV8PwfBitZoom            = 0x00000004u;

inline constexpr uint16_t kVjV8PwfPadDown            = 0x0004u;
inline constexpr uint16_t kVjV8PwfPadZ               = 0x0010u;
inline constexpr uint16_t kVjV8PwfPadR               = 0x0020u;
inline constexpr uint16_t kVjV8PwfPadL               = 0x0040u;
inline constexpr uint16_t kVjV8PwfPadA               = 0x0100u;
inline constexpr uint16_t kVjV8PwfPadB               = 0x0200u;
inline constexpr uint16_t kVjV8PwfPadX               = 0x0400u;

enum class VjV8PlayerMove : uint8_t {
    Idle = 0u,
    Punch = 1u,
    Kick = 2u,
    RedHotKick = 3u,
    Sliding = 4u,
    Ukemi = 5u,
    ZoomSpin = 6u
};

struct VjV8PlayerVWatchState {
    bool grounded = true;
    bool hitstun_knockback = false;
    bool vwatch_unlocked = true;
    bool overheated = false;
    bool mach_flame_ignited = false;
    VjV8PlayerMove current_move = VjV8PlayerMove::Idle;
    uint32_t combo_hit_count = 0u;
    uint32_t mach_hit_streak = 0u;
    uint32_t g_sys_vfx_bitmask = 0u; // Mirrors g_sys+0xAB8
    float vfx_gauge = 100.0f;
    float vfx_gauge_max = 100.0f;
    float overheat_timer_sec = 0.0f;
    float last_damage_multiplier = 1.0f;
};

using VjV8Slice8Handler = void (*)(VjV8PlayerVWatchState& state, uint16_t pad_buttons, float dt_sec) noexcept;

struct VjV8RecompSlice8Entry {
    uint32_t verified_guest_va = 0u;
    const char* symbol_name = "";
    VjV8Slice8Handler handler = nullptr;
};

void vj_v8_recomp_player_combo_tick(VjV8PlayerVWatchState& state, uint16_t pad_buttons, float dt_sec) noexcept;
void vj_v8_recomp_vwatch_energy_tick(VjV8PlayerVWatchState& state, uint16_t pad_buttons, float dt_sec) noexcept;
void vj_v8_recomp_mach_zoom_bonus_tick(VjV8PlayerVWatchState& state, uint16_t pad_buttons, float dt_sec) noexcept;

[[nodiscard]] const std::array<VjV8RecompSlice8Entry, 4>& vj_v8_get_slice8_dispatch_table() noexcept;
[[nodiscard]] bool vj_v8_dispatch_slice8_va(uint32_t guest_va, VjV8PlayerVWatchState& state, uint16_t pad_buttons, float dt_sec) noexcept;

} // namespace vj::decompiled
