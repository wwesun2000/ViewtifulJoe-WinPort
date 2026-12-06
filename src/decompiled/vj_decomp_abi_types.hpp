#pragma once

// ============================================================================
// Viewtiful Joe WinPort — GVFJ08 Rev 0 Endian-Safe MEM1 ABI Wrapper Views
// Strictly honors verified global anchors and struct offsets from
// re_data/re_anchors_phase4_gameplay.json (g_sys+0xA4..0x1B8C,
// g_title_ctx+0x00..0x220, Port 0 PAD, BeMtx34, BeMtx44).
// Standalone C++20, zero fabricated addresses, zero <windows.h> dependency.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

// Verified GVFJ08 Rev 0 MEM1 global addresses (expressed as kGcRamBase | verified offset)
namespace abi_anchors {

inline constexpr uint32_t kR13Sda1Base        = vj::runtime::kGcRamBase | 0x00340440u;
inline constexpr uint32_t kR2Sda2Base         = vj::runtime::kGcRamBase | 0x00350440u;
inline constexpr uint32_t kGSysPtrAddr        = vj::runtime::kGcRamBase | 0x00338F90u;
inline constexpr uint32_t kGSysFlagsAddr      = vj::runtime::kGcRamBase | 0x00338F94u;
inline constexpr uint32_t kGGxFifoBufAddr     = vj::runtime::kGcRamBase | 0x00338FA4u;
inline constexpr uint32_t kGGxFifoObjAddr     = vj::runtime::kGcRamBase | 0x00338FA8u;
inline constexpr uint32_t kGCardWorkPtrAddr   = vj::runtime::kGcRamBase | 0x00338EE0u;
inline constexpr uint32_t kGTitleCtxPtrAddr   = vj::runtime::kGcRamBase | 0x00339024u;
inline constexpr uint32_t kGTitleCtxBssAddr   = vj::runtime::kGcRamBase | 0x0030C9A0u;
inline constexpr uint32_t kGTitleCtxSizeBytes = 664u;

inline constexpr uint32_t kPort0HeldAddr      = vj::runtime::kGcRamBase | 0x0026F7B4u;
inline constexpr uint32_t kPort0TrigAddr      = vj::runtime::kGcRamBase | 0x0026F7B8u;
inline constexpr uint32_t kPort0ReleaseAddr   = vj::runtime::kGcRamBase | 0x0026F7BCu;
inline constexpr uint32_t kPort0RepeatAddr    = vj::runtime::kGcRamBase | 0x0026F7C0u;

inline constexpr uint32_t kGSysSoftResetMask   = 0x28000000u;
inline constexpr uint32_t kGSysSoftResetTarget = 0x08000000u;
inline constexpr uint32_t kGSysFastTitleSkip   = 0x00002000u;

} // namespace abi_anchors

// ============================================================================
// Big-Endian 3x4 & 4x4 Float Matrices (Dolphin Mtx / Mtx44 ABI)
// ============================================================================

struct BeMtx34 {
    static constexpr size_t kRows     = 3u;
    static constexpr size_t kCols     = 4u;
    static constexpr size_t kByteSize = kRows * kCols * sizeof(float); // 48 bytes

    std::array<std::array<float, kCols>, kRows> m{};

    [[nodiscard]] static BeMtx34 identity() noexcept;
    [[nodiscard]] bool is_finite() const noexcept;

    [[nodiscard]] static bool read_from(
        const vj::runtime::Memory& mem,
        uint32_t vaddr,
        BeMtx34& out
    ) noexcept;

    bool write_to(vj::runtime::Memory& mem, uint32_t vaddr) const;
};

struct BeMtx44 {
    static constexpr size_t kRows     = 4u;
    static constexpr size_t kCols     = 4u;
    static constexpr size_t kByteSize = kRows * kCols * sizeof(float); // 64 bytes

    std::array<std::array<float, kCols>, kRows> m{};

    [[nodiscard]] static BeMtx44 identity() noexcept;
    [[nodiscard]] bool is_finite() const noexcept;

    [[nodiscard]] static bool read_from(
        const vj::runtime::Memory& mem,
        uint32_t vaddr,
        BeMtx44& out
    ) noexcept;

    bool write_to(vj::runtime::Memory& mem, uint32_t vaddr) const;
};

// ============================================================================
// GSysView — Verified g_sys (+0x00A4 .. +0x1B8C) Endian-Safe MEM1 Wrapper
// ============================================================================

class GSysView {
public:
    static constexpr uint32_t kOffViewportX             = 0x00A4u;
    static constexpr uint32_t kOffViewportY             = 0x00A8u;
    static constexpr uint32_t kOffViewportW             = 0x00ACu;
    static constexpr uint32_t kOffViewportH             = 0x00B0u;
    static constexpr uint32_t kOffMainLoopFrameCounter  = 0x00B4u;
    static constexpr uint32_t kOffXfbFrontPtr           = 0x00C4u;
    static constexpr uint32_t kOffXfbBackPtr            = 0x00C8u;
    static constexpr uint32_t kOffXfbActiveDrawPtr      = 0x00CCu;
    static constexpr uint32_t kOffLastViRetraceCount    = 0x00D0u;
    static constexpr uint32_t kOffDifficultyUnlockFlags = 0x00D4u;
    static constexpr uint32_t kOffVfxActiveBitmask      = 0x0AB8u;
    static constexpr uint32_t kOffDisplayFadeOrClear    = 0x0CC4u;
    static constexpr uint32_t kOffCached3dProjMtx       = 0x1A3Cu;
    static constexpr uint32_t kOffCameraFovyDeg         = 0x1B8Cu;
    static constexpr uint32_t kMinSpanBytes             = 0x1B90u;

