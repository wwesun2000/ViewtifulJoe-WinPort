#include "vj_recomp_v8_player_vwatch_fsm.hpp"

#include <algorithm>

namespace vj::decompiled {

namespace {
constexpr float kDrainSlowPerSec = 12.0f;
constexpr float kDrainMachPerSec = 14.0f;
constexpr float kDrainZoomPerSec = 10.0f;
constexpr float kRechargePerSec = 18.0f;
constexpr float kOverheatRecoverySec = 3.0f;
constexpr uint32_t kMachIgnitionHits = 5u;
} // namespace

void vj_v8_recomp_vwatch_energy_tick(VjV8PlayerVWatchState& state, uint16_t pad_buttons, float dt_sec) noexcept {
    const float dt = std::clamp(dt_sec, 0.0f, 0.25f);
    if (!state.vwatch_unlocked) {
        state.g_sys_vfx_bitmask = 0u;
        return;
    }

    if (state.overheated) {
        state.g_sys_vfx_bitmask = 0u;
        state.mach_flame_ignited = false;
        state.overheat_timer_sec += dt;
        state.vfx_gauge = std::min(state.vfx_gauge_max, state.vfx_gauge + (kRechargePerSec * 1.25f * dt));
        if (state.overheat_timer_sec >= kOverheatRecoverySec && state.vfx_gauge >= state.vfx_gauge_max * 0.5f) {
            state.overheated = false;
            state.overheat_timer_sec = 0.0f;
        }
        return;
    }

    uint32_t mask = 0u;
    float drain = 0.0f;
    if ((pad_buttons & kVjV8PwfPadL) != 0u) {
        mask |= kVjV8PwfBitSlow;
        drain += kDrainSlowPerSec;
    }
    if ((pad_buttons & kVjV8PwfPadR) != 0u) {
        mask |= kVjV8PwfBitMach;
        drain += kDrainMachPerSec;
    }
    if ((pad_buttons & kVjV8PwfPadZ) != 0u) {
        mask |= kVjV8PwfBitZoom;
        drain += kDrainZoomPerSec;
    }

    state.g_sys_vfx_bitmask = mask;
    if (drain > 0.0f) {
        state.vfx_gauge = std::max(0.0f, state.vfx_gauge - drain * dt);
        if (state.vfx_gauge <= 0.0f) {
            state.overheated = true;
            state.overheat_timer_sec = 0.0f;
            state.g_sys_vfx_bitmask = 0u;
            state.mach_flame_ignited = false;
        }
    } else {
        state.vfx_gauge = std::min(state.vfx_gauge_max, state.vfx_gauge + kRechargePerSec * dt);
    }
}

void vj_v8_recomp_player_combo_tick(VjV8PlayerVWatchState& state, uint16_t pad_buttons, float /*dt_sec*/) noexcept {
    if (state.hitstun_knockback) {
        if ((pad_buttons & kVjV8PwfPadA) != 0u) {
            state.current_move = VjV8PlayerMove::Ukemi;
            state.hitstun_knockback = false;
            state.grounded = true;
        }
        return;
    }

    const bool zoom_on = (state.g_sys_vfx_bitmask & kVjV8PwfBitZoom) != 0u;
    if (zoom_on && ((pad_buttons & kVjV8PwfPadX) != 0u)) {
        state.current_move = VjV8PlayerMove::ZoomSpin;
        ++state.combo_hit_count;
        return;
    }

    if (!state.grounded && ((pad_buttons & kVjV8PwfPadX) != 0u) && ((pad_buttons & kVjV8PwfPadDown) != 0u)) {
        state.current_move = VjV8PlayerMove::RedHotKick;
        ++state.combo_hit_count;
        return;
    }

    if (state.grounded && ((pad_buttons & kVjV8PwfPadX) != 0u) && ((pad_buttons & kVjV8PwfPadDown) != 0u)) {
        state.current_move = VjV8PlayerMove::Sliding;
        ++state.combo_hit_count;
        return;
    }

    if ((pad_buttons & kVjV8PwfPadB) != 0u) {
        state.current_move = VjV8PlayerMove::Punch;
        ++state.combo_hit_count;
    } else if ((pad_buttons & kVjV8PwfPadX) != 0u) {
        state.current_move = VjV8PlayerMove::Kick;
        ++state.combo_hit_count;
    } else {
        state.current_move = VjV8PlayerMove::Idle;
    }
}

void vj_v8_recomp_mach_zoom_bonus_tick(VjV8PlayerVWatchState& state, uint16_t /*pad_buttons*/, float /*dt_sec*/) noexcept {
    const bool mach_on = (state.g_sys_vfx_bitmask & kVjV8PwfBitMach) != 0u;
    const bool zoom_on = (state.g_sys_vfx_bitmask & kVjV8PwfBitZoom) != 0u;

    if (mach_on && state.current_move != VjV8PlayerMove::Idle) {
        ++state.mach_hit_streak;
        if (state.mach_hit_streak >= kMachIgnitionHits) {
            state.mach_flame_ignited = true;
        }
    } else if (!mach_on) {
        state.mach_hit_streak = 0u;
        state.mach_flame_ignited = false;
    }

    float mult = 1.0f;
    if (zoom_on && state.current_move == VjV8PlayerMove::ZoomSpin) {
        mult *= 2.0f;
    } else if (zoom_on) {
        mult *= 1.5f;
    }
    if (state.mach_flame_ignited) {
        mult *= 1.35f;
    }
    state.last_damage_multiplier = mult;
}

const std::array<VjV8RecompSlice8Entry, 4>& vj_v8_get_slice8_dispatch_table() noexcept {
    static constexpr std::array<VjV8RecompSlice8Entry, 4> kTable{{
        {kVjV8PwfAddrVfxDispatch0, "vj_v8_recomp_vwatch_energy_tick",  &vj_v8_recomp_vwatch_energy_tick},
        {kVjV8PwfAddrVfxDispatch1, "vj_v8_recomp_player_combo_tick",   &vj_v8_recomp_player_combo_tick},
        {kVjV8PwfAddrVfxDispatch2, "vj_v8_recomp_mach_zoom_bonus_tick",&vj_v8_recomp_mach_zoom_bonus_tick},
        {kVjV8PwfAddrFiberTick,    "vj_v8_recomp_player_combo_tick",   &vj_v8_recomp_player_combo_tick}
    }};
    return kTable;
}

bool vj_v8_dispatch_slice8_va(uint32_t guest_va, VjV8PlayerVWatchState& state, uint16_t pad_buttons, float dt_sec) noexcept {
    for (const auto& entry : vj_v8_get_slice8_dispatch_table()) {
        if (entry.verified_guest_va == guest_va && entry.handler != nullptr) {
            entry.handler(state, pad_buttons, dt_sec);
            return true;
        }
    }
    return false;
}

} // namespace vj::decompiled
