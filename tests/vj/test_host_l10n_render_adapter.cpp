#include "l10n/vj_host_l10n_render_adapter.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;

void require_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(expr) require_true((expr), #expr, __LINE__)

void write_text_file(const std::filesystem::path& path, const std::string& content) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    CHECK(static_cast<bool>(ofs));
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    ofs.close();
}

} // namespace

int main() {
    using namespace vj::l10n;

    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path();
    const std::filesystem::path zh_path = tmp_dir / "vj_test_l10n_zh.json";
    const std::filesystem::path ja_path = tmp_dir / "vj_test_l10n_ja.json";
    const std::filesystem::path patch_path = tmp_dir / "vj_test_l10n_patch.json";

    write_text_file(
        zh_path,
        "{\n"
        "  \"DLG_HENSHIN\": \"变身！{超人|ちょうじん}乔参上！\",\n"
        "  \"MENU_TITLE\": \"要购买这项VFX技能吗？\",\n"
        "  \"MENU_YES\": \"立即购买\",\n"
        "  \"MENU_NO\": \"再看看\"\n"
        "}\n"
    );
    write_text_file(
        ja_path,
        "{\n"
        "  \"DLG_HENSHIN\": \"変身！{超人|ちょうじん}ジョー参上！\"\n"
        "}\n"
    );
    write_text_file(
        patch_path,
        "{\n"
        "  \"DLG_HENSHIN\": \"变身！红侠乔伊参上！\"\n"
        "}\n"
    );

    HostL10nAdapterConfig cfg{};
    cfg.primary_locale = HotReloadLocale::ZhCn;
    cfg.aspect_mode = BubbleAspectMode::Ratio16x9;
    cfg.efb_scale_factor = 3u;
    cfg.skip_stylized_art = true;

    VjHostL10nRenderAdapter adapter(cfg);
    CHECK(adapter.register_locale_base_file(HotReloadLocale::ZhCn, zh_path));
    CHECK(adapter.register_locale_base_file(HotReloadLocale::JaJp, ja_path));

    // 1. DEC-022 StylizedArtSkip exclusion check
    const std::vector<uint8_t> art_sjis = {0x83u, 0x72u, 0x83u, 0x85u, 0x00u};
    HostL10nDialogueRequest art_req{};
    art_req.raw_sjis_bytes = art_sjis;
    art_req.scope = HostL10nScope::StylizedArtSkip;
    const HostL10nDialogueOutput art_out = adapter.process_raw_sjis_dialogue(art_req);
    CHECK(!art_out.emitted);
    CHECK(art_out.skipped_stylized_art);
    CHECK(art_out.gpu_quads.vertices.empty());
    CHECK(adapter.stats().stylized_art_skipped == 1ull);

    // 2. End-to-end Japanese Shift-JIS guest hook (<02:1> HeroRed + 2-byte SJIS + <04> page split)
    //    -> Chinese comic speech bubble -> 3-layer GPU quad vertices with exact HeroRed palette
    const std::vector<uint8_t> sjis_stream = {
        0x02u, 0x01u,             // <02:1> HeroRed color switch
        0x95u, 0xCFu, 0x90u, 0x67u, // Shift-JIS 2-byte chars
        0x04u,                    // <04> page split
        0x83u, 0x57u, 0x83u, 0x87u, 0x00u
    };

    HostL10nDialogueRequest dlg_req{};
    dlg_req.raw_sjis_bytes = sjis_stream;
    dlg_req.explicit_key = "DLG_HENSHIN";
    dlg_req.scope = HostL10nScope::DialogueBubble;
    dlg_req.page_index = 0u;
    dlg_req.portrait.side = BubblePortraitSide::Left;
    dlg_req.portrait.rect = {24.0f, 300.0f, 120.0f, 140.0f};

    const HostL10nDialogueOutput zh_out = adapter.process_raw_sjis_dialogue(dlg_req);
    CHECK(zh_out.emitted);
    CHECK(!zh_out.skipped_stylized_art);
    CHECK(zh_out.sanitized.pages.size() == 2u);
    CHECK(zh_out.sanitized.double_byte_sjis_count >= 4u);
    CHECK(zh_out.lookup.found);
    CHECK(zh_out.lookup.resolved_locale == HotReloadLocale::ZhCn);
    CHECK(zh_out.resolved_palette == TypoPaletteToken::HeroRed);

    // Exact HeroRed ComicPaletteToken colors
    const TypoPaletteStyle hero_style = VjComicTypographyEngine::resolve_palette(TypoPaletteToken::HeroRed);
    CHECK(zh_out.fill_rgba == hero_style.fill_rgba);
    CHECK(zh_out.outline_rgba == hero_style.outline_rgba);
    CHECK(zh_out.shadow_rgba == hero_style.shadow_rgba);

    // Ruby annotations must be stripped in ZhCn locale
    CHECK(zh_out.typography.ruby_segments_found == 1u);
    CHECK(zh_out.typography.ruby_segments_emitted == 0u);
    CHECK(zh_out.typography.ruby_glyphs.empty());
    CHECK(!zh_out.typography.base_glyphs.empty());

    // GPU 3-layer quad emission: DropShadow -> InkOutline -> ForegroundFill
    CHECK(zh_out.gpu_quads.shadow_quad_count == zh_out.typography.base_glyphs.size());
    CHECK(zh_out.gpu_quads.outline_quad_count == zh_out.typography.base_glyphs.size());
    CHECK(zh_out.gpu_quads.fill_quad_count == zh_out.typography.base_glyphs.size());
    CHECK(zh_out.gpu_quads.vertices.size() == zh_out.typography.base_glyphs.size() * 3u * 4u);
    CHECK(zh_out.gpu_quads.indices.size() == zh_out.typography.base_glyphs.size() * 3u * 6u);
    CHECK(zh_out.gpu_quads.vertices.front().layer == AtlasBatchLayer::DropShadow);
    CHECK(zh_out.gpu_quads.vertices.back().layer == AtlasBatchLayer::ForegroundFill);

    // Verify foreground fill vertex RGB matches HeroRed fill_rgba
    float exp_r = 0.0f, exp_g = 0.0f, exp_b = 0.0f, exp_a = 0.0f;
    VjL10nAtlasBatchRenderer::unpack_rgba_u32(hero_style.fill_rgba, exp_r, exp_g, exp_b, exp_a);
    const AtlasBatchVertex& fg_vtx = zh_out.gpu_quads.vertices.back();
    CHECK(std::fabs(fg_vtx.color_r - exp_r) < 1e-4f);
    CHECK(std::fabs(fg_vtx.color_g - exp_g) < 1e-4f);
    CHECK(std::fabs(fg_vtx.color_b - exp_b) < 1e-4f);

    // 3. Japanese locale emits ruby furigana glyphs
    adapter.set_primary_locale(HotReloadLocale::JaJp);
    const HostL10nDialogueOutput ja_out = adapter.process_raw_sjis_dialogue(dlg_req);
    CHECK(ja_out.emitted);
    CHECK(ja_out.lookup.resolved_locale == HotReloadLocale::JaJp);
    CHECK(ja_out.typography.ruby_segments_emitted == 1u);
    CHECK(!ja_out.typography.ruby_glyphs.empty());

    // 4. Fan-patch hot-reload overrides base ZhCn entry
    adapter.set_primary_locale(HotReloadLocale::ZhCn);
    CHECK(adapter.register_locale_patch_file("fan_patch", HotReloadLocale::ZhCn, patch_path, 200));
    const HostL10nDialogueOutput patched_out = adapter.process_raw_sjis_dialogue(dlg_req);
    CHECK(patched_out.lookup.source_tier == HotReloadSourceTier::FanPatch);
    CHECK(patched_out.lookup.text.find("红侠乔伊") != std::string::npos);

    // 5. Multi-choice comic prompt menu layout + GPU quads
    HostL10nChoiceMenuRequest mreq{};
    mreq.preset = ChoiceMenuPreset::ShopBuy;
    mreq.title_key = "MENU_TITLE";
    mreq.title_fallback = "Buy?";
    mreq.selected_index = 0u;
    mreq.items = {
        {"yes", "MENU_YES", "Yes", "A", true},
        {"no", "MENU_NO", "No", "B", true}
    };
    const HostL10nChoiceMenuOutput mout = adapter.process_choice_menu(mreq);
    CHECK(mout.emitted);
    CHECK(mout.layout.valid);
    CHECK(mout.resolved_option_count == 2u);
    CHECK(mout.layout.all_within_safe_box);
    CHECK(mout.gpu_quads.fill_quad_count > 0u);
    CHECK(adapter.stats().choice_menus_emitted == 1ull);
    CHECK(adapter.stats().total_quads_emitted > 0ull);

    std::error_code ec;
    std::filesystem::remove(zh_path, ec);
    std::filesystem::remove(ja_path, ec);
    std::filesystem::remove(patch_path, ec);

    std::printf("ALL %d ASSERTIONS PASSED (test_host_l10n_render_adapter)\n", g_assertions);
    return 0;
}
