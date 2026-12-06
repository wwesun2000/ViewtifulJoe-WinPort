#include "vj_comic_typography_engine.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_impl((expr), #expr, __LINE__)

void test_stroke_shadow_scaling_and_palettes() {
    using namespace vj::l10n;
    const auto m1 = VjComicTypographyEngine::compute_stroke_shadow(1u);
    const auto m3 = VjComicTypographyEngine::compute_stroke_shadow(3u);
    const auto m6 = VjComicTypographyEngine::compute_stroke_shadow(6u);
    const auto m9 = VjComicTypographyEngine::compute_stroke_shadow(99u); // clamped to 6

    VJ_EXPECT(m1.scale_factor == 1u);
    VJ_EXPECT(m3.outline_px > m1.outline_px);
    VJ_EXPECT(m6.outline_px > m3.outline_px);
    VJ_EXPECT(m6.shadow_dx_px > m1.shadow_dx_px);
    VJ_EXPECT(m9.scale_factor == 6u);

    const auto p_red  = VjComicTypographyEngine::resolve_palette(TypoPaletteToken::HeroRed);
    const auto p_gold = VjComicTypographyEngine::resolve_palette(TypoPaletteToken::VfxGold);
    const auto p_cyan = VjComicTypographyEngine::resolve_palette(TypoPaletteToken::SystemCyan);
    VJ_EXPECT(p_red.fill_rgba == 0xE62117FFu);
    VJ_EXPECT(p_gold.fill_rgba == 0xFFD21EFFu);
    VJ_EXPECT(p_cyan.fill_rgba == 0x4CE8FFFFu);
    VJ_EXPECT(p_red.outline_rgba == 0x101014FFu);
}

void test_cjk_punctuation_squeeze_and_latin_kerning() {
    using namespace vj::l10n;
    VjComicTypographyEngine eng{};

    TypoLayoutConfig cfg{};
    cfg.locale           = TypoLocale::ZhCn;
    cfg.base_font_px     = 24.0f;
    cfg.enable_cjk_squeeze = true;

    // "。「变身！」" has 。「 and ！」 punctuation squeeze pairs
    const auto squeezed = eng.layout_text("。「变身！」", cfg);
    cfg.enable_cjk_squeeze = false;
    const auto unsqueezed = eng.layout_text("。「变身！」", cfg);

    VJ_EXPECT(squeezed.cjk_squeeze_count == 2u);
    VJ_EXPECT(unsqueezed.cjk_squeeze_count == 0u);
    VJ_EXPECT(squeezed.total_width_px < unsqueezed.total_width_px);

    // Latin kerning on "AVATAR" (AV, VA)
    TypoLayoutConfig en_cfg{};
    en_cfg.locale = TypoLocale::EnUs;
    en_cfg.enable_latin_kern = true;
    const auto k_on = eng.layout_text("AVATAR", en_cfg);
    en_cfg.enable_latin_kern = false;
    const auto k_off = eng.layout_text("AVATAR", en_cfg);
    VJ_EXPECT(k_on.latin_kern_count >= 2u);
    VJ_EXPECT(k_on.total_width_px < k_off.total_width_px);
}

void test_japanese_ruby_placement_vs_zh_cn_clean_strip() {
    using namespace vj::l10n;
    VjComicTypographyEngine eng{};

    const std::string mixed = "{変身|へんしん}だ！｜電影《でんえい》<RUBY=世界|せかい>";

    // ja_JP emits ruby glyphs positioned ABOVE base glyphs
    TypoLayoutConfig ja_cfg{};
    ja_cfg.locale       = TypoLocale::JaJp;
    ja_cfg.palette      = TypoPaletteToken::VfxGold;
    ja_cfg.base_font_px = 24.0f;
    ja_cfg.ruby_scale_ratio = 0.50f;
    ja_cfg.ruby_gap_px  = 2.0f;

    const auto ja_res = eng.layout_text(mixed, ja_cfg);
    VJ_EXPECT(ja_res.plain_base_text == "変身だ！電影世界");
    VJ_EXPECT(ja_res.ruby_segments_found == 3u);
    VJ_EXPECT(ja_res.ruby_segments_emitted == 3u);
    VJ_EXPECT(!ja_res.ruby_glyphs.empty());
    VJ_EXPECT(!ja_res.base_glyphs.empty());
    // Every ruby glyph must sit strictly above the base glyph baseline (y < base_y)
    VJ_EXPECT(ja_res.ruby_glyphs[0].y < ja_res.base_glyphs[0].y);
    VJ_EXPECT(ja_res.ruby_glyphs[0].is_ruby);
    VJ_EXPECT(std::fabs(ja_res.ruby_glyphs[0].font_px - 12.0f) < 1e-4f);
    VJ_EXPECT(ja_res.ruby_glyphs[0].fill_rgba == 0xFFD21EFFu);

    // zh_CN cleanly strips ruby furigana and emits 0 ruby glyphs
    TypoLayoutConfig zh_cfg = ja_cfg;
    zh_cfg.locale = TypoLocale::ZhCn;
    const auto zh_res = eng.layout_text(mixed, zh_cfg);
    VJ_EXPECT(zh_res.plain_base_text == "変身だ！電影世界");
    VJ_EXPECT(zh_res.ruby_segments_found == 3u);
    VJ_EXPECT(zh_res.ruby_segments_emitted == 0u);
    VJ_EXPECT(zh_res.ruby_glyphs.empty());
    VJ_EXPECT(zh_res.total_height_px < ja_res.total_height_px);
}

} // namespace

int main() {
    test_stroke_shadow_scaling_and_palettes();
    test_cjk_punctuation_squeeze_and_latin_kerning();
    test_japanese_ruby_placement_vs_zh_cn_clean_strip();

    std::cout << "test_comic_typography_engine: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}