    GSysView(vj::runtime::Memory& mem, uint32_t base_vaddr) noexcept
        : mem_(&mem), base_vaddr_(base_vaddr) {}

    [[nodiscard]] static GSysView resolve_from_globals(vj::runtime::Memory& mem) noexcept;
    [[nodiscard]] static uint32_t read_global_flags(const vj::runtime::Memory& mem) noexcept;
    static bool write_global_flags(vj::runtime::Memory& mem, uint32_t flags);
    [[nodiscard]] static bool is_soft_reset_requested(uint32_t flags) noexcept {
        return (flags & abi_anchors::kGSysSoftResetMask) == abi_anchors::kGSysSoftResetTarget;
    }

    [[nodiscard]] uint32_t base_vaddr() const noexcept { return base_vaddr_; }
    [[nodiscard]] bool is_valid() const noexcept;

    [[nodiscard]] uint32_t viewport_x() const noexcept;
    [[nodiscard]] uint32_t viewport_y() const noexcept;
    [[nodiscard]] uint32_t viewport_w() const noexcept;
    [[nodiscard]] uint32_t viewport_h() const noexcept;
    bool set_viewport(uint32_t x, uint32_t y, uint32_t w, uint32_t h);

    [[nodiscard]] uint32_t main_loop_frame_counter() const noexcept;
    bool set_main_loop_frame_counter(uint32_t count);

    [[nodiscard]] uint32_t xfb_front_ptr() const noexcept;
    bool set_xfb_front_ptr(uint32_t ptr);

    [[nodiscard]] uint32_t xfb_back_ptr() const noexcept;
    bool set_xfb_back_ptr(uint32_t ptr);

    [[nodiscard]] uint32_t xfb_active_draw_ptr() const noexcept;
    bool set_xfb_active_draw_ptr(uint32_t ptr);

    [[nodiscard]] uint32_t last_vi_retrace_count() const noexcept;
    bool set_last_vi_retrace_count(uint32_t count);

    [[nodiscard]] uint32_t difficulty_unlock_flags() const noexcept;
    bool set_difficulty_unlock_flags(uint32_t flags);
    [[nodiscard]] bool v_rated_unlocked() const noexcept { return (difficulty_unlock_flags() & 0x01u) != 0u; }
    [[nodiscard]] bool ultra_v_rated_unlocked() const noexcept { return (difficulty_unlock_flags() & 0x02u) != 0u; }

    [[nodiscard]] uint32_t vfx_active_bitmask() const noexcept;
    bool set_vfx_active_bitmask(uint32_t mask);

    [[nodiscard]] uint8_t display_fade_or_clear_state() const noexcept;
    bool set_display_fade_or_clear_state(uint8_t state);

    [[nodiscard]] bool read_cached_3d_proj_mtx(BeMtx44& out) const noexcept;
    bool write_cached_3d_proj_mtx(const BeMtx44& mtx);

    [[nodiscard]] float camera_fovy_deg() const noexcept;
    bool set_camera_fovy_deg(float fovy_deg);

private:
    vj::runtime::Memory* mem_        = nullptr;
    uint32_t             base_vaddr_ = 0u;
};

// ============================================================================
// GTitleCtxView — Verified g_title_ctx (+0x0000 .. +0x0220) MEM1 Wrapper
// ============================================================================

class GTitleCtxView {
public:
    static constexpr uint32_t kOffMajorState               = 0x0000u;
    static constexpr uint32_t kOffSubState                 = 0x0001u;
    static constexpr uint32_t kOffProgScanState            = 0x0002u;
    static constexpr uint32_t kOffProgScanCursor           = 0x0003u;
    static constexpr uint32_t kOffDifficultyCursorOrReady  = 0x0006u;
    static constexpr uint32_t kOffProgScanTimerFrames      = 0x000Cu;
    static constexpr uint32_t kOffTitleTransitionParam     = 0x0014u;
    static constexpr uint32_t kOffIntroFrameCounter        = 0x0030u;
    static constexpr uint32_t kOffAsyncDatReqHandle        = 0x0038u;
    static constexpr uint32_t kOffTitleMenuPhase           = 0x003Cu;
    static constexpr uint32_t kOffLogoRootObj              = 0x0040u;
    static constexpr uint32_t kOffLogoLayerObjBase         = 0x0044u; // 5 x u32 ptrs (+0x44..+0x54)
    static constexpr size_t   kLogoLayerObjCount           = 5u;
    static constexpr uint32_t kOffTitleMenuPanelObj        = 0x0078u;
    static constexpr uint32_t kOffDifficultyHeaderObj      = 0x01A8u;
    static constexpr uint32_t kOffDifficultySlotATextCtx   = 0x01E4u;
    static constexpr uint32_t kOffDifficultySlotBTextCtx   = 0x0220u;
    static constexpr uint32_t kTotalSizeBytes              = abi_anchors::kGTitleCtxSizeBytes;

