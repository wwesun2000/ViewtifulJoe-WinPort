#include "vj_dialogue_parser.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(expr) \
    do { \
        if (!(expr)) { \
            std::fprintf(stderr, "[FAIL] line %d: %s\n", __LINE__, #expr); \
            ++g_failures; \
        } \
    } while (false)

void test_multipage_color_speaker_and_zero_loss() {
    using namespace vj::l10n;
    const std::string script =
        "[SPEAKER=Joe]按住 [COLOR=CelCyan]L 键[/COLOR] 开启 [COLOR=HeroRed]SLOW[/COLOR] 慢动作！"
        "[NL]准备好了吗？[WAIT=12][PAGE]"
        "[SPEAKER=Silvia]收集 [COLOR=VfxGold]V-Points[/COLOR] 并在商店升级技能！<04>"
        "[SPEAKER=System]提示：<C1>红色预警</C1> 与 [COLOR=#4CE8FF]系统信息[/COLOR] 测试完成。";

    DialoguePaginator pag;
    pag.update_active_pointer(0x0024BA28u, script, 28u);

    CHECK(!pag.empty());
    CHECK(pag.page_count() == 3u);
    CHECK(pag.active_page_index() == 0u);
    CHECK(pag.is_waiting_for_input());

    // Page 0: ONLY page 0 is surfaced (never dumps page 1 or page 2)
    const DialoguePage* p0 = pag.active_page();
    CHECK(p0 != nullptr);
    CHECK(p0->speaker_name == "Joe");
    CHECK(p0->speaker_palette == ComicPaletteToken::HeroRed);
    CHECK(p0->plain_text.find("SLOW") != std::string::npos);
    CHECK(p0->plain_text.find("V-Points") == std::string::npos);
    CHECK(p0->wait_frames == 12u);
    CHECK(p0->spans.size() >= 5u);
    CHECK(p0->spans[1].token == ComicPaletteToken::SystemCyan);
    CHECK(p0->spans[1].text == "L 键");
    CHECK(p0->spans[3].token == ComicPaletteToken::HeroRed);
    CHECK(p0->spans[3].text == "SLOW");

    // Re-observing the same guest text pointer keeps page 1 after advancing
    CHECK(pag.confirm_input());
    CHECK(pag.active_page_index() == 1u);
    pag.update_active_pointer(0x0024BA28u, script, 28u);
    CHECK(pag.active_page_index() == 1u);

    const DialoguePage* p1 = pag.active_page();
    CHECK(p1 != nullptr);
    CHECK(p1->speaker_name == "Silvia");
    CHECK(p1->speaker_palette == ComicPaletteToken::VfxGold);
    CHECK(p1->plain_text.find("V-Points") != std::string::npos);
    CHECK(p1->spans.size() == 3u);
    CHECK(p1->spans[1].token == ComicPaletteToken::VfxGold);

    // Page 2 via confirm_input: verify </C1> is cleanly stripped (no control-tag leak)
    CHECK(pag.confirm_input());
    CHECK(pag.active_page_index() == 2u);
    const DialoguePage* p2 = pag.active_page();
    CHECK(p2 != nullptr);
    CHECK(p2->speaker_name == "System");
    CHECK(p2->speaker_palette == ComicPaletteToken::SystemCyan);
    CHECK(p2->plain_text.find("测试完成。") != std::string::npos);
    CHECK(p2->plain_text.find("</C1>") == std::string::npos);
    CHECK(p2->spans.size() >= 4u);
    CHECK(p2->spans[1].token == ComicPaletteToken::HeroRed);
    CHECK(p2->spans[1].text == "红色预警");
    CHECK(p2->spans[2].token == ComicPaletteToken::DialogueWhite);

    // Confirming on final page finishes dialogue cleanly
    CHECK(!pag.confirm_input());
    CHECK(pag.is_finished());
    CHECK(pag.active_page() == nullptr);

    // New guest text pointer resets to page 0
    pag.update_active_pointer(0x0024BB00u, "[SPEAKER=Joe]新对话开始。", 28u);
    CHECK(!pag.is_finished());
    CHECK(pag.page_count() == 1u);
    CHECK(pag.active_page_index() == 0u);
    CHECK(pag.active_page()->plain_text == "新对话开始。");
}

void test_nested_color_stack_and_empty_page_pruning() {
    using namespace vj::l10n;
    // Nested [COLOR] tags + consecutive <04> + whitespace-only page between <04> tags
    const std::string script =
        "<04>   \n\u3000  <04>[SPEAKER=Joe]"
        "[COLOR=HeroRed]外层红[COLOR=VfxGold]内层金[COLOR=SystemCyan]最内青[/COLOR]回到金[/COLOR]回到红[/COLOR]普通白"
        "<04>\n   \t  <04>第二页保持说话人<04><04>";

    DialoguePaginator pag;
    pag.load_script(script, 32u);
    CHECK(pag.page_count() == 2u);

    const DialoguePage* p0 = pag.active_page();
    CHECK(p0 != nullptr);
    CHECK(p0->speaker_name == "Joe");
    CHECK(p0->speaker_palette == ComicPaletteToken::HeroRed);
    CHECK(p0->spans.size() == 6u);
    CHECK(p0->spans[0].token == ComicPaletteToken::HeroRed && p0->spans[0].text == "外层红");
    CHECK(p0->spans[1].token == ComicPaletteToken::VfxGold && p0->spans[1].text == "内层金");
    CHECK(p0->spans[2].token == ComicPaletteToken::SystemCyan && p0->spans[2].text == "最内青");
    CHECK(p0->spans[3].token == ComicPaletteToken::VfxGold && p0->spans[3].text == "回到金");
    CHECK(p0->spans[4].token == ComicPaletteToken::HeroRed && p0->spans[4].text == "回到红");
    CHECK(p0->spans[5].token == ComicPaletteToken::DialogueWhite && p0->spans[5].text == "普通白");

    // Page 1 inherits speaker & palette across <04> after pruning whitespace-only empty pages
    CHECK(pag.advance_page());
    const DialoguePage* p1 = pag.active_page();
    CHECK(p1 != nullptr);
    CHECK(p1->speaker_name == "Joe");
    CHECK(p1->speaker_palette == ComicPaletteToken::HeroRed);
    CHECK(p1->plain_text == "第二页保持说话人");
}

void test_widescreen_safe_box_and_kinsoku() {
    using namespace vj::l10n;
    DialoguePaginator pag;
    pag.load_script("[SPEAKER=Joe]电影英雄变身时刻「Henshin-a-Go-Go」，全角与 Half-Width 混排测试。", 18u);

    ngc::LocalizationOverlayConfig cfg{};
    cfg.dialogue_scale = 0.75f;
    cfg.right_limit_43 = 500.0f;

    // Test all 3 aspect ratios: 4:3, 16:9, 21:9
    // Intentionally pass extreme base_x/base_y (0, 440) to verify portrait side margins & bottom film sprocket clearance
    const ngc::AspectRatioMode modes[3] = {
        ngc::AspectRatioMode::Original_4_3,
        ngc::AspectRatioMode::Widescreen_16_9,
        ngc::AspectRatioMode::Ultrawide_21_9
    };
    for (auto mode : modes) {
        const DialoguePageLayout lay = pag.layout_active_page(0.0f, 440.0f, cfg, mode, 18u);
        CHECK(std::fabs(lay.scale_x - lay.scale_y) < 1e-5f);
        const float pad = (lay.logical_canvas_w - 512.0f) * 0.5f;
        CHECK(lay.safe_x >= pad + kDialogueSafePortraitSideMargin - 1e-3f);
        CHECK(lay.safe_x + lay.safe_w <= pad + 512.0f - kDialogueSafePortraitSideMargin + 1e-3f);
        CHECK(lay.safe_y >= kDialogueSafeTopMargin - 1e-3f);
        CHECK(lay.safe_y + lay.safe_h <= 448.0f - kDialogueSafeBottomSprocketMargin + 1e-3f);
        CHECK(lay.box.wrapped_text.find("\n。") == std::string::npos);
        CHECK(lay.box.wrapped_text.find("「\n") == std::string::npos);
    }

    const DialoguePageLayout l43 = pag.layout_active_page(64.0f, 360.0f, cfg, ngc::AspectRatioMode::Original_4_3, 18u);
    const DialoguePageLayout l16 = pag.layout_active_page(64.0f, 360.0f, cfg, ngc::AspectRatioMode::Widescreen_16_9, 18u);
    const DialoguePageLayout l21 = pag.layout_active_page(64.0f, 360.0f, cfg, ngc::AspectRatioMode::Ultrawide_21_9, 18u);
    CHECK(std::fabs(l43.logical_canvas_w - 512.0f) < 0.1f);
    CHECK(l16.logical_canvas_w > 680.0f);
    CHECK(l21.logical_canvas_w > 890.0f);
}

void test_shift_jis_two_byte_page_slicing() {
    using namespace vj::l10n;
    const std::vector<uint8_t> raw = {
        0x82u, 0xA0u, 'A', 0x04u,
        0x04u, // consecutive page break must not create empty page
        0x83u, 0x40u, 'B', 0x00u
    };
    const auto pages = split_shift_jis_pages(raw, 0x04u);
    CHECK(pages.size() == 2u);
    CHECK(pages[0].size() == 3u && pages[0][0] == 0x82u && pages[0][1] == 0xA0u && pages[0][2] == 'A');
    CHECK(pages[1].size() == 3u && pages[1][0] == 0x83u && pages[1][1] == 0x40u && pages[1][2] == 'B');
}

} // namespace

int main() {
    test_multipage_color_speaker_and_zero_loss();
    test_nested_color_stack_and_empty_page_pruning();
    test_widescreen_safe_box_and_kinsoku();
    test_shift_jis_two_byte_page_slicing();

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAIL] test_dialogue_pagination: %d failure(s).\n", g_failures);
        return 1;
    }
    std::printf("[PASS] test_dialogue_pagination: all checks passed.\n");
    return 0;
}
