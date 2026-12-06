#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher Win32 Per-Monitor DPI v2 Rect
// Layout Solver (DEC-004 Strictly Static Zero-Motion Model)
// Scales fixed comic grid rects cleanly from 96 DPI (100 percent) to 288 DPI
// (300 percent) with exact integer pixel snapping and pairwise non-overlapping
// margin enforcement between adjacent widgets.
// Zero Win32 headers, zero timers, zero animations, standalone C++20.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::launcher {

struct DpiSolverRect {
    int32_t x      = 0;
    int32_t y      = 0;
    int32_t width  = 0;
    int32_t height = 0;

    [[nodiscard]] constexpr int32_t right() const noexcept { return x + width; }
    [[nodiscard]] constexpr int32_t bottom() const noexcept { return y + height; }
    [[nodiscard]] constexpr bool is_valid() const noexcept { return width > 0 && height > 0; }
};

struct DpiSolverWidgetSpec {
    std::string   id{};
    DpiSolverRect logical_rect{};
    int32_t       min_margin_logical_px = 4;
};

struct DpiSolverSolvedWidget {
    std::string   id{};
    DpiSolverRect physical_rect{};
    int32_t       applied_margin_px    = 0;
    bool          adjusted_for_overlap = false;
};

struct DpiSolverResult {
    uint32_t                           clamped_dpi           = 96u;
    uint32_t                           scale_percent         = 100u;
    DpiSolverRect                      canvas_rect{};
    std::vector<DpiSolverSolvedWidget> widgets{};
    bool                               zero_pairwise_overlap = true;
    bool                               all_within_canvas     = true;
    std::size_t                        overlap_resolutions   = 0u;
};

struct DpiSolverStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_win32_headers      = false;
};

class VjLauncherDpiLayoutSolver {
public:
    static constexpr uint32_t kSolverBaseDpi = 96u;
    static constexpr uint32_t kSolverMinDpi  = 96u;  // 100 percent
    static constexpr uint32_t kSolverMaxDpi  = 288u; // 300 percent

    VjLauncherDpiLayoutSolver() = default;

    // Clamps DPI cleanly to [96, 288] (100 percent .. 300 percent).
    [[nodiscard]] static constexpr uint32_t clamp_dpi(uint32_t raw_dpi) noexcept {
        if (raw_dpi < kSolverMinDpi) return kSolverMinDpi;
        if (raw_dpi > kSolverMaxDpi) return kSolverMaxDpi;
        return raw_dpi;
    }

    // Converts DPI to integer percentage (e.g. 96->100, 120->125, 144->150, 192->200, 288->300).
    [[nodiscard]] static constexpr uint32_t dpi_to_percent(uint32_t raw_dpi) noexcept {
        const uint32_t d = clamp_dpi(raw_dpi);
        return (d * 100u + (kSolverBaseDpi / 2u)) / kSolverBaseDpi;
    }

    // Exact integer pixel snapping for logical coordinates at a target DPI.
    [[nodiscard]] static constexpr int32_t scale_px(int32_t logical_px, uint32_t raw_dpi) noexcept {
        if (logical_px == 0) return 0;
        const uint32_t d = clamp_dpi(raw_dpi);
        const bool neg = (logical_px < 0);
        const int64_t mag = neg ? -static_cast<int64_t>(logical_px) : static_cast<int64_t>(logical_px);
        const int64_t scaled = (mag * static_cast<int64_t>(d) + static_cast<int64_t>(kSolverBaseDpi / 2u))
                             / static_cast<int64_t>(kSolverBaseDpi);
        const int32_t out = (scaled < 1) ? 1 : static_cast<int32_t>(scaled);
        return neg ? -out : out;
    }

    // Tests whether two rectangles overlap strictly (or violate a minimum positive margin).
    [[nodiscard]] static constexpr bool rects_overlap(const DpiSolverRect& a,
                                                      const DpiSolverRect& b,
                                                      int32_t min_gap_px = 0) noexcept {
        return (a.x < b.right() + min_gap_px) &&
               (b.x < a.right() + min_gap_px) &&
               (a.y < b.bottom() + min_gap_px) &&
               (b.y < a.bottom() + min_gap_px);
    }

    // Tests whether inner rect is fully contained inside outer canvas rect.
    [[nodiscard]] static constexpr bool rect_inside_canvas(const DpiSolverRect& inner,
                                                           const DpiSolverRect& canvas) noexcept {
        return inner.is_valid() &&
               (inner.x >= canvas.x) &&
               (inner.y >= canvas.y) &&
               (inner.right() <= canvas.right()) &&
               (inner.bottom() <= canvas.bottom());
    }

    // Solves physical pixel rects for a fixed comic grid at raw_dpi, enforcing
    // integer pixel snapping, canvas bounds, and non-overlapping adjacent margins.
    [[nodiscard]] DpiSolverResult solve_layout(
        int32_t logical_canvas_w,
        int32_t logical_canvas_h,
        uint32_t raw_dpi,
        const std::vector<DpiSolverWidgetSpec>& specs) const;

    // Convenience helper returning the canonical static launcher comic grid (960x600 logical).
    [[nodiscard]] static std::vector<DpiSolverWidgetSpec> default_comic_grid_specs();

    // DEC-004 static-only compliance descriptor.
    [[nodiscard]] static constexpr DpiSolverStaticCompliance static_compliance() noexcept {
        return DpiSolverStaticCompliance{true, false, false, false};
    }
};

} // namespace vj::launcher
