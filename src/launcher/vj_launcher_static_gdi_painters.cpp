#include "vj_launcher_static_gdi_painters.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace vj::launcher {

namespace {

inline void put_pixel_checked(
    StaticDibSurface& dst,
    int32_t x,
    int32_t y,
    uint32_t rgba,
    PaintMetrics& metrics) noexcept {
    if (x < 0 || y < 0 || x >= dst.width || y >= dst.height) {
        metrics.clipped_out_of_bounds = true;
        return;
    }
    const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(dst.width) +
                             static_cast<std::size_t>(x)) * 4u;
    dst.rgba_pixels[idx + 0u] = static_cast<uint8_t>((rgba >> 24) & 0xFFu);
    dst.rgba_pixels[idx + 1u] = static_cast<uint8_t>((rgba >> 16) & 0xFFu);
    dst.rgba_pixels[idx + 2u] = static_cast<uint8_t>((rgba >> 8) & 0xFFu);
    dst.rgba_pixels[idx + 3u] = static_cast<uint8_t>(rgba & 0xFFu);
    ++metrics.pixels_written;
    if (rgba == palette::kComicInkBlack) {
        ++metrics.ink_pixels_written;
    } else if ((rgba & 0xFFFFFF00u) != 0u) {
        ++metrics.swatch_pixels_written;
    }
}

void fill_rect_solid(
    StaticDibSurface& dst,
    const DpiSolverRect& r,
    uint32_t rgba,
    PaintMetrics& metrics) noexcept {
    if (!r.is_valid()) {
        return;
    }
    for (int32_t py = r.y; py < r.bottom(); ++py) {
        for (int32_t px = r.x; px < r.right(); ++px) {
            put_pixel_checked(dst, px, py, rgba, metrics);
        }
    }
}

void stroke_rect_border(
    StaticDibSurface& dst,
    const DpiSolverRect& r,
    int32_t thickness,
    uint32_t rgba,
    PaintMetrics& metrics) noexcept {
    if (!r.is_valid() || thickness <= 0) {
        return;
    }
    const int32_t t = std::min<int32_t>(thickness, std::min<int32_t>(r.width, r.height) / 2);
    const int32_t eff_t = std::max<int32_t>(1, t);
    fill_rect_solid(dst, DpiSolverRect{r.x, r.y, r.width, eff_t}, rgba, metrics);
    fill_rect_solid(dst, DpiSolverRect{r.x, r.bottom() - eff_t, r.width, eff_t}, rgba, metrics);
    fill_rect_solid(dst, DpiSolverRect{r.x, r.y, eff_t, r.height}, rgba, metrics);
    fill_rect_solid(dst, DpiSolverRect{r.right() - eff_t, r.y, eff_t, r.height}, rgba, metrics);
}

void draw_comic_panel_frame(
    StaticDibSurface& dst,
    const DpiSolverRect& rect,
    int32_t border_px,
    int32_t shadow_px,
    uint32_t fill_rgba,
    uint32_t border_rgba,
    PaintMetrics& metrics) noexcept {
    if (!rect.is_valid()) {
        return;
    }
    // Keep shadow inside the allocated panel rect so zero pixels ever clip outside rect.
    const int32_t sh = std::min<int32_t>(shadow_px, std::min<int32_t>(rect.width, rect.height) / 6);
    const DpiSolverRect body{
        rect.x,
        rect.y,
        std::max<int32_t>(1, rect.width - sh),
        std::max<int32_t>(1, rect.height - sh)
    };
    if (sh > 0) {
        fill_rect_solid(dst, DpiSolverRect{body.x + sh, body.y + sh, body.width, body.height},
                        palette::kComicInkBlack, metrics);
    }
    fill_rect_solid(dst, body, fill_rgba, metrics);
    stroke_rect_border(dst, body, border_px, border_rgba, metrics);
}

