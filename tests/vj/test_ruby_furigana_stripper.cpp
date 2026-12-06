#include "vj_ruby_furigana_stripper.hpp"

#include <iostream>
#include <string>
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

void test_ruby_stripping_and_dict_normalization() {
    using namespace vj::l10n;

    // Aozora ruby ｜変身《へんしん》 + curly ruby {無敵|むてき} + XML ruby <RUBY=英雄|えいゆう>
    const std::string raw_jp =
        "\xEF\xBD\x9C\xE5\xA4\x89\xE8\xBA\xAB\xE3\x80\x8A\xE3\x81\xB8\xE3\x82\x93\xE3\x81\x97\xE3\x82\x93\xE3\x80\x8B"
        " {\xE7\x84\xA1\xE6\x95\xB5|\xE3\x82\x80\xE3\x81\xA6\xE3\x81\x8D} "
        "<RUBY=\xE8\x8B\xB1\xE9\x9B\x84|\xE3\x81\x88\xE3\x81\x84\xE3\x82\x86\xE3\x81\x86>!";

    const std::string stripped = strip_ruby_and_style_tags(raw_jp);
    VJ_CHECK(stripped == "\xE5\xA4\x89\xE8\xBA\xAB \xE7\x84\xA1\xE6\x95\xB5 \xE8\x8B\xB1\xE9\x9B\x84!");

    // Fullwidth ASCII + U+3000 ideographic spaces collapse & normalize cleanly
    const std::string messy =
        "  \xE3\x80\x80<COLOR=RED>\xEF\xBC\xB6\xEF\xBC\xA6\xEF\xBC\xB8</COLOR>\xE3\x80\x80\xEF\xBC\x81  ";
    VJ_CHECK(normalize_for_dict_lookup(messy) == "VFX !");

    // Preserve <04> page tag when requested
    RubyStripOptions keep_page{};
    keep_page.preserve_page_tags = true;
    VJ_CHECK(strip_ruby_and_style_tags("Line1<04>[VFX]Line2[/VFX]", keep_page) == "Line1<04>Line2");
}

void test_nested_color_runs_and_fallback_safety() {
    using namespace vj::l10n;

    const std::string styled =
        "Joe: <COLOR=RED>Henshin <VFX_IGN>[VFX]Slow[/VFX] Baby!</COLOR> Ready.";
    const auto runs = split_comic_color_runs(styled);

    VJ_CHECK(runs.size() == 5u);
    VJ_CHECK(runs[0].text == "Joe: " && runs[0].color == ComicRunColor::DialogueWhite && !runs[0].is_vfx_gradient);
    VJ_CHECK(runs[1].text == "Henshin <VFX_IGN>" && runs[1].color == ComicRunColor::HeroRed && !runs[1].is_vfx_gradient);
    VJ_CHECK(runs[2].text == "Slow" && runs[2].color == ComicRunColor::VfxGold && runs[2].is_vfx_gradient);
    VJ_CHECK(runs[3].text == " Baby!" && runs[3].color == ComicRunColor::HeroRed && !runs[3].is_vfx_gradient);
    VJ_CHECK(runs[4].text == " Ready." && runs[4].color == ComicRunColor::DialogueWhite && !runs[4].is_vfx_gradient);

    // Malformed / unclosed tags + stray closing tags must never crash or drop text
    const auto unclosed = split_comic_color_runs("</COLOR><COLOR=CYAN>Unclosed [VFX]Boost");
    VJ_CHECK(unclosed.size() == 2u);
    VJ_CHECK(unclosed[0].text == "Unclosed " && unclosed[0].color == ComicRunColor::SystemCyan);
    VJ_CHECK(unclosed[1].text == "Boost" && unclosed[1].color == ComicRunColor::VfxGold && unclosed[1].is_vfx_gradient);

    // Mixed Shift-JIS raw bytes inside UTF-8 string are safely sanitized to valid UTF-8
    const std::string mixed_sjis = std::string("VFX ") + "\x82\xA0" + " OK";
    VJ_CHECK(!is_valid_utf8(mixed_sjis));
    const std::string sanitized = sanitize_mixed_encoding_to_utf8(mixed_sjis);
    VJ_CHECK(is_valid_utf8(sanitized));
    VJ_CHECK(sanitized.find("VFX ") == 0u && sanitized.find(" OK") != std::string::npos);
}

} // namespace

int main() {
    test_ruby_stripping_and_dict_normalization();
    test_nested_color_runs_and_fallback_safety();

    std::cout << "test_ruby_furigana_stripper: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
