#include "launcher/vj_prod_launcher_settings_bridge.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

std::array<uint8_t, 64u> make_gc_header(const char* game_id_6) {
    std::array<uint8_t, 64u> hdr{};
    for (size_t i = 0u; i < 6u; ++i) {
        hdr[i] = static_cast<uint8_t>(game_id_6[i]);
    }
    hdr[0x1Cu] = 0xC2u;
    hdr[0x1Du] = 0x33u;
    hdr[0x1Eu] = 0x9Fu;
    hdr[0x1Fu] = 0x3Du;
    return hdr;
}

} // namespace

int main() {
    using namespace vj::launcher;

    // 1. DEC-004 Zero-Motion Static Compliance
    constexpr auto comp = VjProdLauncherSettingsBridge::static_compliance();
    VJ_CHECK(comp.zero_motion_static_only);
    VJ_CHECK(!comp.uses_timers);
    VJ_CHECK(!comp.uses_animations);
    VJ_CHECK(!comp.uses_alpha_fades);
    VJ_CHECK(!comp.uses_win32_headers);

    VjProdLauncherSettingsBridge bridge;
    VJ_CHECK(bridge.dpi() == kProdLauncherBaseDpi);
    bridge.set_dpi(144u); // 150 percent DPI
    VJ_CHECK(bridge.dpi() == 144u);
    VJ_CHECK(bridge.scale_px(100) == 150);

    // 2. Trilingual UI switching (zh_CN / en_US / ja_JP)
    VJ_CHECK(bridge.locale() == ProdLauncherLocale::ZhCn);
    VJ_CHECK(bridge.format_launch_button() == "启动游戏");
    VJ_CHECK(bridge.format_tab_label(ProdLauncherTab::Graphics) == "画面渲染");

    VJ_CHECK(bridge.set_locale_tag("en_US"));
    VJ_CHECK(bridge.locale() == ProdLauncherLocale::EnUs);
    VJ_CHECK(bridge.format_launch_button() == "Launch Game");
    VJ_CHECK(bridge.format_tab_label(ProdLauncherTab::Controls) == "Controls");

    VJ_CHECK(bridge.set_locale_tag("ja_JP"));
    VJ_CHECK(bridge.locale() == ProdLauncherLocale::JaJp);
    VJ_CHECK(bridge.format_launch_button() == "ゲーム起動");
    VJ_CHECK(bridge.format_tab_label(ProdLauncherTab::Audio) == "オーディオ");
    VJ_CHECK(!bridge.set_locale_tag("fr_FR"));

    // 3. ISO drag-and-drop probe (GVFJ08 NTSC-J Sweet Mode + invalid extension rejection)
    const std::filesystem::path tmp_iso = std::filesystem::temp_directory_path() / "vj_work09_test_gvfj08.iso";
    {
        const auto hdr = make_gc_header("GVFJ08");
        std::ofstream ofs(tmp_iso, std::ios::binary | std::ios::trunc);
        ofs.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
        ofs.close();
    }
    {
        const auto probe = bridge.handle_dropped_iso_file(tmp_iso);
        VJ_CHECK(probe.valid);
        VJ_CHECK(probe.game_id == "GVFJ08");
        VJ_CHECK(probe.region_code == "NTSC-J");
        VJ_CHECK(probe.sweet_mode_detected);
        VJ_CHECK(bridge.format_region_badge().find("GVFJ08") != std::string::npos);
        VJ_CHECK(bridge.format_region_badge().find("SWEET") != std::string::npos);
    }
    std::error_code ec;
    std::filesystem::remove(tmp_iso, ec);

    // Reject unsupported extension
    const auto bad_ext = bridge.handle_dropped_iso_file("notes.txt");
    VJ_CHECK(!bad_ext.valid);

    // 4. Offscreen static GDI/DIB drawing (DEC-004 opaque, DPI-scaled)
    {
        // Re-probe valid GVFJ08 bytes so badge uses VFX Gold
        const auto hdr = make_gc_header("GVFJ08");
        const auto p = bridge.probe_iso_header_bytes(hdr, "local_disc.iso");
        VJ_CHECK(p.valid);

        ProdLauncherDibSurface surface(640, 480, prod_comic_palette::kDeepCelNavy);
        VJ_CHECK(surface.is_valid());

        const auto badge_res = bridge.paint_region_badge(surface, { 16, 16, 200, 48 });
        VJ_CHECK(badge_res.ok);
        VJ_CHECK(badge_res.physical_rect.w == 300); // 200 * 1.5
        VJ_CHECK(badge_res.physical_rect.h == 72);  // 48 * 1.5
        VJ_CHECK(badge_res.ink_pixels_written > 0u);
        VJ_CHECK(surface.count_color_pixels(prod_comic_palette::kVfxGold) > 0u);

        const auto card_res = bridge.paint_settings_panel_card(surface, { 16, 80, 320, 180 });
        VJ_CHECK(card_res.ok);
        VJ_CHECK(surface.count_color_pixels(prod_comic_palette::kHeroCrimson) > 0u);

        const auto bgra = surface.export_dib_bgra32();
        VJ_CHECK(bgra.size() == static_cast<size_t>(640) * 480u * 4u);
        VJ_CHECK(bgra[3] == 0xFFu);
    }

    // 5. RuntimeConfig v1 -> v3 migration & Clean Template Guard
    {
        const std::string legacy_v1 =
            "{\"iso\":\"C:\\\\Games\\\\GVFJ08.iso\",\"resolution_w\":2560,\"resolution_h\":1440,\"vsync\":false}"; // ngc-audit: allow-drive-path
        const auto mrep = bridge.load_and_migrate_json(legacy_v1);
        VJ_CHECK(mrep.ok);
        VJ_CHECK(mrep.source_schema_version == 1u);
        VJ_CHECK(mrep.migrated);
        VJ_CHECK(mrep.iso_path_preserved);
        VJ_CHECK(bridge.settings().render_width == 2560u);
        VJ_CHECK(bridge.settings().render_height == 1440u);
        VJ_CHECK(!bridge.settings().vsync);

        // Template export MUST force iso_path == ""
        const std::string tpl_json = bridge.export_clean_template_json();
        VJ_CHECK(tpl_json.find("\"iso_path\": \"\"") != std::string::npos);

        // Template file save guard MUST block non-empty iso_path
        const std::filesystem::path tpl_path =
            std::filesystem::temp_directory_path() / "vj_work09_guard.template.json";
        ProdLauncherMigrationReport save_rep{};
        const bool blocked_save = bridge.save_settings_file(tpl_path, save_rep, true);
        VJ_CHECK(!blocked_save);
        VJ_CHECK(save_rep.template_guard_blocked);
        VJ_CHECK(!std::filesystem::exists(tpl_path));

        // Clearing iso_path allows explicit template save
        bridge.mutable_settings().iso_path.clear();
        const bool ok_save = bridge.save_settings_file(tpl_path, save_rep, true);
        VJ_CHECK(ok_save);
        VJ_CHECK(!save_rep.template_guard_blocked);
        VJ_CHECK(std::filesystem::exists(tpl_path));
        std::filesystem::remove(tpl_path, ec);

        // Verify loading attached config/game_settings.template.json works cleanly
        const auto tpl_load = bridge.load_and_migrate_file("config/game_settings.template.json");
        VJ_CHECK(tpl_load.ok);
        VJ_CHECK(bridge.settings().iso_path.empty());
        VJ_CHECK(bridge.settings().render_width == 1920u);
    }

    std::cout << "test_prod_launcher_settings_bridge: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
