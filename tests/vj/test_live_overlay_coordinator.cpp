#include "vj_live_overlay_coordinator.hpp"

#include <cstdint>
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
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::l10n;

    LiveOverlayCoordinatorConfig cfg{};
    cfg.callout_locale    = CalloutLocale::ZhCn;
    cfg.skip_stylized_art = true;
    cfg.enable_font_atlas = true;
    cfg.safe_box_16x9     = {32.0f, 16.0f, 608.0f, 464.0f};

    VjLiveOverlayCoordinator coordinator(cfg);

    // Register synthetic test callouts to guarantee deterministic lookup regardless of locale defaults.
    CalloutDefinition v_def{};
    v_def.key     = "VIEWTIFUL!";
    v_def.zh_cn   = "红侠无敌！";
    v_def.en_us   = "VIEWTIFUL!";
    v_def.ja_jp   = "ビューティフル！";
    v_def.palette = ComicPaletteToken::VfxGold;
    v_def.scope   = OverlayScope::FunctionalMenu;
    coordinator.callout_localizer().register_callout(v_def);

    CalloutDefinition a_def{};
    a_def.key     = "AWESOME!";
    a_def.zh_cn   = "精彩绝伦！";
    a_def.en_us   = "AWESOME!";
    a_def.ja_jp   = "オーサム！";
    a_def.palette = ComicPaletteToken::AlertYellow;
    a_def.scope   = OverlayScope::FunctionalMenu;
    coordinator.callout_localizer().register_callout(a_def);

    CalloutDefinition c_def{};
    c_def.key     = "COOL!";
    c_def.zh_cn   = "酷毙了！";
    c_def.en_us   = "COOL!";
    c_def.ja_jp   = "クール！";
    c_def.palette = ComicPaletteToken::SystemCyan;
    c_def.scope   = OverlayScope::FunctionalMenu;
    coordinator.callout_localizer().register_callout(c_def);

    coordinator.begin_frame(1ull, ngc::AspectRatioMode{});

    // 1. DEC-022 StylizedArtSkip exclusion (must NEVER be overlaid)
    const std::vector<std::string> skipped_titles = {
        "NEW GAME", "PRESS START", "VIEWTIFUL JOE", "KIDS", "ADULT", "SWEET MODE"
    };
    for (const std::string& title : skipped_titles) {
        L10nTransformRequest req{};
        req.raw_text = title;
        req.base_x   = 100.0f;
        req.base_y   = 100.0f;
        const LiveOverlaySubmissionResult r = coordinator.submit_dialogue(req);
        VJ_CHECK(!r.emitted);
        VJ_CHECK(r.skipped_stylized_art);

        const LiveOverlaySubmissionResult c = coordinator.submit_callout(title, 100.0f, 100.0f);
        VJ_CHECK(!c.emitted);
        VJ_CHECK(c.skipped_stylized_art);
    }
    VJ_CHECK(coordinator.active_batch().empty());

    // 2. Dialogue submission with <04> pagination & 16:9 safe-box clamping
    L10nTransformRequest dlg_req{};
    dlg_req.raw_text       = "DLG_TEST_PAGE1<04>DLG_TEST_PAGE2";
    dlg_req.base_x         = -50.0f; // Out of left safe box
    dlg_req.base_y         = 900.0f; // Out of bottom safe box
    dlg_req.page_index     = 0u;
    dlg_req.explicit_scope = OverlayScope::StoryDialogue;
    const LiveOverlaySubmissionResult dlg_res = coordinator.submit_dialogue(dlg_req);
    VJ_CHECK(dlg_res.emitted);
    VJ_CHECK(!dlg_res.skipped_stylized_art);
    VJ_CHECK(dlg_res.item.kind == OverlayItemKind::Dialogue);
    VJ_CHECK(dlg_res.item.clamped_x >= cfg.safe_box_16x9.left);
    VJ_CHECK(dlg_res.item.clamped_y <= cfg.safe_box_16x9.bottom);
    VJ_CHECK(dlg_res.item.outline_rgba == static_cast<uint32_t>(ComicPaletteToken::OutlineBlack));
    VJ_CHECK(!dlg_res.item.glyphs.empty());

    // 3. Callouts preserve exact ComicPaletteToken fill/outline colors & bake font atlas glyphs
    const LiveOverlaySubmissionResult c1 = coordinator.submit_callout("VIEWTIFUL!", 700.0f, 200.0f);
    VJ_CHECK(c1.emitted);
    VJ_CHECK(c1.item.kind == OverlayItemKind::Callout);
    VJ_CHECK(c1.item.palette == ComicPaletteToken::VfxGold);
    VJ_CHECK(c1.item.fill_rgba == static_cast<uint32_t>(ComicPaletteToken::VfxGold));
    VJ_CHECK(c1.item.outline_rgba == static_cast<uint32_t>(ComicPaletteToken::OutlineBlack));
    VJ_CHECK(c1.item.clamped_x + c1.item.box_width <= cfg.safe_box_16x9.right + 0.01f);
    VJ_CHECK(!c1.item.glyphs.empty());

    const LiveOverlaySubmissionResult c2 = coordinator.submit_callout("AWESOME!", 300.0f, 180.0f);
    VJ_CHECK(c2.emitted);
    VJ_CHECK(c2.item.palette == ComicPaletteToken::AlertYellow);

    const LiveOverlaySubmissionResult c3 = coordinator.submit_callout("COOL!", 320.0f, 220.0f);
    VJ_CHECK(c3.emitted);
    VJ_CHECK(c3.item.palette == ComicPaletteToken::SystemCyan);

    // 4. Batch accumulation and font atlas glyph metric synchronization
    VJ_CHECK(coordinator.active_batch().size() == 4u);
    VJ_CHECK(coordinator.font_atlas() != nullptr);
    const LiveOverlayCoordinatorStats st = coordinator.stats();
    VJ_CHECK(st.frames_begun == 1ull);
    VJ_CHECK(st.dialogues_emitted == 1ull);
    VJ_CHECK(st.callouts_emitted == 3ull);
    VJ_CHECK(st.stylized_art_skipped == 12ull);
    VJ_CHECK(st.glyphs_baked > 0ull);
    VJ_CHECK(st.atlas.glyph_count > 0u);

    // 5. Palette mapping helper coverage
    VJ_CHECK(VjLiveOverlayCoordinator::map_to_atlas_palette(ComicPaletteToken::HeroRed) ==
             vj::gfx::ComicPaletteToken::DangerCrimson);
    VJ_CHECK(VjLiveOverlayCoordinator::map_to_atlas_palette(ComicPaletteToken::VfxGold) ==
             vj::gfx::ComicPaletteToken::MenuGold);
    VJ_CHECK(VjLiveOverlayCoordinator::map_to_atlas_palette(ComicPaletteToken::AlertYellow) ==
             vj::gfx::ComicPaletteToken::HeroYellowRed);
    VJ_CHECK(VjLiveOverlayCoordinator::map_to_atlas_palette(ComicPaletteToken::SystemCyan) ==
             vj::gfx::ComicPaletteToken::VfxCyanBlue);

    // 6. Frame reset clears active batch cleanly
    coordinator.begin_frame(2ull, ngc::AspectRatioMode{});
    VJ_CHECK(coordinator.active_batch().empty());
    VJ_CHECK(coordinator.stats().frames_begun == 2ull);

    std::cout << "test_live_overlay_coordinator: passed=" << g_passed << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
