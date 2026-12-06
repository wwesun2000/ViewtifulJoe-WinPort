#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj::decompiled {

// Verified GVFJ08 Rev 0 anchors strictly from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kVjV7AddrTitleCtxBss      = 0x8030C9A0u;
inline constexpr uint32_t kVjV7AddrGSysPtr          = 0x80338F90u;
inline constexpr uint32_t kVjV7AddrProgScanFsm      = 0x801A5390u;
inline constexpr uint32_t kVjV7AddrTitleHandler     = 0x8019ED38u;
inline constexpr uint32_t kVjV7AddrCameraFovyUpdate = 0x801A8D68u;
inline constexpr uint32_t kVjV7AddrVfxDispatch0     = 0x801AA990u;
inline constexpr uint32_t kVjV7AddrVfxDispatch1     = 0x801AAA30u;
inline constexpr uint32_t kVjV7AddrVfxDispatch2     = 0x801AAAD0u;

inline constexpr uint32_t kVjV7OffGSysVfxBitmask    = 0x0AB8u;
inline constexpr uint32_t kVjV7OffGSysCameraFovy    = 0x1B8Cu;

inline constexpr uint32_t kVjV7MaskFreePractice     = 0x00200200u;
inline constexpr uint32_t kVjV7MaskForestLive       = 0x00200300u;
inline constexpr uint32_t kVjV7BitVfxSlow           = 0x00000001u;
inline constexpr uint32_t kVjV7BitVfxMach           = 0x00000002u;
inline constexpr uint32_t kVjV7BitVfxZoom           = 0x00000004u;

inline constexpr uint16_t kVjV7PadDown              = 0x0004u;
inline constexpr uint16_t kVjV7PadUp                = 0x0008u;
inline constexpr uint16_t kVjV7PadZ                 = 0x0010u;
inline constexpr uint16_t kVjV7PadR                 = 0x0020u;
inline constexpr uint16_t kVjV7PadL                 = 0x0040u;

enum class VjV7TutorialStage : uint8_t {
    CutsceneIntro = 0u,
    Vj01DodgeDown = 1u,
    Vj02DodgeUp = 2u,
    FreePracticeRoom = 3u,
    ForestLiveCombat = 4u
};

struct VjV7StageVfxCamState {
    VjV7TutorialStage tutorial_stage = VjV7TutorialStage::CutsceneIntro;
    uint32_t dodge_down_hold_frames = 0u;
    uint32_t dodge_up_hold_frames = 0u;
    uint32_t g_sys_vfx_bitmask = 0u;
    float camera_fovy_deg = 50.0f;
    float target_fovy_deg = 50.0f;
    float camera_aspect = 16.0f / 9.0f;
    bool boss_closeup_active = false;
    bool vwatch_unlocked = false;
    float vfx_gauge = 100.0f;
    float vfx_gauge_max = 100.0f;
    bool vfx_overheated = false;
};

using VjV7RecompSlice4Handler = void (*)(VjV7StageVfxCamState& state, uint16_t pad_buttons, float dt_sec) noexcept;

struct VjV7RecompSlice4Entry {
    uint32_t verified_guest_va = 0u;
    const char* symbol_name = "";
    VjV7RecompSlice4Handler handler = nullptr;
};

// Clean-room C++20 handlers registered against verified GVFJ08 anchors
void vj_v7_recomp_tutorial_fsm_tick(VjV7StageVfxCamState& state, uint16_t pad_buttons, float dt_sec) noexcept;
void vj_v7_recomp_camera_fovy_tick(VjV7StageVfxCamState& state, uint16_t pad_buttons, float dt_sec) noexcept;
void vj_v7_recomp_vfx_bitmask_tick(VjV7StageVfxCamState& state, uint16_t pad_buttons, float dt_sec) noexcept;

// Returns deterministic verified-address dispatch table for Slice #4.
[[nodiscard]] const std::array<VjV7RecompSlice4Entry, 5>& vj_v7_get_slice4_dispatch_table() noexcept;
[[nodiscard]] bool vj_v7_dispatch_slice4_va(uint32_t guest_va, VjV7StageVfxCamState& state, uint16_t pad_buttons, float dt_sec) noexcept;

} // namespace vj::decompiled