    GTitleCtxView(vj::runtime::Memory& mem, uint32_t base_vaddr) noexcept
        : mem_(&mem), base_vaddr_(base_vaddr) {}

    // Resolves from g_title_ctx_ptr_addr, falling back to verified g_title_ctx_bss_addr if null.
    [[nodiscard]] static GTitleCtxView resolve_from_globals(vj::runtime::Memory& mem) noexcept;

    [[nodiscard]] uint32_t base_vaddr() const noexcept { return base_vaddr_; }
    [[nodiscard]] bool is_valid() const noexcept;

    [[nodiscard]] int8_t major_state() const noexcept;
    bool set_major_state(int8_t val);

    [[nodiscard]] int8_t sub_state() const noexcept;
    bool set_sub_state(int8_t val);

    [[nodiscard]] uint8_t prog_scan_state() const noexcept;
    bool set_prog_scan_state(uint8_t val);

    [[nodiscard]] uint8_t prog_scan_cursor() const noexcept;
    bool set_prog_scan_cursor(uint8_t val);

    [[nodiscard]] uint8_t difficulty_cursor_or_ready() const noexcept;
    bool set_difficulty_cursor_or_ready(uint8_t val);

    [[nodiscard]] uint32_t prog_scan_timer_frames() const noexcept;
    bool set_prog_scan_timer_frames(uint32_t frames);

    [[nodiscard]] float title_transition_param() const noexcept;
    bool set_title_transition_param(float param);

    [[nodiscard]] uint32_t intro_frame_counter() const noexcept;
    bool set_intro_frame_counter(uint32_t frames);

    [[nodiscard]] uint32_t async_dat_req_handle() const noexcept;
    bool set_async_dat_req_handle(uint32_t handle);

    [[nodiscard]] int8_t title_menu_phase() const noexcept;
    bool set_title_menu_phase(int8_t phase);

    [[nodiscard]] uint32_t logo_root_obj() const noexcept;
    bool set_logo_root_obj(uint32_t ptr);

    [[nodiscard]] uint32_t logo_layer_obj(size_t index) const noexcept;
    bool set_logo_layer_obj(size_t index, uint32_t ptr);

    [[nodiscard]] uint32_t title_menu_panel_obj() const noexcept;
    bool set_title_menu_panel_obj(uint32_t ptr);

    [[nodiscard]] uint32_t difficulty_header_obj() const noexcept;
    bool set_difficulty_header_obj(uint32_t ptr);

    [[nodiscard]] uint32_t difficulty_slot_a_vaddr() const noexcept {
        return base_vaddr_ + kOffDifficultySlotATextCtx;
    }
    [[nodiscard]] uint32_t difficulty_slot_b_vaddr() const noexcept {
        return base_vaddr_ + kOffDifficultySlotBTextCtx;
    }

private:
    vj::runtime::Memory* mem_        = nullptr;
    uint32_t             base_vaddr_ = 0u;
};

// ============================================================================
// GcPadStateView — Verified Port 0 PAD State (held / trig / release / repeat)
// ============================================================================

class GcPadStateView {
public:
    static constexpr uint32_t kOffHeld    = 0x00u;
    static constexpr uint32_t kOffTrig    = 0x04u;
    static constexpr uint32_t kOffRelease = 0x08u;
    static constexpr uint32_t kOffRepeat  = 0x0Cu;
    static constexpr uint32_t kSpanBytes  = 0x10u;

    GcPadStateView(vj::runtime::Memory& mem, uint32_t base_vaddr = abi_anchors::kPort0HeldAddr) noexcept
        : mem_(&mem), base_vaddr_(base_vaddr) {}

    [[nodiscard]] static GcPadStateView port0(vj::runtime::Memory& mem) noexcept {
        return GcPadStateView(mem, abi_anchors::kPort0HeldAddr);
    }

    [[nodiscard]] uint32_t base_vaddr() const noexcept { return base_vaddr_; }
    [[nodiscard]] bool is_valid() const noexcept;

    [[nodiscard]] uint32_t held() const noexcept;
    bool set_held(uint32_t mask);

    [[nodiscard]] uint32_t trig() const noexcept;
    bool set_trig(uint32_t mask);

    [[nodiscard]] uint32_t release() const noexcept;
    bool set_release(uint32_t mask);

    [[nodiscard]] uint32_t repeat() const noexcept;
    bool set_repeat(uint32_t mask);

    // Atomically updates held, trig (newly pressed), and release (newly released) from new_held.
    bool update_from_held(uint32_t new_held);

private:
    vj::runtime::Memory* mem_        = nullptr;
    uint32_t             base_vaddr_ = abi_anchors::kPort0HeldAddr;
};

} // namespace vj::decompiled
