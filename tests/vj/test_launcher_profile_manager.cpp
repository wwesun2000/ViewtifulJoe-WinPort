#include "vj_launcher_profile_manager.hpp"

#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>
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
    using namespace vj::launcher;

    VjLauncherProfileManager mgr{};

    // 1. Per-region default presets (GVFJ08 / GVFE08 / GVFP08)
    VJ_CHECK(VjLauncherProfileManager::is_supported_game_id("GVFJ08"));
    VJ_CHECK(VjLauncherProfileManager::is_supported_game_id("GVFE08"));
    VJ_CHECK(VjLauncherProfileManager::is_supported_game_id("GVFP08"));
    VJ_CHECK(!VjLauncherProfileManager::is_supported_game_id("INVALID"));

    const std::vector<std::string> ids = mgr.list_profile_game_ids();
    VJ_CHECK(ids.size() == 3u);

    const LauncherProfile jp = mgr.get_or_default_profile("GVFJ08");
    const LauncherProfile us = mgr.get_or_default_profile("GVFE08");
    const LauncherProfile eu = mgr.get_or_default_profile("GVFP08");
    VJ_CHECK(jp.sweet_mode_default);
    VJ_CHECK(!us.sweet_mode_default);
    VJ_CHECK(!eu.sweet_mode_default);
    VJ_CHECK(jp.config.language == vj::GameLanguage::SimplifiedChinese);
    VJ_CHECK(us.config.language == vj::GameLanguage::English);
    VJ_CHECK(jp.config.iso_path.empty());
    VJ_CHECK(us.config.iso_path.empty());
    VJ_CHECK(eu.config.iso_path.empty());

    // 2. Template export strictly sanitizes iso_path to ""
    LauncherProfile dirty = jp;
    dirty.config.iso_path = "C:\\Users\\Demo\\local_image.bin"; // ngc-audit: allow-drive-path
    dirty.config.render_width = 2560u;
    dirty.config.render_height = 1440u;
    dirty.config.internal_scale_factor = 4u;
    const ProfileValidationResult upsert_ok = mgr.upsert_profile(dirty);
    VJ_CHECK(upsert_ok.ok);

    const ProfileExportResult tpl_export = mgr.export_profile_json("GVFJ08", true);
    VJ_CHECK(tpl_export.ok);
    VJ_CHECK(tpl_export.json.find("\"iso_path\":\"\"") != std::string::npos);
    VJ_CHECK(tpl_export.json.find("local_image") == std::string::npos);
    VJ_CHECK(tpl_export.json.find("\"render_width\":2560") != std::string::npos);

    // 3. Save / load roundtrip on disk with clean stream closure before removal
    std::error_code ec{};
    const std::filesystem::path tmp_path =
        std::filesystem::temp_directory_path(ec) / "vj_launcher_profile_mgr_test.json";
    std::filesystem::remove(tmp_path, ec);

    std::string io_err{};
    VJ_CHECK(mgr.save_profile_file("GVFJ08", tmp_path, true, io_err));
    VJ_CHECK(io_err.empty());

    LauncherProfile reloaded{};
    VJ_CHECK(mgr.load_profile_file(tmp_path, reloaded, io_err));
    VJ_CHECK(io_err.empty());
    VJ_CHECK(reloaded.game_id == "GVFJ08");
    VJ_CHECK(reloaded.config.iso_path.empty());
    VJ_CHECK(reloaded.config.render_width == 2560u);
    VJ_CHECK(reloaded.config.render_height == 1440u);
    VJ_CHECK(reloaded.config.internal_scale_factor == 4u);

    std::filesystem::remove(tmp_path, ec);
    VJ_CHECK(!std::filesystem::exists(tmp_path, ec));

    // 4. Conflict rejection (duplicate XboxInputSource bindings)
    LauncherProfile conflicted = us;
    conflicted.config.bind_gc_a = static_cast<int>(vj::XboxInputSource::BtnA);
    conflicted.config.bind_gc_b = static_cast<int>(vj::XboxInputSource::BtnA);
    const ProfileValidationResult conflict_res = mgr.upsert_profile(conflicted);
    VJ_CHECK(!conflict_res.ok);
    VJ_CHECK(!conflict_res.errors.empty());

    // 5. Subpanel bridge integration (conflict-free validation)
    VjLauncherSubpanelsBridge subpanels("config/game_settings.json");
    const ProfileExportResult with_bridge = mgr.export_profile_json("GVFE08", true, &subpanels);
    VJ_CHECK(with_bridge.ok);
    VJ_CHECK(with_bridge.json.find("\"game_id\":\"GVFE08\"") != std::string::npos);

    std::cout << "test_launcher_profile_manager: passed=" << g_passed << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
