#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Comic Launcher Pure GDI / Offscreen DIB
// Painters Library (DEC-004 Strictly Zero-Motion)
// Provides deterministic DPI-scaled offscreen DIB comic panel painters and
// optional Win32 HDC static blit helper (implemented in .cpp only).
// Strictly ZERO timers, ZERO animations, ZERO alpha fades, ZERO Win32 headers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "vj_launcher_dpi_layout_solver.hpp"
#include "vj_launcher_layout.hpp"

namespace vj::launcher {

struct StaticDibSurface {
    int32_t              width  = 0;
    int32_t              height = 0;
    std::vector<uint8_t> rgba_pixels{}; // Top-down RGBA8888 (4 bytes/pixel)

    StaticDibSurface() = default;
    StaticDibSurface(int32_t w, int32_t h, uint32_t clear_rgba = palette::kDeepCelNavy);

    void resize_and_clear(int32_t w, int32_t h, uint32_t clear_rgba = palette::kDeepCelNavy);
    void clear(uint32_t rgba);
    [[nodiscard]] bool is_valid() const noexcept { return width > 0 && height > 0 && rgba_pixels.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u; }
    [[nodiscard]] uint32_t get_pixel_rgba(int32_t x, int32_t y) const noexcept;
    [[nodiscard]] std::size_t count_non_black_pixels() const noexcept;
    [[nodiscard]] std::size_t count_color_pixels(uint32_t rgba) const noexcept;
    [[nodiscard]] std::vector<uint8_t> export_dib_bgra32() const;
};

struct PaintMetrics {
    DpiSolverRect physical_rect{};
    std::size_t   pixels_written        = 0u;
    std::size_t   ink_pixels_written    = 0u;
    std::size_t   swatch_pixels_written = 0u;
    bool          clipped_out_of_bounds = false;
    bool          ok                    = false;
};

struct ComicRegionBadgeData {
    std::string game_id        = "GVFJ08";
    std::string region_label   = "NTSC-J";
    bool        iso_verified   = true;
    bool        sweet_mode     = true;
    uint32_t    accent_rgba    = palette::kCelCyan;
};

struct GfxCapabilityCardData {
    std::string adapter_name{};
    std::string backend_label  = "VK1.3";
    uint64_t    vram_mib       = 4096ull;
    uint64_t    estimated_mib  = 1024ull;
    bool        ready          = true;
    bool        selected       = false;
};

struct ModPriorityRowData {
    std::string display_name{};
    std::string version        = "1.0";
    bool        enabled        = true;
    int32_t     priority       = 0;
};

struct SaveSlotCardData {
    std::string slot_label     = "SLOT A";
    std::string file_name{};
    bool        crc_healthy    = true;
    bool        has_backup     = false;
};

struct AccessibilitySummaryData {
    uint32_t subtitle_scale_percent = 100u;
    bool     high_contrast_bubbles  = false;
    bool     flash_dampen_active    = false;
    bool     vfx_assist_toggle      = false;
    uint32_t bubble_bg_rgba         = palette::kComicPaperCream;
    uint32_t bubble_text_rgba       = palette::kComicInkBlack;
    uint32_t bubble_border_rgba     = palette::kComicInkBlack;
};

struct KeycapChipData {
    std::string keycap_glyph{};
    std::string action_label{};
    uint32_t    chip_accent_rgba = palette::kVfxGold;
};

struct GdiPainterStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_alpha_blend        = false;
    bool uses_win32_headers      = false;
};

// Pure static offscreen DIB comic painters (DEC-004: zero timers, zero animations)
[[nodiscard]] PaintMetrics paint_comic_region_badge(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    const ComicRegionBadgeData& data);

[[nodiscard]] PaintMetrics paint_gfx_capability_grid(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    std::span<const GfxCapabilityCardData> rows);

[[nodiscard]] PaintMetrics paint_mod_priority_rows(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    std::span<const ModPriorityRowData> rows,
    std::size_t selected_index);

[[nodiscard]] PaintMetrics paint_save_slot_cards(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    std::span<const SaveSlotCardData> cards);

[[nodiscard]] PaintMetrics paint_accessibility_summary(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    const AccessibilitySummaryData& data);

[[nodiscard]] PaintMetrics paint_keycap_footer_bar(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    std::span<const KeycapChipData> chips);

// Static opaque blit to a Win32 HDC (void* to avoid Win32 headers in .hpp; no-op on non-Win32).
[[nodiscard]] bool blit_static_dib_to_hdc(
    void* native_hdc,
    const StaticDibSurface& surface,
    int32_t dst_x,
    int32_t dst_y) noexcept;

[[nodiscard]] constexpr GdiPainterStaticCompliance static_gdi_painter_compliance() noexcept {
    return GdiPainterStaticCompliance{true, false, false, false, false};
}

} // namespace vj::launcher
