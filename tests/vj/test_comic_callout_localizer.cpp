#include "vj_comic_callout_localizer.hpp"

#include <cassert>
#include <iostream>

using namespace vj::l10n;

namespace {

void test_trilingual_combat_and_rank_callouts() {
    ComicCalloutLocalizer loc;
    assert(loc.entry_count() >= 20u);
    assert(loc.skip_stylized_art());
    assert(callout_locale_code(parse_callout_locale("ja_JP")) == "ja_JP");

    // Case-insensitive + whitespace-normalized lookup
    const auto zh = loc.resolve_for("  callout_just_dodge  ", CalloutLocale::ZhCn);
    assert(zh.found && !zh.skipped_stylized_art);
    assert(zh.text == "华丽闪避！");
    assert(zh.palette == ComicPaletteToken::VfxGold);
    assert(zh.fill_rgba == static_cast<uint32_t>(ComicPaletteToken::VfxGold));
    assert(zh.outline_rgba == static_cast<uint32_t>(ComicPaletteToken::OutlineBlack));

    const auto en = loc.resolve_for("CALLOUT_ZOOM_FINISHER", CalloutLocale::EnUs);
    assert(en.found && en.text == "ZOOM FINISHER!");
    assert(en.palette == ComicPaletteToken::HeroRed);

    const auto ja = loc.resolve_for("RANK_RAINBOW_V", CalloutLocale::JaJp);
    assert(ja.found && ja.text == "レインボーV評価！完璧！");
    assert(ja.palette == ComicPaletteToken::VfxGold);

    const auto miss = loc.resolve("NON_EXISTENT_CALLOUT");
    assert(!miss.found && !miss.skipped_stylized_art);
    assert(loc.miss_count() == 1u);
    assert(loc.resolved_count() == 3u);
}

void test_dec022_stylized_art_skip_and_custom_registration() {
    ComicCalloutLocalizer loc;

    // Default DEC-022 behavior skips StylizedArtSkip entries (both registered and classifier-detected)
    const auto skip1 = loc.resolve("VIEWTIFUL JOE");
    assert(skip1.found && skip1.skipped_stylized_art && skip1.text.empty());
    assert(skip1.scope == OverlayScope::StylizedArtSkip);

    const auto skip2 = loc.resolve("CAPCOM LOGO");
    assert(!skip2.found && skip2.skipped_stylized_art && skip2.text.empty());
    assert(loc.skipped_stylized_count() == 2u);

    // Explicitly disabling skip allows resolving stylized art text
    loc.set_skip_stylized_art(false);
    const auto forced = loc.resolve_for("PRESS START", CalloutLocale::ZhCn);
    assert(forced.found && !forced.skipped_stylized_art);
    assert(forced.text == "按 START 键开始");

    // Custom callout registration
    CalloutDefinition custom{};
    custom.key = "callout_red_hot_100";
    custom.zh_cn = "赤热百裂拳！";
    custom.en_us = "RED HOT ONE HUNDRED!";
    custom.ja_jp = "レッドホットワンハンドレッド！";
    custom.palette = ComicPaletteToken::HeroRed;
    custom.scope = OverlayScope::FunctionalMenu;
    loc.register_callout(custom);
    assert(loc.has_callout("CALLOUT_RED_HOT_100"));

    loc.set_locale(CalloutLocale::ZhCn);
    const auto r_custom = loc.resolve("CALLOUT_RED_HOT_100");
    assert(r_custom.found && r_custom.text == "赤热百裂拳！");
    assert(r_custom.palette == ComicPaletteToken::HeroRed);
}

} // namespace

int main() {
    test_trilingual_combat_and_rank_callouts();
    test_dec022_stylized_art_skip_and_custom_registration();
    std::cout << "test_comic_callout_localizer PASSED (2/2 suites)\n";
    return 0;
}
