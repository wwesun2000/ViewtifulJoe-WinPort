#include "vj_comic_font_atlas.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

void test_comic_palette_outline_and_shadow_baking() {
    using namespace vj::gfx;

    ComicAtlasConfig cfg{};
    cfg.atlas_width  = 1024u;
    cfg.atlas_height = 1024u;
    cfg.outline_px   = 2u;
    cfg.shadow_dx    = 2;
    cfg.shadow_dy    = 2;
    VjComicFontAtlas atlas(cfg);

    // Solid 8x8 square glyph mask so exact top-fill, bottom-fill, outline, and shadow pixels are deterministic
    GlyphCoverageBitmap sq{};
    sq.width  = 8u;
    sq.height = 8u;
    sq.alpha.assign(64u, 255u);

    const auto* g = atlas.get_or_bake_glyph('V', 32u, ComicPaletteToken::HeroYellowRed, &sq);
    VJ_CHECK(g != nullptr);
    // Tile dims: 8 + pad_l(2) + pad_r(4) = 14, height = 14
    VJ_CHECK(g->width == 14u && g->height == 14u);
    VJ_CHECK(g->u0 >= 0.0f && g->u1 <= 1.0f && g->u1 > g->u0);
    VJ_CHECK(g->v0 >= 0.0f && g->v1 <= 1.0f && g->v1 > g->v0);

    const auto pal = VjComicFontAtlas::palette_colors(ComicPaletteToken::HeroYellowRed);

    // Top row of glyph interior (tx=2, ty=2) must match exact fill_top color
    const Rgba8 top_px = atlas.sample_atlas_pixel(g->atlas_x + 2u, g->atlas_y + 2u);
    VJ_CHECK(top_px == pal.fill_top);

    // Bottom row of glyph interior (tx=2, ty=9) must match exact fill_bottom color
    const Rgba8 bot_px = atlas.sample_atlas_pixel(g->atlas_x + 2u, g->atlas_y + 9u);
    VJ_CHECK(bot_px == pal.fill_bottom);

    // Left outline pixel (tx=1, ty=5) must match exact outline color
    const Rgba8 out_px = atlas.sample_atlas_pixel(g->atlas_x + 1u, g->atlas_y + 5u);
    VJ_CHECK(out_px == pal.outline);

    // Far bottom-right shadow pixel (tx=12, ty=12) outside outline radius must match exact shadow color
    const Rgba8 sh_px = atlas.sample_atlas_pixel(g->atlas_x + 12u, g->atlas_y + 12u);
    VJ_CHECK(sh_px == pal.shadow);

    // Cached lookup returns identical entry without bumping dirty_revision
    const uint64_t rev_before = atlas.stats().dirty_revision;
    const auto* g_cached = atlas.get_or_bake_glyph('V', 32u, ComicPaletteToken::HeroYellowRed);
    VJ_CHECK(g_cached == g && atlas.stats().dirty_revision == rev_before);
}

void test_headless_procedural_cjk_and_shelf_packing_overflow() {
    using namespace vj::gfx;

    // Small 128x128 atlas to exercise multi-shelf packing and graceful overflow handling
    ComicAtlasConfig cfg{};
    cfg.atlas_width  = 128u;
    cfg.atlas_height = 128u;
    cfg.outline_px   = 1u;
    cfg.shadow_dx    = 1;
    cfg.shadow_dy    = 1;
    VjComicFontAtlas atlas(cfg);

    // Bake headless ASCII + CJK glyphs ('J', 'O', 'E', '変', '身')
    const uint32_t cps[] = { 'J', 'O', 'E', 0x5909u, 0x8EABu };
    for (uint32_t cp : cps) {
        const auto* e = atlas.get_or_bake_glyph(cp, 24u, ComicPaletteToken::VfxCyanBlue);
        VJ_CHECK(e != nullptr);
        VJ_CHECK(atlas.find_glyph(cp, 24u, ComicPaletteToken::VfxCyanBlue) == e);
    }
    VJ_CHECK(atlas.stats().glyph_count == 5u);
    VJ_CHECK(atlas.stats().occupancy_rate > 0.0f && atlas.stats().occupancy_rate <= 1.0f);

    // Fill until shelf allocator reports full (must return nullptr cleanly, no OOB)
    bool hit_full = false;
    for (uint32_t cp = 0x4E00u; cp < 0x4E40u; ++cp) {
        if (atlas.get_or_bake_glyph(cp, 28u, ComicPaletteToken::SystemWhite) == nullptr) {
            hit_full = true;
            break;
        }
    }
    VJ_CHECK(hit_full);
    VJ_CHECK(atlas.stats().shelf_count >= 2u);
}

} // namespace

int main() {
    test_comic_palette_outline_and_shadow_baking();
    test_headless_procedural_cjk_and_shelf_packing_overflow();

    std::cout << "test_comic_font_atlas: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
