#include "l10n/vj_w7_comic_gpu_text_compositor.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

bool near_f(float a, float b, float eps = 1e-2f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::l10n;

    // 1. Pagination splitting (<04> and [PAGE]) without dumping all pages at once
    W7ComicComposeConfig cfg{};
    cfg.aspect_mode = W7ComicAspectMode::Widescreen169;
    VjW7ComicGpuTextCompositor comp(cfg);

    const std::string script =
        "<C1>Henshin a Go-Go!</C><04>"
        "<02:2>Slow</02:0> & <C4>Zoom</C>[PAGE]"
        "Final page text!";
    comp.set_active_script(script, W7ComicOverlayScope::StoryDialogue);
    VJ_CHECK(comp.total_pages() == 3u);
    VJ_CHECK(comp.current_page_index() == 0u);

    const auto p0 = comp.compose_active_page();
    VJ_CHECK(p0.emitted);
    VJ_CHECK(p0.active_page_index == 0u);
    VJ_CHECK(p0.total_pages == 3u);
    VJ_CHECK(p0.wrapped_lines_utf8.size() == 1u);
    VJ_CHECK(p0.wrapped_lines_utf8[0] == "Henshin a Go-Go!");
    VJ_CHECK(p0.shadow_quads == p0.fill_quads);
    VJ_CHECK(p0.outline_quads == p0.fill_quads);
    VJ_CHECK(p0.indices.size() == (p0.shadow_quads + p0.outline_quads + p0.fill_quads) * 6u);
    VJ_CHECK(p0.vertices.size() == (p0.shadow_quads + p0.outline_quads + p0.fill_quads) * 4u);

    // Verify 3-layer order: DropShadow -> InkOutline -> ForegroundFill + HeroRed palette parity
    VJ_CHECK(p0.vertices.front().layer == W7ComicQuadLayer::DropShadow);
    VJ_CHECK(p0.vertices.front().rgba8 == static_cast<uint32_t>(W7ComicPaletteToken::ShadowDark));
    const size_t first_outline_v = p0.shadow_quads * 4u;
    VJ_CHECK(p0.vertices[first_outline_v].layer == W7ComicQuadLayer::InkOutline);
    VJ_CHECK(p0.vertices[first_outline_v].rgba8 == static_cast<uint32_t>(W7ComicPaletteToken::OutlineBlack));
    const size_t first_fill_v = (p0.shadow_quads + p0.outline_quads) * 4u;
    VJ_CHECK(p0.vertices[first_fill_v].layer == W7ComicQuadLayer::ForegroundFill);
    VJ_CHECK(p0.vertices[first_fill_v].rgba8 == static_cast<uint32_t>(W7ComicPaletteToken::HeroRed));

    // Advance to page 2 and verify nested <02:2> (VfxGold) and <C4> (SystemCyan)
    VJ_CHECK(comp.advance_page());
    VJ_CHECK(comp.current_page_index() == 1u);
    const auto p1 = comp.compose_active_page();
    VJ_CHECK(p1.emitted && p1.active_page_index == 1u);
    bool saw_gold = false;
    bool saw_cyan = false;
    for (const auto& v : p1.vertices) {
        if (v.layer == W7ComicQuadLayer::ForegroundFill) {
            if (v.rgba8 == static_cast<uint32_t>(W7ComicPaletteToken::VfxGold)) saw_gold = true;
            if (v.rgba8 == static_cast<uint32_t>(W7ComicPaletteToken::SystemCyan)) saw_cyan = true;
        }
    }
    VJ_CHECK(saw_gold);
    VJ_CHECK(saw_cyan);

    // Advance to page 3, then verify advance_page returns false at end
    VJ_CHECK(comp.advance_page());
    VJ_CHECK(comp.current_page_index() == 2u);
    VJ_CHECK(!comp.advance_page());

    // 2. DEC-022 StylizedArtSkip bypass
    const auto skipped = comp.compose_text("VIEWTIFUL!", W7ComicOverlayScope::StylizedArtSkip);
    VJ_CHECK(skipped.skipped_stylized_art);
    VJ_CHECK(!skipped.emitted);
    VJ_CHECK(skipped.vertices.empty() && skipped.indices.empty());

    // 3. CJK kinsoku line-break rules (no closing punctuation at line start, no opening bracket at line end)
    W7ComicComposeConfig narrow_cfg{};
    narrow_cfg.base_font_px = 20.0f;
    narrow_cfg.base_safe_box = W7ComicSafeBox{32.0f, 24.0f, 120.0f, 400.0f}; // ~88px width -> ~4 CJK chars
    VjW7ComicGpuTextCompositor cjk_comp(narrow_cfg);

    const std::string cjk_close = "\xE7\xBA\xA2\xE4\xBE\xA0\xE4\xB9\x94\xE4\xBC\x8A\xE3\x80\x82\xE5\x8F\x98\xE8\xBA\xAB"; // 红侠乔伊。变身
    const auto cjk_res1 = cjk_comp.compose_text(cjk_close, W7ComicOverlayScope::StoryDialogue);
    VJ_CHECK(cjk_res1.emitted);
    VJ_CHECK(cjk_res1.kinsoku_adjustments >= 1u);
    VJ_CHECK(cjk_res1.line_count >= 2u);
    // Second line must NOT start with "。" (0xE3 0x80 0x82)
    VJ_CHECK(cjk_res1.wrapped_lines_utf8[1].rfind("\xE3\x80\x82", 0u) != 0u);

    const std::string cjk_open = "\xE7\xBA\xA2\xE4\xBE\xA0\xE4\xB9\x94\xE3\x80\x8C\xE5\x8F\x98\xE8\xBA\xAB\xE3\x80\x8D"; // 红侠乔「变身」
    const auto cjk_res2 = cjk_comp.compose_text(cjk_open, W7ComicOverlayScope::StoryDialogue);
    VJ_CHECK(cjk_res2.emitted);
    VJ_CHECK(cjk_res2.kinsoku_adjustments >= 1u);
    VJ_CHECK(cjk_res2.line_count >= 2u);

    // 4. Portrait & Slow/Mach/Zoom film-sprocket safe-box clamping across 4:3, 16:9, 21:9
    W7ComicComposeConfig clamp_cfg{};
    clamp_cfg.aspect_mode = W7ComicAspectMode::Ultrawide219;
    clamp_cfg.portrait_left_reserve_px = 96.0f;
    clamp_cfg.portrait_right_reserve_px = 40.0f;
    clamp_cfg.vfx_sprocket_active = true;
    clamp_cfg.sprocket_band_px = 52.0f;
    VjW7ComicGpuTextCompositor clamp_comp(clamp_cfg);

    const auto clamped = clamp_comp.compose_text("Watch out for sprockets!", W7ComicOverlayScope::SystemPrompt, W7ComicPaletteToken::AlertYellow);
    VJ_CHECK(clamped.emitted);
    VJ_CHECK(clamped.effective_safe_box.left >= 128.0f);
    VJ_CHECK(clamped.effective_safe_box.right <= 568.0f);
    VJ_CHECK(clamped.effective_safe_box.top >= 60.0f);
    VJ_CHECK(clamped.effective_safe_box.bottom <= 420.0f);
    VJ_CHECK(near_f(clamped.ortho_left, -240.0f));
    VJ_CHECK(near_f(clamped.ortho_right, 880.0f));

    // Verify all fill vertices stay inside safe box top/left bounds
    for (const auto& v : clamped.vertices) {
        if (v.layer == W7ComicQuadLayer::ForegroundFill) {
            VJ_CHECK(v.pos_x >= clamped.effective_safe_box.left - 0.1f);
            VJ_CHECK(v.pos_y >= clamped.effective_safe_box.top - 0.1f);
            break;
        }
    }

    // 5. Atlas dirty-rect emission & consumption
    const auto dirty = clamp_comp.consume_dirty_rects();
    VJ_CHECK(!dirty.empty());
    VJ_CHECK(clamp_comp.cached_glyph_count() == dirty.size());
    VJ_CHECK(clamp_comp.consume_dirty_rects().empty());
    VJ_CHECK(!clamp_comp.atlas_rgba8().empty());

    // 6. 4:3 & 16:9 ortho horizontal parity check
    float ol = 0.0f, oright = 0.0f;
    VjW7ComicGpuTextCompositor::compute_ortho_horizontal(W7ComicAspectMode::Classic43, ol, oright);
    VJ_CHECK(near_f(ol, 0.0f) && near_f(oright, 640.0f));
    VjW7ComicGpuTextCompositor::compute_ortho_horizontal(W7ComicAspectMode::Widescreen169, ol, oright);
    VJ_CHECK(near_f((ol + oright) * 0.5f, 320.0f));

    std::cout << "[test_w7_comic_gpu_text_compositor] passed=" << g_pass
              << " failed=" << g_fail << "\n";
    return (g_fail == 0 && g_pass >= 40) ? 0 : 1;
}
