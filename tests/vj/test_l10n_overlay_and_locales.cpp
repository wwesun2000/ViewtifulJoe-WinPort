#include "vj_l10n.hpp"
#include "vj_overlay_tracker.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

namespace {

int g_failures = 0;

#define CHECK(expr) \
    do { \
        if (!(expr)) { \
            std::fprintf(stderr, "[FAIL] line %d: %s\n", __LINE__, #expr); \
            ++g_failures; \
        } \
    } while (false)

std::string resolve_locale_path(const char* rel) {
    if (std::filesystem::exists(rel)) {
        return rel;
    }
    if (std::filesystem::exists(std::string("work41_repo/") + rel)) {
        return std::string("work41_repo/") + rel;
    }
    return std::string("../../../") + rel;
}

void test_trilingual_locales_and_json_escapes() {
    vj::l10n::DictionaryStore zh, en, ja;
    CHECK(zh.load_from_json(resolve_locale_path("assets/locales/zh_CN.json")));
    CHECK(en.load_from_json(resolve_locale_path("assets/locales/en_US.json")));
    CHECK(ja.load_from_json(resolve_locale_path("assets/locales/ja_JP.json")));

    CHECK(zh.locale() == "zh-CN");
    CHECK(en.locale() == "en-US");
    CHECK(ja.locale() == "ja-JP");

    // Verify expanded system, disc, memcard, pause, and shop terms
    CHECK(zh.translate_text("POWER UP") == "技能与道具商店");
    CHECK(en.translate_text("POWER UP") == "POWER UP SHOP");
    CHECK(ja.translate_text("POWER UP") == "パワーアップショップ");
    CHECK(zh.translate_text("SYS_DISC_COVER_OPEN") == "光盘仓盖已打开，请关闭后继续游戏。");
    CHECK(zh.translate_text("RED HOT KICK") == "烈焰飞踢（Red Hot Kick）");

    const auto kick_entry = zh.lookup_entry_text("RED HOT KICK");
    CHECK(kick_entry.palette == vj::l10n::ComicPaletteToken::HeroRed);

    // JSON \uXXXX + UTF-16 surrogate pair + malformed JSON safety
    vj::l10n::DictionaryStore esc;
    const std::string json_payload = R"({
        "locale": "zh-CN",
        "entries": {
            "0x0042": { "text": "VFX\u0020\u7ea2\u4fa0\n\uD83C\uDFAC", "palette": "VfxGold", "page_tag": "04" },
            "QUOTE_TEST": "Say \"Henshin\"\\Go"
        }
    })";
    CHECK(esc.load_from_json_string(json_payload));
    const auto e42 = esc.lookup_entry_by_id(0x0042u);
    CHECK(e42.palette == vj::l10n::ComicPaletteToken::VfxGold);
    CHECK(e42.text == "VFX 红侠\n\xF0\x9F\x8E\xAC");
    CHECK(esc.translate_text("QUOTE_TEST") == "Say \"Henshin\"\\Go");

    vj::l10n::DictionaryStore bad;
    CHECK(!bad.load_from_json_string("{broken json"));
}

void test_dec022_stylized_art_skip_and_scope_filtering() {
    using namespace vj::l10n;
    DictionaryStore zh, en, ja;
    CHECK(zh.load_from_json(resolve_locale_path("assets/locales/zh_CN.json")));
    CHECK(en.load_from_json(resolve_locale_path("assets/locales/en_US.json")));
    CHECK(ja.load_from_json(resolve_locale_path("assets/locales/ja_JP.json")));

    ngc::LocalizationOverlayConfig cfg{};
    cfg.dialogue_scale = 0.75f;
    cfg.right_limit_43 = 500.0f;

    OverlayTextTracker tracker;
    tracker.set_overlay_config(cfg);
    tracker.set_dictionary(&zh);
    CHECK(tracker.skip_stylized_art());

    // Stylized title/art font items must be skipped by default (DEC-022)
    tracker.register_sprite_key(0x1001ULL, "NEW GAME");
    tracker.register_sprite_key(0x1002ULL, "CAPCOM LOGO");
    tracker.register_sprite_key(0x2001ULL, "SYS_PROG_SCAN_CONFIRMED_ON");

    tracker.begin_frame(200u, ngc::AspectRatioMode::Widescreen_16_9);
    tracker.observe_sprite_bind(0x1001ULL, 120.0f, 200.0f, 0u); // NEW GAME -> skipped
    tracker.observe_sprite_bind(0x1002ULL, 120.0f, 100.0f, 0u); // CAPCOM LOGO -> skipped
    tracker.observe_font_draw("LOAD GAME", 120.0f, 240.0f, 0u); // skipped
    tracker.observe_font_draw("OPTION", 120.0f, 280.0f, 0u);    // skipped
    tracker.observe_font_draw("KIDS", 120.0f, 300.0f, 0u);      // skipped
    tracker.observe_font_draw("ADULT", 120.0f, 320.0f, 0u);     // skipped

    CHECK(tracker.batches().empty());
    CHECK(tracker.skipped_stylized_art_count() == 6ull);

    // Allowed scopes: SystemPrompt, FunctionalMenu, StoryDialogue
    tracker.observe_sprite_bind(0x2001ULL, 64.0f, 360.0f, 1u);
    tracker.observe_font_draw("POWER UP", 64.0f, 120.0f, 0u);
    tracker.observe_font_draw("DLG_HENSHIN_CALL", 64.0f, 380.0f, 0u);

    const auto& batches = tracker.batches();
    CHECK(batches.size() == 3u);

    CHECK(batches[0].scope == OverlayScope::SystemPrompt);
    CHECK(batches[0].palette == ComicPaletteToken::SystemCyan);
    CHECK(batches[0].display_text == "按 A 键继续进入游戏。");
    CHECK(std::fabs(batches[0].box.scale_x - batches[0].box.scale_y) < 1e-5f);

    CHECK(batches[1].scope == OverlayScope::FunctionalMenu);
    CHECK(batches[1].palette == ComicPaletteToken::VfxGold);
    CHECK(batches[1].display_text == "技能与道具商店");

    CHECK(batches[2].scope == OverlayScope::StoryDialogue);
    CHECK(batches[2].palette == ComicPaletteToken::HeroRed);
    CHECK(batches[2].display_text == "变身时刻到，宝贝！");

    // DEC-022 StylizedArtSkip MUST hold across ALL 3 aspect ratios AND ALL 3 languages
    const DictionaryStore* dicts[3] = {&zh, &en, &ja};
    const ngc::AspectRatioMode aspects[3] = {
        ngc::AspectRatioMode::Original_4_3,
        ngc::AspectRatioMode::Widescreen_16_9,
        ngc::AspectRatioMode::Ultrawide_21_9
    };
    for (int li = 0; li < 3; ++li) {
        tracker.set_dictionary(dicts[li]);
        for (int ai = 0; ai < 3; ++ai) {
            tracker.begin_frame(300u + static_cast<uint64_t>(li * 3 + ai), aspects[ai]);
            tracker.observe_font_draw("NEW GAME", 120.0f, 200.0f, 0u);
            tracker.observe_font_draw("VIEW MOVIE", 120.0f, 240.0f, 0u);
            tracker.observe_font_draw("ULTRA V-RATED", 120.0f, 280.0f, 0u);
            tracker.observe_font_draw("HENSHIN-A-GO-GO, BABY!", 120.0f, 320.0f, 0u);
            CHECK(tracker.batches().empty());
        }
    }

    // Disabling StoryDialogue filters it out cleanly while keeping FunctionalMenu
    tracker.set_dictionary(&zh);
    tracker.set_scope_enabled(OverlayScope::StoryDialogue, false);
    tracker.begin_frame(201u, ngc::AspectRatioMode::Ultrawide_21_9);
    tracker.observe_font_draw("DLG_HENSHIN_CALL", 64.0f, 380.0f, 0u);
    tracker.observe_font_draw("PAUSE", 64.0f, 120.0f, 0u);
    CHECK(tracker.batches().size() == 1u);
    CHECK(tracker.batches()[0].display_text == "暂停菜单");
    CHECK(tracker.batches()[0].box.logical_canvas_w > 890.0f);
}

