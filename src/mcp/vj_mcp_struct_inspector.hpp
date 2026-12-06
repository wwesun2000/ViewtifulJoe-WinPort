#pragma once

// ============================================================================
// Viewtiful Joe WinPort — MCP Live GVFJ08 Memory Struct Inspector
// Decodes verified g_sys (+0xA4..+0x1B8C), g_title_ctx (+0x00..+0x1A8), and
// Port 0 PAD (+0x26F7B4..+0x26F7C0) big-endian MEM1 structs into deterministic
// JSON reports with strict null-pointer and bounds guards.
// Standalone C++20, zero Win32 header dependency.
// Uses distinct StructInsp* identifiers to coexist cleanly with
// vj_mcp_memory_watch.hpp and vj_mcp_unified_router.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace vj::mcp {

namespace struct_insp_anchors {

inline constexpr uint32_t kMem1CachedBase   = (uint32_t{1u} << 31u);
inline constexpr uint32_t kMem1UncachedBase = (uint32_t{3u} << 30u);
inline constexpr uint32_t kMem1SizeBytes    = 24u * 1024u * 1024u; // 24 MiB
inline constexpr uint32_t kMem1SafeLowFloor = 0x00003100u;

// Verified GVFJ08 Rev 0 MEM1 global pointer addresses
inline constexpr uint32_t kGSysPtrAddr      = kMem1CachedBase | 0x00338F90u;
inline constexpr uint32_t kGSysFlagsAddr    = kMem1CachedBase | 0x00338F94u;
inline constexpr uint32_t kGTitleCtxPtrAddr = kMem1CachedBase | 0x00339024u;
inline constexpr uint32_t kGTitleCtxBssAddr = kMem1CachedBase | 0x0030C9A0u;
inline constexpr uint32_t kGTitleCtxSize    = 664u;

inline constexpr uint32_t kPort0HeldAddr    = kMem1CachedBase | 0x0026F7B4u;
inline constexpr uint32_t kPort0TrigAddr    = kMem1CachedBase | 0x0026F7B8u;
inline constexpr uint32_t kPort0ReleaseAddr = kMem1CachedBase | 0x0026F7BCu;
inline constexpr uint32_t kPort0RepeatAddr  = kMem1CachedBase | 0x0026F7C0u;

// Verified g_sys field offsets
inline constexpr uint32_t kGSysOffViewportX           = 0x00A4u;
inline constexpr uint32_t kGSysOffViewportY           = 0x00A8u;
inline constexpr uint32_t kGSysOffViewportW           = 0x00ACu;
inline constexpr uint32_t kGSysOffViewportH           = 0x00B0u;
inline constexpr uint32_t kGSysOffMainLoopFrameCount  = 0x00B4u;
inline constexpr uint32_t kGSysOffXfbFrontPtr         = 0x00C4u;
inline constexpr uint32_t kGSysOffXfbBackPtr          = 0x00C8u;
inline constexpr uint32_t kGSysOffXfbActiveDrawPtr    = 0x00CCu;
inline constexpr uint32_t kGSysOffLastViRetraceCount  = 0x00D0u;
inline constexpr uint32_t kGSysOffDifficultyUnlocks   = 0x00D4u;
inline constexpr uint32_t kGSysOffVfxActiveBitmask    = 0x0AB8u;
inline constexpr uint32_t kGSysOffDisplayFadeState    = 0x0CC4u;
inline constexpr uint32_t kGSysOffCameraFovyDeg       = 0x1B8Cu;
inline constexpr uint32_t kGSysMinRequiredSpan        = 0x1B90u;

// Verified g_title_ctx field offsets
inline constexpr uint32_t kTitleOffMajorState         = 0x0000u;
inline constexpr uint32_t kTitleOffSubState           = 0x0001u;
inline constexpr uint32_t kTitleOffProgScanState      = 0x0002u;
inline constexpr uint32_t kTitleOffProgScanCursor     = 0x0003u;
inline constexpr uint32_t kTitleOffDifficultyReady    = 0x0006u;
inline constexpr uint32_t kTitleOffProgScanTimer      = 0x000Cu;
inline constexpr uint32_t kTitleOffIntroFrameCounter  = 0x0030u;
inline constexpr uint32_t kTitleOffTitleMenuPhase     = 0x003Cu;

// VFX active bitmask flags
inline constexpr uint32_t kVfxBitSlow = 0x00000001u;
inline constexpr uint32_t kVfxBitMach = 0x00000002u;
inline constexpr uint32_t kVfxBitZoom = 0x00000004u;

// Difficulty unlock flags (g_sys+0xD4)
inline constexpr uint32_t kUnlockBitVRated      = 0x00000001u;
inline constexpr uint32_t kUnlockBitUltraVRated = 0x00000002u;

} // namespace struct_insp_anchors