// Compact deterministic 3x5 bitmap font glyph rows for crisp offscreen DIB text.
uint16_t glyph_bits_3x5(char raw_ch) noexcept {
    const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw_ch)));
    switch (c) {
        case '0': return 0b111'101'101'101'111u;
        case '1': return 0b010'110'010'010'111u;
        case '2': return 0b111'001'111'100'111u;
        case '3': return 0b111'001'111'001'111u;
        case '4': return 0b101'101'111'001'001u;
        case '5': return 0b111'100'111'001'111u;
        case '6': return 0b111'100'111'101'111u;
        case '7': return 0b111'001'010'010'010u;
        case '8': return 0b111'101'111'101'111u;
        case '9': return 0b111'101'111'001'111u;
        case 'A': return 0b010'101'111'101'101u;
        case 'B': return 0b110'101'110'101'110u;
        case 'C': return 0b111'100'100'100'111u;
        case 'D': return 0b110'101'101'101'110u;
        case 'E': return 0b111'100'110'100'111u;
        case 'F': return 0b111'100'110'100'100u;
        case 'G': return 0b111'100'101'101'111u;
        case 'H': return 0b101'101'111'101'101u;
        case 'I': return 0b111'010'010'010'111u;
        case 'J': return 0b001'001'001'101'111u;
        case 'K': return 0b101'101'110'101'101u;
        case 'L': return 0b100'100'100'100'111u;
        case 'M': return 0b101'111'101'101'101u;
        case 'N': return 0b111'101'101'101'101u;
        case 'O': return 0b111'101'101'101'111u;
        case 'P': return 0b111'101'111'100'100u;
        case 'Q': return 0b111'101'101'111'001u;
        case 'R': return 0b110'101'110'101'101u;
        case 'S': return 0b111'100'111'001'111u;
        case 'T': return 0b111'010'010'010'010u;
        case 'U': return 0b101'101'101'101'111u;
        case 'V': return 0b101'101'101'101'010u;
        case 'W': return 0b101'101'101'111'101u;
        case 'X': return 0b101'101'010'101'101u;
        case 'Y': return 0b101'101'010'010'010u;
        case 'Z': return 0b111'001'010'100'111u;
        case '-': return 0b000'000'111'000'000u;
        case '.': return 0b000'000'000'000'010u;
        case ':': return 0b000'010'000'010'000u;
        case '[': return 0b110'100'100'100'110u;
        case ']': return 0b011'001'001'001'011u;
        case '+': return 0b000'010'111'010'000u;
        case ' ': return 0u;
        default:  return 0b111'000'111'000'111u;
    }
}

void draw_bitmap_label_clipped(
    StaticDibSurface& dst,
    const DpiSolverRect& bounds,
    int32_t start_x,
    int32_t start_y,
    int32_t pixel_scale,
    std::string_view text,
    uint32_t rgba,
    PaintMetrics& metrics) noexcept {
    if (!bounds.is_valid() || text.empty()) {
        return;
    }
    const int32_t s = std::max<int32_t>(1, pixel_scale);
    const int32_t adv = 4 * s;
    int32_t cursor_x = start_x;
    for (char ch : text) {
        if (cursor_x + 3 * s > bounds.right()) {
            break;
        }
        const uint16_t bits = glyph_bits_3x5(ch);
        for (int32_t row = 0; row < 5; ++row) {
            for (int32_t col = 0; col < 3; ++col) {
                const int shift = (4 - row) * 3 + (2 - col);
                if (((bits >> shift) & 1u) != 0u) {
                    const int32_t gx = cursor_x + col * s;
                    const int32_t gy = start_y + row * s;
                    if (gx >= bounds.x && gy >= bounds.y &&
                        (gx + s) <= bounds.right() && (gy + s) <= bounds.bottom()) {
                        fill_rect_solid(dst, DpiSolverRect{gx, gy, s, s}, rgba, metrics);
                    }
                }
            }
        }
        cursor_x += adv;
    }
}

DpiSolverRect scale_logical_rect(const DpiSolverRect& lr, uint32_t dpi) noexcept {
    return DpiSolverRect{
        VjLauncherDpiLayoutSolver::scale_px(lr.x, dpi),
        VjLauncherDpiLayoutSolver::scale_px(lr.y, dpi),
        VjLauncherDpiLayoutSolver::scale_px(lr.width, dpi),
        VjLauncherDpiLayoutSolver::scale_px(lr.height, dpi)
    };
}