void test_dedup_hash_and_vertical_collision_avoidance() {
    using namespace vj::l10n;

    ngc::LocalizationOverlayConfig cfg{};
    cfg.dialogue_scale = 0.75f;
    cfg.right_limit_43 = 500.0f;

    OverlayTextTracker tracker;
    tracker.set_overlay_config(cfg);

    // 1. Dedup key distinguishes page_index and scope
    const uint64_t k_p0_sys = OverlayTextTracker::compute_dedup_key("LINE_A", "第一行字幕", 0u, OverlayScope::SystemPrompt);
    const uint64_t k_p1_sys = OverlayTextTracker::compute_dedup_key("LINE_A", "第一行字幕", 1u, OverlayScope::SystemPrompt);
    const uint64_t k_p0_dlg = OverlayTextTracker::compute_dedup_key("LINE_A", "第一行字幕", 0u, OverlayScope::StoryDialogue);
    CHECK(k_p0_sys != k_p1_sys);
    CHECK(k_p0_sys != k_p0_dlg);

    // 2. Duplicate shadow + fill font draw in the same frame is deduplicated cleanly
    tracker.begin_frame(400u, ngc::AspectRatioMode::Widescreen_16_9);
    tracker.observe_font_draw("プログレッシブモードで表示しますか？", 40.0f, 320.0f, 0u, 0u, OverlayScope::SystemPrompt);
    tracker.observe_font_draw("プログレッシブモードで表示しますか？", 41.0f, 321.0f, 0u, 0u, OverlayScope::SystemPrompt);
    CHECK(tracker.batches().size() == 1u);
    CHECK(tracker.deduplicated_batch_count() == 1ull);

    // 3. Multiple distinct dynamic Shift-JIS lines at identical Y must NOT overlap vertically
    tracker.observe_font_draw("Ａボタンを押してください。", 40.0f, 320.0f, 0u, 0u, OverlayScope::SystemPrompt);
    tracker.observe_font_draw("画面表示モードはプログレッシブモードにセットされました。", 40.0f, 320.0f, 0u, 0u, OverlayScope::SystemPrompt);
    CHECK(tracker.batches().size() == 3u);
    CHECK(tracker.vertical_collision_adjustments() >= 2ull);

    // Verify pairwise non-overlap with >= kOverlayMinVerticalGap separation
    const auto& bs = tracker.batches();
    for (size_t i = 0u; i < bs.size(); ++i) {
        for (size_t j = i + 1u; j < bs.size(); ++j) {
            const bool sep_y =
                (bs[i].box.y + bs[i].box.height + kOverlayMinVerticalGap - 0.1f <= bs[j].box.y) ||
                (bs[j].box.y + bs[j].box.height + kOverlayMinVerticalGap - 0.1f <= bs[i].box.y);
            CHECK(sep_y);
        }
    }
}

} // namespace

int main() {
    test_trilingual_locales_and_json_escapes();
    test_dec022_stylized_art_skip_and_scope_filtering();
    test_dedup_hash_and_vertical_collision_avoidance();

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAIL] test_l10n_overlay_and_locales: %d failure(s).\n", g_failures);
        return 1;
    }
    std::printf("[PASS] test_l10n_overlay_and_locales: all checks passed.\n");
    return 0;
}
