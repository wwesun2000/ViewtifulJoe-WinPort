// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for VjL10nPipeline
// ============================================================================

#include "l10n/vj_l10n_pipeline.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::l10n::L10nPipelineConfig;
using vj::l10n::L10nPipelineStats;
using vj::l10n::L10nTransformRequest;
using vj::l10n::L10nTransformResult;
using vj::l10n::OverlayScope;
using vj::l10n::VjL10nPipeline;

void test_end_to_end_furigana_dict_pages_and_tracker() {
    L10nPipelineConfig cfg{};
    cfg.default_max_cols = 20u;
    cfg.skip_stylized_art = true;
    VjL10nPipeline pipeline(cfg);

    const std::string dict_json = R"({
        "locale": "zh-CN",
        "entries": {
            "HENSHIN_JOE": {
                "text": "变身！红莲英雄乔参上！<04>准备好迎接慢动作反击了吗？",
                "palette": "HeroRed",
                "scope": "StoryDialogue"
            }
        }
    })";
    VJ_CHECK(pipeline.load_dictionary_json_string(dict_json));

    pipeline.begin_frame(1ull, ngc::AspectRatioMode::Widescreen_16_9);

    // Page 0: raw text contains ruby/style tags around canonical key
    L10nTransformRequest req0{};
    req0.raw_text = "<COLOR=RED>HENSHIN_JOE</COLOR>";
    req0.base_x = 40.0f;
    req0.base_y = 320.0f;
    req0.page_index = 0u;
    req0.max_cols = 16u;

    const L10nTransformResult r0 = pipeline.process_text_run(req0);
    VJ_CHECK(!r0.skipped_stylized_art);
    VJ_CHECK(r0.dictionary_hit);
    VJ_CHECK(r0.resolved_scope == OverlayScope::StoryDialogue);
    VJ_CHECK(r0.total_pages == 2u);
    VJ_CHECK(r0.active_page_index == 0u);
    VJ_CHECK(!r0.active_page_text.empty());
    VJ_CHECK(!r0.wrapped_page_text.empty());
    VJ_CHECK(r0.emitted_to_tracker);
    VJ_CHECK(pipeline.tracker().batches().size() == 1u);

    // Page 1: advances to second <04> segment
    L10nTransformRequest req1 = req0;
    req1.page_index = 1u;
    const L10nTransformResult r1 = pipeline.process_text_run(req1);
    VJ_CHECK(r1.dictionary_hit);
    VJ_CHECK(r1.active_page_index == 1u);
    VJ_CHECK(r1.active_page_text != r0.active_page_text);
    VJ_CHECK(r1.emitted_to_tracker);
    VJ_CHECK(pipeline.tracker().batches().size() == 2u);
}

void test_dec022_stylized_art_skip() {
    VjL10nPipeline pipeline{};
    pipeline.begin_frame(2ull, ngc::AspectRatioMode::Original_4_3);

    const char* art_keys[] = {"NEW GAME", "PRESS START", "VIEWTIFUL JOE"};
    for (const char* k : art_keys) {
        L10nTransformRequest req{};
        req.raw_text = k;
        const L10nTransformResult res = pipeline.process_text_run(req);
        VJ_CHECK(res.skipped_stylized_art);
        VJ_CHECK(res.resolved_scope == OverlayScope::StylizedArtSkip);
        VJ_CHECK(!res.emitted_to_tracker);
    }

    VJ_CHECK(pipeline.tracker().batches().empty());
    const L10nPipelineStats st = pipeline.stats();
    VJ_CHECK(st.stylized_art_skips == 3ull);
}

void test_shift_jis_slicing_and_mixed_encoding_safety() {
    // 2-byte Shift-JIS (0x82 0xA0) + 0x04 page break + ASCII "OK"
    const std::vector<uint8_t> sjis_stream = {0x82u, 0xA0u, 0x04u, 'O', 'K'};
    const auto pages = VjL10nPipeline::slice_raw_shift_jis_pages(sjis_stream, 0x04u);
    VJ_CHECK(pages.size() == 2u);
    VJ_CHECK(pages[0].size() == 2u);
    VJ_CHECK(pages[1].size() == 2u);

    VjL10nPipeline pipeline{};
    pipeline.begin_frame(3ull, ngc::AspectRatioMode::Widescreen_16_9);

    // Mixed invalid byte + ASCII text must sanitize safely without crashing
    L10nTransformRequest req{};
    req.raw_text = std::string("VFX ") + static_cast<char>(0xFFu) + " READY";
    const L10nTransformResult res = pipeline.process_text_run(req);
    VJ_CHECK(!res.sanitized_utf8.empty());
    VJ_CHECK(!res.wrapped_page_text.empty());

    pipeline.reset();
    const L10nPipelineStats st = pipeline.stats();
    VJ_CHECK(st.total_processed == 0ull);
    VJ_CHECK(st.stylized_art_skips == 0ull);
}

} // namespace

int main() {
    test_end_to_end_furigana_dict_pages_and_tracker();
    test_dec022_stylized_art_skip();
    test_shift_jis_slicing_and_mixed_encoding_safety();

    if (g_failures != 0) {
        std::cerr << "test_l10n_pipeline FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_l10n_pipeline PASSED (all 3 test suites).\n";
    return EXIT_SUCCESS;
}