bool prepare_panel(
    const StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    PaintMetrics& metrics) noexcept {
    if (!dst.is_valid() || !logical_rect.is_valid()) {
        return false;
    }
    metrics.physical_rect = scale_logical_rect(logical_rect, dpi);
    if (!metrics.physical_rect.is_valid()) {
        return false;
    }
    const DpiSolverRect canvas{0, 0, dst.width, dst.height};
    if (!VjLauncherDpiLayoutSolver::rect_inside_canvas(metrics.physical_rect, canvas)) {
        metrics.clipped_out_of_bounds = true;
    }
    return true;
}

} // namespace

StaticDibSurface::StaticDibSurface(int32_t w, int32_t h, uint32_t clear_rgba) {
    resize_and_clear(w, h, clear_rgba);
}

void StaticDibSurface::resize_and_clear(int32_t w, int32_t h, uint32_t clear_rgba) {
    if (w <= 0 || h <= 0) {
        width = 0;
        height = 0;
        rgba_pixels.clear();
        return;
    }
    width  = w;
    height = h;
    rgba_pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4u, uint8_t{0});
    clear(clear_rgba);
}

void StaticDibSurface::clear(uint32_t rgba) {
    const uint8_t r = static_cast<uint8_t>((rgba >> 24) & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((rgba >> 16) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((rgba >> 8) & 0xFFu);
    const uint8_t a = static_cast<uint8_t>(rgba & 0xFFu);
    for (std::size_t i = 0u; i + 3u < rgba_pixels.size(); i += 4u) {
        rgba_pixels[i + 0u] = r;
        rgba_pixels[i + 1u] = g;
        rgba_pixels[i + 2u] = b;
        rgba_pixels[i + 3u] = a;
    }
}

uint32_t StaticDibSurface::get_pixel_rgba(int32_t x, int32_t y) const noexcept {
    if (!is_valid() || x < 0 || y < 0 || x >= width || y >= height) {
        return 0u;
    }
    const std::size_t idx = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                             static_cast<std::size_t>(x)) * 4u;
    return (static_cast<uint32_t>(rgba_pixels[idx + 0u]) << 24) |
           (static_cast<uint32_t>(rgba_pixels[idx + 1u]) << 16) |
           (static_cast<uint32_t>(rgba_pixels[idx + 2u]) << 8)  |
           static_cast<uint32_t>(rgba_pixels[idx + 3u]);
}

std::size_t StaticDibSurface::count_non_black_pixels() const noexcept {
    std::size_t count = 0u;
    for (std::size_t i = 0u; i + 3u < rgba_pixels.size(); i += 4u) {
        if (rgba_pixels[i + 0u] != 0u || rgba_pixels[i + 1u] != 0u || rgba_pixels[i + 2u] != 0u) {
            ++count;
        }
    }
    return count;
}

std::size_t StaticDibSurface::count_color_pixels(uint32_t rgba) const noexcept {
    const uint8_t r = static_cast<uint8_t>((rgba >> 24) & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((rgba >> 16) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((rgba >> 8) & 0xFFu);
    const uint8_t a = static_cast<uint8_t>(rgba & 0xFFu);
    std::size_t count = 0u;
    for (std::size_t i = 0u; i + 3u < rgba_pixels.size(); i += 4u) {
        if (rgba_pixels[i + 0u] == r && rgba_pixels[i + 1u] == g &&
            rgba_pixels[i + 2u] == b && rgba_pixels[i + 3u] == a) {
            ++count;
        }
    }
    return count;
}

std::vector<uint8_t> StaticDibSurface::export_dib_bgra32() const {
    std::vector<uint8_t> bgra(rgba_pixels.size(), uint8_t{0});
    for (std::size_t i = 0u; i + 3u < rgba_pixels.size(); i += 4u) {
        bgra[i + 0u] = rgba_pixels[i + 2u];
        bgra[i + 1u] = rgba_pixels[i + 1u];
        bgra[i + 2u] = rgba_pixels[i + 0u];
        bgra[i + 3u] = rgba_pixels[i + 3u];
    }
    return bgra;
}

PaintMetrics paint_comic_region_badge(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    const ComicRegionBadgeData& data) {
    PaintMetrics m{};
    if (!prepare_panel(dst, logical_rect, dpi, m)) {
        return m;
    }

    const int32_t border_px = VjLauncherDpiLayoutSolver::scale_px(kComicBorderPx, dpi);
    const int32_t shadow_px = VjLauncherDpiLayoutSolver::scale_px(kHardShadowOffset, dpi);
    const uint32_t bg = data.iso_verified ? data.accent_rgba : palette::kHeroCrimson;

    draw_comic_panel_frame(dst, m.physical_rect, border_px, shadow_px,
                           bg, palette::kComicInkBlack, m);

    const int32_t pad = VjLauncherDpiLayoutSolver::scale_px(8, dpi);
    const int32_t scale = std::max<int32_t>(1, VjLauncherDpiLayoutSolver::scale_px(2, dpi));
    const DpiSolverRect inner{
        m.physical_rect.x + border_px + pad,
        m.physical_rect.y + border_px + pad,
        std::max<int32_t>(1, m.physical_rect.width - shadow_px - 2 * (border_px + pad)),
        std::max<int32_t>(1, m.physical_rect.height - shadow_px - 2 * (border_px + pad))
    };

    const uint32_t text_col = data.iso_verified ? palette::kComicInkBlack : palette::kComicPaperCream;
    draw_bitmap_label_clipped(dst, inner, inner.x, inner.y, scale, data.game_id, text_col, m);
    draw_bitmap_label_clipped(dst, inner, inner.x, inner.y + 7 * scale, scale, data.region_label, text_col, m);

    if (data.sweet_mode) {
        const int32_t pill_w = std::min<int32_t>(inner.width / 2, VjLauncherDpiLayoutSolver::scale_px(72, dpi));
        const int32_t pill_h = std::min<int32_t>(inner.height, VjLauncherDpiLayoutSolver::scale_px(18, dpi));
        const DpiSolverRect pill{inner.right() - pill_w, inner.y, pill_w, pill_h};
        fill_rect_solid(dst, pill, palette::kVfxGold, m);
        stroke_rect_border(dst, pill, std::max<int32_t>(1, border_px / 2), palette::kComicInkBlack, m);
    }

    m.ok = !m.clipped_out_of_bounds;
    return m;
}

PaintMetrics paint_gfx_capability_grid(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    std::span<const GfxCapabilityCardData> rows) {
    PaintMetrics m{};
    if (!prepare_panel(dst, logical_rect, dpi, m)) {
        return m;
    }

    const int32_t border_px = VjLauncherDpiLayoutSolver::scale_px(kComicBorderPx, dpi);
    const int32_t shadow_px = VjLauncherDpiLayoutSolver::scale_px(kHardShadowOffset, dpi);
    draw_comic_panel_frame(dst, m.physical_rect, border_px, shadow_px,
                           palette::kComicPaperCream, palette::kComicInkBlack, m);

    const int32_t pad = VjLauncherDpiLayoutSolver::scale_px(6, dpi);
    const int32_t usable_w = std::max<int32_t>(1, m.physical_rect.width - shadow_px - 2 * (border_px + pad));
    const int32_t usable_h = std::max<int32_t>(1, m.physical_rect.height - shadow_px - 2 * (border_px + pad));
    const int32_t base_x = m.physical_rect.x + border_px + pad;
    const int32_t base_y = m.physical_rect.y + border_px + pad;

    const std::size_t n = std::min<std::size_t>(rows.size(), 4u);
    if (n > 0u) {
        const int32_t gap = VjLauncherDpiLayoutSolver::scale_px(4, dpi);
        const int32_t row_h = std::max<int32_t>(8, (usable_h - gap * static_cast<int32_t>(n - 1u)) / static_cast<int32_t>(n));
        const int32_t scale = std::max<int32_t>(1, VjLauncherDpiLayoutSolver::scale_px(1, dpi));
        for (std::size_t i = 0u; i < n; ++i) {
            const int32_t ry = base_y + static_cast<int32_t>(i) * (row_h + gap);
            if (ry + row_h > base_y + usable_h) {
                break;
            }
            const DpiSolverRect row_r{base_x, ry, usable_w, row_h};
            const uint32_t row_bg = rows[i].selected ? palette::kVfxGold : palette::kComicPaperCream;
            const uint32_t row_border = rows[i].ready ? palette::kComicInkBlack : palette::kHeroCrimson;
            fill_rect_solid(dst, row_r, row_bg, m);
            stroke_rect_border(dst, row_r, std::max<int32_t>(1, border_px / 2), row_border, m);

            // VRAM utilization bar
            const int32_t bar_w = std::max<int32_t>(8, usable_w / 3);
            const int32_t bar_h = std::max<int32_t>(4, row_h / 3);
            const DpiSolverRect bar_bg{row_r.right() - bar_w - pad, row_r.y + (row_h - bar_h) / 2, bar_w, bar_h};
            fill_rect_solid(dst, bar_bg, palette::kDeepCelNavy, m);
            const uint64_t denom = (rows[i].vram_mib > 0ull) ? rows[i].vram_mib : 1ull;
            const uint64_t numer = std::min<uint64_t>(rows[i].estimated_mib, denom);
            const int32_t fill_w = std::max<int32_t>(1, static_cast<int32_t>((static_cast<uint64_t>(bar_w) * numer) / denom));
            fill_rect_solid(dst, DpiSolverRect{bar_bg.x, bar_bg.y, fill_w, bar_h},
                            rows[i].ready ? palette::kCelCyan : palette::kHeroCrimson, m);

            draw_bitmap_label_clipped(dst, row_r, row_r.x + pad, row_r.y + pad, scale,
                                      rows[i].backend_label, palette::kComicInkBlack, m);
        }
    }

    m.ok = !m.clipped_out_of_bounds;
    return m;
}

PaintMetrics paint_mod_priority_rows(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    std::span<const ModPriorityRowData> rows,
    std::size_t selected_index) {
    PaintMetrics m{};
    if (!prepare_panel(dst, logical_rect, dpi, m)) {
        return m;
    }

    const int32_t border_px = VjLauncherDpiLayoutSolver::scale_px(kComicBorderPx, dpi);
    const int32_t shadow_px = VjLauncherDpiLayoutSolver::scale_px(kHardShadowOffset, dpi);
    draw_comic_panel_frame(dst, m.physical_rect, border_px, shadow_px,
                           palette::kComicPaperCream, palette::kComicInkBlack, m);

    const int32_t pad = VjLauncherDpiLayoutSolver::scale_px(6, dpi);
    const int32_t usable_w = std::max<int32_t>(1, m.physical_rect.width - shadow_px - 2 * (border_px + pad));
    const int32_t usable_h = std::max<int32_t>(1, m.physical_rect.height - shadow_px - 2 * (border_px + pad));
    const int32_t base_x = m.physical_rect.x + border_px + pad;
    const int32_t base_y = m.physical_rect.y + border_px + pad;

    const std::size_t n = std::min<std::size_t>(rows.size(), 5u);
    if (n > 0u) {
        const int32_t gap = VjLauncherDpiLayoutSolver::scale_px(4, dpi);
        const int32_t row_h = std::max<int32_t>(8, (usable_h - gap * static_cast<int32_t>(n - 1u)) / static_cast<int32_t>(n));
        const int32_t scale = std::max<int32_t>(1, VjLauncherDpiLayoutSolver::scale_px(1, dpi));
        for (std::size_t i = 0u; i < n; ++i) {
            const int32_t ry = base_y + static_cast<int32_t>(i) * (row_h + gap);
            if (ry + row_h > base_y + usable_h) {
                break;
            }
            const DpiSolverRect row_r{base_x, ry, usable_w, row_h};
            const bool is_sel = (i == selected_index);
            const uint32_t bg = is_sel ? palette::kCelCyan : palette::kComicPaperCream;
            fill_rect_solid(dst, row_r, bg, m);
            stroke_rect_border(dst, row_r, std::max<int32_t>(1, border_px / 2), palette::kComicInkBlack, m);

            const int32_t dot = std::max<int32_t>(4, row_h / 2);
            const DpiSolverRect chk{row_r.x + pad, row_r.y + (row_h - dot) / 2, dot, dot};
            fill_rect_solid(dst, chk, rows[i].enabled ? palette::kVfxGold : palette::kDeepCelNavy, m);
            stroke_rect_border(dst, chk, 1, palette::kComicInkBlack, m);

            draw_bitmap_label_clipped(dst, row_r, chk.right() + pad, row_r.y + pad, scale,
                                      rows[i].display_name, palette::kComicInkBlack, m);
        }
    }

    m.ok = !m.clipped_out_of_bounds;
    return m;
}

PaintMetrics paint_save_slot_cards(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    std::span<const SaveSlotCardData> cards) {
    PaintMetrics m{};
    if (!prepare_panel(dst, logical_rect, dpi, m)) {
        return m;
    }

    const int32_t border_px = VjLauncherDpiLayoutSolver::scale_px(kComicBorderPx, dpi);
    const int32_t shadow_px = VjLauncherDpiLayoutSolver::scale_px(kHardShadowOffset, dpi);
    draw_comic_panel_frame(dst, m.physical_rect, border_px, shadow_px,
                           palette::kDeepCelNavy, palette::kComicInkBlack, m);

    const int32_t pad = VjLauncherDpiLayoutSolver::scale_px(6, dpi);
    const int32_t usable_w = std::max<int32_t>(1, m.physical_rect.width - shadow_px - 2 * (border_px + pad));
    const int32_t usable_h = std::max<int32_t>(1, m.physical_rect.height - shadow_px - 2 * (border_px + pad));
    const int32_t base_x = m.physical_rect.x + border_px + pad;
    const int32_t base_y = m.physical_rect.y + border_px + pad;

    const std::size_t n = std::min<std::size_t>(cards.size(), 2u);
    if (n > 0u) {
        const int32_t gap = VjLauncherDpiLayoutSolver::scale_px(6, dpi);
        const int32_t card_w = std::max<int32_t>(12, (usable_w - gap * static_cast<int32_t>(n - 1u)) / static_cast<int32_t>(n));
        const int32_t scale = std::max<int32_t>(1, VjLauncherDpiLayoutSolver::scale_px(1, dpi));
        for (std::size_t i = 0u; i < n; ++i) {
            const DpiSolverRect card_r{base_x + static_cast<int32_t>(i) * (card_w + gap), base_y, card_w, usable_h};
            fill_rect_solid(dst, card_r, palette::kComicPaperCream, m);
            stroke_rect_border(dst, card_r, std::max<int32_t>(1, border_px / 2), palette::kComicInkBlack, m);

            const int32_t strip_h = std::max<int32_t>(6, usable_h / 4);
            const uint32_t strip_col = cards[i].crc_healthy
                ? palette::kCelCyan
                : (cards[i].has_backup ? palette::kVfxGold : palette::kHeroCrimson);
            fill_rect_solid(dst, DpiSolverRect{card_r.x + 2, card_r.y + 2, std::max<int32_t>(1, card_r.width - 4), strip_h},
                            strip_col, m);
            draw_bitmap_label_clipped(dst, card_r, card_r.x + pad, card_r.y + strip_h + pad, scale,
                                      cards[i].slot_label, palette::kComicInkBlack, m);
        }
    }

    m.ok = !m.clipped_out_of_bounds;
    return m;
}

PaintMetrics paint_accessibility_summary(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    const AccessibilitySummaryData& data) {
    PaintMetrics m{};
    if (!prepare_panel(dst, logical_rect, dpi, m)) {
        return m;
    }

    const int32_t border_px = VjLauncherDpiLayoutSolver::scale_px(kComicBorderPx, dpi);
    const int32_t shadow_px = VjLauncherDpiLayoutSolver::scale_px(kHardShadowOffset, dpi);
    draw_comic_panel_frame(dst, m.physical_rect, border_px, shadow_px,
                           data.bubble_bg_rgba, data.bubble_border_rgba, m);

    const int32_t pad = VjLauncherDpiLayoutSolver::scale_px(8, dpi);
    const int32_t scale = std::max<int32_t>(1, VjLauncherDpiLayoutSolver::scale_px(2, dpi));
    const DpiSolverRect inner{
        m.physical_rect.x + border_px + pad,
        m.physical_rect.y + border_px + pad,
        std::max<int32_t>(1, m.physical_rect.width - shadow_px - 2 * (border_px + pad)),
        std::max<int32_t>(1, m.physical_rect.height - shadow_px - 2 * (border_px + pad))
    };

    char pct_buf[32]{};
    std::snprintf(pct_buf, sizeof(pct_buf), "SUB:%u", static_cast<unsigned int>(data.subtitle_scale_percent));
    draw_bitmap_label_clipped(dst, inner, inner.x, inner.y, scale, pct_buf, data.bubble_text_rgba, m);

    const int32_t sw = std::max<int32_t>(8, VjLauncherDpiLayoutSolver::scale_px(18, dpi));
    const int32_t sy = std::min<int32_t>(inner.bottom() - sw, inner.y + 8 * scale);
    if (sy >= inner.y && inner.x + sw * 3 <= inner.right()) {
        fill_rect_solid(dst, DpiSolverRect{inner.x, sy, sw, sw},
                        data.high_contrast_bubbles ? palette::kVfxGold : palette::kDeepCelNavy, m);
        fill_rect_solid(dst, DpiSolverRect{inner.x + sw + pad, sy, sw, sw},
                        data.flash_dampen_active ? palette::kCelCyan : palette::kDeepCelNavy, m);
        fill_rect_solid(dst, DpiSolverRect{inner.x + 2 * (sw + pad), sy, sw, sw},
                        data.vfx_assist_toggle ? palette::kHeroCrimson : palette::kDeepCelNavy, m);
    }

    m.ok = !m.clipped_out_of_bounds;
    return m;
}

PaintMetrics paint_keycap_footer_bar(
    StaticDibSurface& dst,
    const DpiSolverRect& logical_rect,
    uint32_t dpi,
    std::span<const KeycapChipData> chips) {
    PaintMetrics m{};
    if (!prepare_panel(dst, logical_rect, dpi, m)) {
        return m;
    }

    const int32_t border_px = VjLauncherDpiLayoutSolver::scale_px(kComicBorderPx, dpi);
    const int32_t shadow_px = VjLauncherDpiLayoutSolver::scale_px(kHardShadowOffset, dpi);
    draw_comic_panel_frame(dst, m.physical_rect, border_px, shadow_px,
                           palette::kDeepCelNavy, palette::kComicInkBlack, m);

    const int32_t pad = VjLauncherDpiLayoutSolver::scale_px(6, dpi);
    const int32_t usable_w = std::max<int32_t>(1, m.physical_rect.width - shadow_px - 2 * (border_px + pad));
    const int32_t usable_h = std::max<int32_t>(1, m.physical_rect.height - shadow_px - 2 * (border_px + pad));
    const int32_t base_x = m.physical_rect.x + border_px + pad;
    const int32_t base_y = m.physical_rect.y + border_px + pad;

    const std::size_t n = std::min<std::size_t>(chips.size(), 6u);
    if (n > 0u) {
        const int32_t gap = VjLauncherDpiLayoutSolver::scale_px(6, dpi);
        const int32_t chip_w = std::max<int32_t>(16, (usable_w - gap * static_cast<int32_t>(n - 1u)) / static_cast<int32_t>(n));
        const int32_t scale = std::max<int32_t>(1, VjLauncherDpiLayoutSolver::scale_px(1, dpi));
        for (std::size_t i = 0u; i < n; ++i) {
            const DpiSolverRect chip_r{base_x + static_cast<int32_t>(i) * (chip_w + gap), base_y, chip_w, usable_h};
            fill_rect_solid(dst, chip_r, chips[i].chip_accent_rgba, m);
            stroke_rect_border(dst, chip_r, std::max<int32_t>(1, border_px / 2), palette::kComicInkBlack, m);
            draw_bitmap_label_clipped(dst, chip_r, chip_r.x + pad / 2, chip_r.y + pad / 2, scale,
                                      chips[i].keycap_glyph, palette::kComicInkBlack, m);
        }
    }

    m.ok = !m.clipped_out_of_bounds;
    return m;
}

bool blit_static_dib_to_hdc(
    void* native_hdc,
    const StaticDibSurface& surface,
    int32_t dst_x,
    int32_t dst_y) noexcept {
#ifdef _WIN32
    if (native_hdc == nullptr || !surface.is_valid()) {
        return false;
    }
    const std::vector<uint8_t> bgra = surface.export_dib_bgra32();
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = surface.width;
    bmi.bmiHeader.biHeight      = -surface.height; // top-down DIB
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    const int lines = ::SetDIBitsToDevice(
        static_cast<HDC>(native_hdc),
        dst_x,
        dst_y,
        static_cast<DWORD>(surface.width),
        static_cast<DWORD>(surface.height),
        0,
        0,
        0u,
        static_cast<UINT>(surface.height),
        bgra.data(),
        &bmi,
        DIB_RGB_COLORS);
    return lines > 0;
#else
    (void)native_hdc;
    (void)surface;
    (void)dst_x;
    (void)dst_y;
    return false;
#endif
}

} // namespace vj::launcher