using StructInspReadFn = std::function<bool(uint32_t vaddr, uint32_t length, std::vector<uint8_t>& out_bytes)>;

struct StructInspGSysSnapshot {
    bool     valid                    = false;
    uint32_t base_vaddr               = 0u;
    float    viewport_x               = 0.0f;
    float    viewport_y               = 0.0f;
    float    viewport_w               = 0.0f;
    float    viewport_h               = 0.0f;
    uint32_t main_loop_frame_counter  = 0u;
    uint32_t xfb_front_ptr            = 0u;
    uint32_t xfb_back_ptr             = 0u;
    uint32_t xfb_active_draw_ptr      = 0u;
    uint32_t last_vi_retrace_count    = 0u;
    uint32_t difficulty_unlock_flags  = 0u;
    bool     unlocked_v_rated         = false;
    bool     unlocked_ultra_v_rated   = false;
    uint32_t vfx_active_bitmask       = 0u;
    bool     vfx_slow_active          = false;
    bool     vfx_mach_active          = false;
    bool     vfx_zoom_active          = false;
    uint32_t display_fade_state       = 0u;
    float    camera_fovy_deg          = 0.0f;
    std::string error{};
};

struct StructInspTitleCtxSnapshot {
    bool     valid               = false;
    uint32_t base_vaddr          = 0u;
    uint8_t  title_major_state   = 0u;
    uint8_t  title_sub_state     = 0u;
    uint8_t  prog_scan_state     = 0u;
    uint8_t  prog_scan_cursor    = 0u;
    uint8_t  difficulty_ready    = 0u;
    uint32_t prog_scan_timer     = 0u;
    uint32_t intro_frame_counter = 0u;
    uint32_t title_menu_phase    = 0u;
    std::string error{};
};

struct StructInspPort0PadSnapshot {
    bool     valid        = false;
    uint32_t held_mask    = 0u;
    uint32_t trig_mask    = 0u;
    uint32_t release_mask = 0u;
    uint32_t repeat_mask  = 0u;
    std::string error{};
};

struct StructInspFullReport {
    StructInspGSysSnapshot     g_sys{};
    StructInspTitleCtxSnapshot g_title_ctx{};
    StructInspPort0PadSnapshot port0_pad{};
};

class VjMcpStructInspector {
public:
    explicit VjMcpStructInspector(StructInspReadFn reader);

    // Convenience helper creating a bounds-checked reader over a flat 24 MiB MEM1 buffer.
    [[nodiscard]] static StructInspReadFn make_flat_mem1_reader(std::span<const uint8_t> mem1_bytes);

    // Validates that [vaddr, vaddr + span_bytes) lies inside valid MEM1 cached/uncached range.
    [[nodiscard]] static bool is_valid_mem1_range(uint32_t vaddr, uint32_t span_bytes) noexcept;

    [[nodiscard]] StructInspGSysSnapshot     inspect_g_sys() const;
    [[nodiscard]] StructInspTitleCtxSnapshot inspect_g_title_ctx() const;
    [[nodiscard]] StructInspPort0PadSnapshot inspect_port0_pad() const;
    [[nodiscard]] StructInspFullReport       inspect_all() const;

    [[nodiscard]] std::string format_full_report_json(const StructInspFullReport& report) const;
    [[nodiscard]] std::string inspect_all_json() const;

private:
    bool read_be_u32(uint32_t vaddr, uint32_t& out_val) const;
    bool read_be_f32(uint32_t vaddr, float& out_val) const;
    bool read_u8(uint32_t vaddr, uint8_t& out_val) const;
    static std::string format_hex32(uint32_t v);

    StructInspReadFn reader_{};
};

} // namespace vj::mcp
