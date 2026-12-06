#include "vj_launcher_mod_preview_model.hpp"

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

void test_mod_reordering_and_toggles() {
    using namespace vj::launcher;
    VjLauncherModPreviewModel model{};

    VJ_EXPECT(model.add_mod(ModPrevEntry{"mod_hd_ui", "HD Comic UI", "1.2.0", true, 0}));
    VJ_EXPECT(model.add_mod(ModPrevEntry{"mod_cn_patch", "CN Dialogue Polish", "2.0.0", true, 0}));
    VJ_EXPECT(model.add_mod(ModPrevEntry{"mod_bgm_mix", "Chiptune BGM Pack", "1.0.0", false, 0}));
    VJ_EXPECT(!model.add_mod(ModPrevEntry{"mod_hd_ui", "Duplicate", "1.0.0", true, 0}));
    VJ_EXPECT(model.mod_count() == 3u);
    VJ_EXPECT(model.enabled_mod_count() == 2u);

    // Top item has highest priority
    VJ_EXPECT(model.mods()[0].priority > model.mods()[1].priority);
    VJ_EXPECT(model.mods()[1].priority > model.mods()[2].priority);

    // Cannot move index 0 up
    VJ_EXPECT(model.select_index(0u));
    VJ_EXPECT(!model.move_selected_up());

    // Move index 2 ("mod_bgm_mix") up twice -> becomes index 0
    VJ_EXPECT(model.select_index(2u));
    VJ_EXPECT(model.move_selected_up());
    VJ_EXPECT(model.selected_index() == 1u);
    VJ_EXPECT(model.move_selected_up());
    VJ_EXPECT(model.selected_index() == 0u);
    VJ_EXPECT(model.selected_mod()->id == "mod_bgm_mix");
    VJ_EXPECT(model.mods()[0].priority == 30);

    // Move back down once -> index 1
    VJ_EXPECT(model.move_selected_down());
    VJ_EXPECT(model.selected_index() == 1u);
    VJ_EXPECT(model.mods()[1].id == "mod_bgm_mix");

    // Toggle enable on selected mod
    VJ_EXPECT(model.toggle_selected_enabled());
    VJ_EXPECT(model.mods()[1].enabled);
    VJ_EXPECT(model.enabled_mod_count() == 3u);

    VJ_EXPECT(model.set_mod_enabled(0u, false));
    VJ_EXPECT(model.enabled_mod_count() == 2u);
}

void test_hd_pack_locale_preview_and_swatches() {
    using namespace vj::launcher;
    VjLauncherModPreviewModel model{};

    ModPrevHdPackState hd{};
    hd.hd_packs_enabled = false;
    hd.active_pack_name = "vj_4k_cel";
    hd.max_cache_mb     = 99999u; // clamped to 4096
    model.set_hd_pack_state(hd);
    VJ_EXPECT(!model.hd_pack_state().hd_packs_enabled);
    VJ_EXPECT(model.hd_pack_state().max_cache_mb == 4096u);

    model.set_preview_locale(ModPrevLocale::ZhCn);
    VJ_EXPECT(model.preview_sample_headline().find("红侠乔") != std::string::npos);
    VJ_EXPECT(model.preview_hd_status_label().find("已关闭") != std::string::npos);

    model.set_hd_packs_enabled(true);
    model.set_preview_locale(ModPrevLocale::EnUs);
    VJ_EXPECT(model.preview_hd_status_label().find("Enabled") != std::string::npos);
    model.set_preview_locale(ModPrevLocale::JaJp);
    VJ_EXPECT(model.preview_sample_headline().find("ジョー") != std::string::npos);

    // Swatch RGBA fidelity
    const auto swatches = VjLauncherModPreviewModel::comic_palette_swatches();
    VJ_EXPECT(swatches[0].rgba8888 == 0x101014FFu);
    VJ_EXPECT(swatches[1].rgba8888 == 0xE62117FFu);
    VJ_EXPECT(swatches[2].rgba8888 == 0xFFD21EFFu);
    VJ_EXPECT(swatches[3].rgba8888 == 0xFFFDF8FFu);

    const std::string json = model.export_state_json();
    VJ_EXPECT(json.find("\"hd_packs_enabled\":true") != std::string::npos);
    VJ_EXPECT(json.find("\"#E62117FF\"") != std::string::npos);
}

} // namespace

int main() {
    test_mod_reordering_and_toggles();
    test_hd_pack_locale_preview_and_swatches();

    std::cout << "test_launcher_mod_preview_model: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}
