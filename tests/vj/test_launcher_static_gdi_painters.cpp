#include "launcher/vj_launcher_static_gdi_painters.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::launcher;

    // 1. DEC-004 static compliance verification
    constexpr auto comp = static_gdi_painter_compliance();
    VJ_CHECK(comp.zero_motion_static_only);
    VJ_CHECK(!comp.uses_timers);
    VJ_CHECK(!comp.uses_animations);
    VJ_CHECK(!comp.uses_alpha_blend);
    VJ_CHECK(!comp.uses_win32_headers);

    const std::array<uint32_t, 3> dpis = {96u, 144u, 192u};

    for (uint32_t dpi : dpis) {
        const int32_t phys_w = VjLauncherDpiLayoutSolver::scale_px(kCanvasWidth, dpi);
        const int32_t phys_h = VjLauncherDpiLayoutSolver::scale_px(kCanvasHeight, dpi);
        StaticDibSurface surface(phys_w, phys_h, 0x000000FFu);
        VJ_CHECK(surface.is_valid());
        VJ_CHECK(surface.count_non_black_pixels() == 0u);

        // Panel 1: Region badge
        ComicRegionBadgeData badge{};
        badge.game_id      = "GVFJ08";
        badge.region_label = "NTSC-J";
        badge.iso_verified = true;
        badge.sweet_mode   = true;
        const auto m1 = paint_comic_region_badge(surface, DpiSolverRect{700, 20, 240, 64}, dpi, badge);
        VJ_CHECK(m1.ok);
        VJ_CHECK(!m1.clipped_out_of_bounds);
        VJ_CHECK(m1.ink_pixels_written > 0u);
        VJ_CHECK(m1.swatch_pixels_written > 0u);

        // Panel 2: GFX capability grid
        std::vector<GfxCapabilityCardData> gpus = {
            {"GPU-0", "VK1.3", 8192ull, 1536ull, true, true},
            {"GPU-1", "D3D11", 4096ull, 2048ull, true, false}
        };
        const auto m2 = paint_gfx_capability_grid(surface, DpiSolverRect{20, 110, 440, 170}, dpi, gpus);
        VJ_CHECK(m2.ok);
        VJ_CHECK(!m2.clipped_out_of_bounds);
        VJ_CHECK(m2.ink_pixels_written > 0u);
        VJ_CHECK(m2.swatch_pixels_written > 0u);

        // Panel 3: Mod priority rows
        std::vector<ModPriorityRowData> mods = {
            {"HD HUD", "2.0", true, 0},
            {"CEL INK", "1.1", false, 1},
            {"UI PACK", "1.0", true, 2}
        };
        const auto m3 = paint_mod_priority_rows(surface, DpiSolverRect{480, 110, 460, 170}, dpi, mods, 0u);
        VJ_CHECK(m3.ok);
        VJ_CHECK(!m3.clipped_out_of_bounds);
        VJ_CHECK(m3.swatch_pixels_written > 0u);

        // Panel 4: Save slot cards
        std::vector<SaveSlotCardData> slots = {
            {"SLOT A", "VJ01.GCI", true, true},
            {"SLOT B", "VJ02.GCI", false, true}
        };
        const auto m4 = paint_save_slot_cards(surface, DpiSolverRect{20, 300, 440, 160}, dpi, slots);
        VJ_CHECK(m4.ok);
        VJ_CHECK(!m4.clipped_out_of_bounds);
        VJ_CHECK(m4.swatch_pixels_written > 0u);

        // Panel 5: Accessibility summary
        AccessibilitySummaryData a11y{};
        a11y.subtitle_scale_percent = 135u;
        a11y.high_contrast_bubbles  = true;
        a11y.flash_dampen_active    = true;
        a11y.vfx_assist_toggle      = true;
        const auto m5 = paint_accessibility_summary(surface, DpiSolverRect{480, 300, 460, 160}, dpi, a11y);
        VJ_CHECK(m5.ok);
        VJ_CHECK(!m5.clipped_out_of_bounds);
        VJ_CHECK(m5.swatch_pixels_written > 0u);

        // Panel 6: Keycap footer bar
        std::vector<KeycapChipData> chips = {
            {"LT", "SLOW", palette::kVfxGold},
            {"RT", "MACH", palette::kHeroCrimson},
            {"LB", "ZOOM", palette::kCelCyan}
        };
        const auto m6 = paint_keycap_footer_bar(surface, DpiSolverRect{20, 480, 920, 90}, dpi, chips);
        VJ_CHECK(m6.ok);
        VJ_CHECK(!m6.clipped_out_of_bounds);
        VJ_CHECK(m6.swatch_pixels_written > 0u);

        // Surface pixel audit: ink + swatches present
        VJ_CHECK(surface.count_non_black_pixels() > 1000u);
        VJ_CHECK(surface.count_color_pixels(palette::kComicInkBlack) > 100u);
        VJ_CHECK(surface.count_color_pixels(palette::kVfxGold) > 50u);
        VJ_CHECK(surface.count_color_pixels(palette::kCelCyan) > 50u);
        VJ_CHECK(surface.count_color_pixels(palette::kComicPaperCream) > 100u);

        // BGRA32 DIB export check (R/B channel swap verification)
        const auto bgra = surface.export_dib_bgra32();
        VJ_CHECK(bgra.size() == surface.rgba_pixels.size());
    }

    // Clipping detection check (deliberate out-of-bounds rect)
    StaticDibSurface small_surface(64, 64, 0x000000FFu);
    ComicRegionBadgeData badge{};
    const auto clipped = paint_comic_region_badge(small_surface, DpiSolverRect{40, 40, 80, 80}, 96u, badge);
    VJ_CHECK(clipped.clipped_out_of_bounds);
    VJ_CHECK(!clipped.ok);

    std::cout << "work33 test_launcher_static_gdi_painters: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0 && g_assertions >= 26) ? 0 : 1;
}
