#include "vj_recomp_v7_stage_vfx_cam.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

void vj_v7_recomp_tutorial_fsm_tick(VjV7StageVfxCamState& state, uint16_t pad_buttons, float) noexcept {
    switch (state.tutorial_stage) {
        case VjV7TutorialStage::CutsceneIntro:
            if ((pad_buttons & kVjV7PadZ) != 0u) {
                state.tutorial_stage = VjV7TutorialStage::Vj01DodgeDown;
                state.target_fovy_deg = 30.0f;
            }
            break;
        case VjV7TutorialStage::Vj01DodgeDown:
            if ((pad_buttons & kVjV7PadDown) != 0u) {
                ++state.dodge_down_hold_frames;
                if (state.dodge_down_hold_frames >= 160u) {
                    state.tutorial_stage = VjV7TutorialStage::Vj02DodgeUp;
                }
            }
            break;
        case VjV7TutorialStage::Vj02DodgeUp:
            if ((pad_buttons & kVjV7PadUp) != 0u) {
                ++state.dodge_up_hold_frames;
                if (state.dodge_up_hold_frames >= 160u) {
                    state.tutorial_stage = VjV7TutorialStage::FreePracticeRoom;
                    state.g_sys_vfx_bitmask = kVjV7MaskFreePractice;
                }
            }
            break;
        case VjV7TutorialStage::FreePracticeRoom:
            state.g_sys_vfx_bitmask = kVjV7MaskFreePractice;
            if ((pad_buttons & kVjV7PadZ) != 0u) {
                state.tutorial_stage = VjV7TutorialStage::ForestLiveCombat;
                state.g_sys_vfx_bitmask = kVjV7MaskForestLive;
                state.target_fovy_deg = 50.0f;
            }
            break;
        case VjV7TutorialStage::ForestLiveCombat:
            state.g_sys_vfx_bitmask = (state.g_sys_vfx_bitmask & 0x00000007u) | kVjV7MaskForestLive;
            break;
    }
}

void vj_v7_recomp_camera_fovy_tick(VjV7StageVfxCamState& state, uint16_t, float dt_sec) noexcept {
    const float desired = state.boss_closeup_active ? 30.0f : state.target_fovy_deg;
    const float clamped_target = std::clamp(desired, 30.0f, 50.0f);
    const float rate = 40.0f * std::max(0.0f, dt_sec);
    if (state.camera_fovy_deg < clamped_target) {
        state.camera_fovy_deg = std::min(state.camera_fovy_deg + rate, clamped_target);
    } else if (state.camera_fovy_deg > clamped_target) {
        state.camera_fovy_deg = std::max(state.camera_fovy_deg - rate, clamped_target);
    }
}

void vj_v7_recomp_vfx_bitmask_tick(VjV7StageVfxCamState& state, uint16_t pad_buttons, float dt_sec) noexcept {
    const float dt = std::max(0.0f, dt_sec);
    uint32_t base_mode = state.g_sys_vfx_bitmask & ~0x00000007u;

    if (!state.vwatch_unlocked) {
        state.g_sys_vfx_bitmask = base_mode;
        return;
    }

    if (state.vfx_overheated) {
        state.g_sys_vfx_bitmask = base_mode;
        state.vfx_gauge = std::min(state.vfx_gauge_max, state.vfx_gauge + 25.0f * dt);
        if (state.vfx_gauge >= state.vfx_gauge_max * 0.5f) {
            state.vfx_overheated = false;
        }
        return;
    }

    uint32_t vfx_bits = 0u;
    if ((pad_buttons & kVjV7PadL) != 0u) vfx_bits |= kVjV7BitVfxSlow;
    else if ((pad_buttons & kVjV7PadR) != 0u) vfx_bits |= kVjV7BitVfxMach;
    if ((pad_buttons & kVjV7PadZ) != 0u) vfx_bits |= kVjV7BitVfxZoom;

    if (vfx_bits != 0u) {
        float drain_rate = 0.0f;
        if ((vfx_bits & kVjV7BitVfxSlow) != 0u) drain_rate += 20.0f;
        if ((vfx_bits & kVjV7BitVfxMach) != 0u) drain_rate += 18.0f;
        if ((vfx_bits & kVjV7BitVfxZoom) != 0u) drain_rate += 12.0f;
        state.vfx_gauge = std::max(0.0f, state.vfx_gauge - drain_rate * dt);
        if (state.vfx_gauge <= 0.0f) {
            state.vfx_overheated = true;
            vfx_bits = 0u;
        }
    } else {
        state.vfx_gauge = std::min(state.vfx_gauge_max, state.vfx_gauge + 30.0f * dt);
    }

    state.g_sys_vfx_bitmask = base_mode | vfx_bits;
}

const std::array<VjV7RecompSlice4Entry, 5>& vj_v7_get_slice4_dispatch_table() noexcept {
    static constexpr std::array<VjV7RecompSlice4Entry, 5> kTable{{
        {kVjV7AddrTitleHandler,     "vj_v7_recomp_tutorial_fsm_tick", &vj_v7_recomp_tutorial_fsm_tick},
        {kVjV7AddrCameraFovyUpdate, "vj_v7_recomp_camera_fovy_tick",  &vj_v7_recomp_camera_fovy_tick},
        {kVjV7AddrVfxDispatch0,     "vj_v7_recomp_vfx_bitmask_tick",  &vj_v7_recomp_vfx_bitmask_tick},
        {kVjV7AddrVfxDispatch1,     "vj_v7_recomp_vfx_bitmask_tick",  &vj_v7_recomp_vfx_bitmask_tick},
        {kVjV7AddrVfxDispatch2,     "vj_v7_recomp_vfx_bitmask_tick",  &vj_v7_recomp_vfx_bitmask_tick},
    }};
    return kTable;
}

bool vj_v7_dispatch_slice4_va(uint32_t guest_va, VjV7StageVfxCamState& state, uint16_t pad_buttons, float dt_sec) noexcept {
    for (const auto& entry : vj_v7_get_slice4_dispatch_table()) {
        if (entry.verified_guest_va == guest_va && entry.handler != nullptr) {
            entry.handler(state, pad_buttons, dt_sec);
            return true;
        }
    }
    return false;
}

} // namespace vj::decompiled
