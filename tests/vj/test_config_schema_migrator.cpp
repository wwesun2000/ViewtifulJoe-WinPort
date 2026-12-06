#include "vj_config_schema_migrator.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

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

#define VJ_EXPECT(expr) check((expr), #expr, __LINE__)

std::string read_entire_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    in.close();
    return ss.str();
}

} // namespace

int main() {
    using vj::runtime::ConfigMigrationReport;
    using vj::runtime::ConfigMigrationResult;
    using vj::runtime::VjConfigSchemaMigrator;

    // 1. Template path detection (case-insensitive & slash-normalized)
    VJ_EXPECT(VjConfigSchemaMigrator::is_template_config_path("config/game_settings.template.json"));
    VJ_EXPECT(VjConfigSchemaMigrator::is_template_config_path("C:\\Repo\\Config\\Game_Settings.Template.JSON")); // ngc-audit: allow-drive-path
    VJ_EXPECT(VjConfigSchemaMigrator::is_template_config_path("custom_profile.template.json"));
    VJ_EXPECT(!VjConfigSchemaMigrator::is_template_config_path("config/vj_settings.json"));
    VJ_EXPECT(!VjConfigSchemaMigrator::is_template_config_path(""));

    // 2. Legacy v1 migration with local iso_path preservation + unknown-key retention telemetry
    const std::string sample_v1_iso = "D:/LocalVault/GVFJ08_user.iso"; // ngc-audit: allow-drive-path
    const std::string legacy_v1_json =
        "{\n"
        "  \"iso\": \"" + sample_v1_iso + "\",\n"
        "  \"efb_scale\": 4,\n"
        "  \"widescreen\": false,\n"
        "  \"aa_mode\": 8,\n"
        "  \"aniso\": 8,\n"
        "  \"gfx_backend\": \"d3d11\",\n"
        "  \"lang\": \"ja_JP\",\n"
        "  \"fps_limit\": false,\n"
        "  \"volume\": 0.75,\n"
        "  \"muted\": true,\n"
        "  \"xinput_enabled\": false,\n"
        "  \"rumble\": false,\n"
        "  \"deadzone_l\": 0.25,\n"
        "  \"deadzone_r\": 0.30,\n"
        "  \"god_mode\": true,\n"
        "  \"inf_energy\": true,\n"
        "  \"inf_credits\": true,\n"
        "  \"unlock_all\": true,\n"
        "  \"skip_launcher\": true,\n"
        "  \"custom_experimental_flag\": true,\n"
        "  \"nested_user_telemetry\": {\"tag\": \"alpha\", \"retries\": 3}\n"
        "}\n";

    VJ_EXPECT(VjConfigSchemaMigrator::detect_schema_version(legacy_v1_json) == 1u);
    const ConfigMigrationResult v1_res = VjConfigSchemaMigrator::migrate_json_string(legacy_v1_json);
    VJ_EXPECT(v1_res.report.ok);
    VJ_EXPECT(v1_res.report.migrated);
    VJ_EXPECT(v1_res.report.source_schema_version == 1u);
    VJ_EXPECT(v1_res.report.target_schema_version == VjConfigSchemaMigrator::kCurrentSchemaVersion);
    VJ_EXPECT(v1_res.report.iso_path_preserved);
    VJ_EXPECT(v1_res.config.iso_path == sample_v1_iso);
    VJ_EXPECT(v1_res.config.internal_scale_factor == 4u);
    VJ_EXPECT(v1_res.config.aspect_ratio == vj::AspectRatioMode::Original_4_3);
    VJ_EXPECT(v1_res.config.msaa_mode == vj::AntiAliasingMode::MSAA_8x);
    VJ_EXPECT(v1_res.config.anisotropic_filtering == 8u);
    VJ_EXPECT(v1_res.config.backend == vj::GraphicsBackend::Direct3D11);
    VJ_EXPECT(v1_res.config.language == vj::GameLanguage::Japanese);
    VJ_EXPECT(!v1_res.config.limit_fps_60);
    VJ_EXPECT(std::fabs(v1_res.config.audio_volume - 0.75f) < 1e-4f);
    VJ_EXPECT(v1_res.config.audio_muted);
    VJ_EXPECT(!v1_res.config.enable_xinput);
    VJ_EXPECT(!v1_res.config.enable_vibration);
    VJ_EXPECT(v1_res.config.cheat_god_mode);
    VJ_EXPECT(v1_res.config.skip_launcher_gui);
    VJ_EXPECT(v1_res.report.migrated_fields.size() >= 18u);
    VJ_EXPECT(v1_res.report.unknown_keys.size() == 2u);
    VJ_EXPECT(v1_res.report.unknown_keys[0].key == "custom_experimental_flag");
    VJ_EXPECT(v1_res.report.unknown_keys[1].key == "nested_user_telemetry");

    // 3. Legacy v2 migration + fallback local iso_path preservation
    const std::string legacy_v2_json = R"json({
        "resolution_w": 2560,
        "resolution_h": 1440,
        "scale_factor": 5,
        "fxaa": false,
        "cinesco_crop": false,
        "copy_deflicker_off": false,
        "hd_font": false,
        "log_max_mb": 12,
        "iso_path": ""
    })json";

    VJ_EXPECT(VjConfigSchemaMigrator::detect_schema_version(legacy_v2_json) == 2u);
    const std::string fallback_iso = "E:/Backup/GVFJ08_local.iso"; // ngc-audit: allow-drive-path
    const ConfigMigrationResult v2_res = VjConfigSchemaMigrator::migrate_json_string(legacy_v2_json, fallback_iso);
    VJ_EXPECT(v2_res.report.ok);
    VJ_EXPECT(v2_res.report.source_schema_version == 2u);
    VJ_EXPECT(v2_res.config.render_width == 2560u);
    VJ_EXPECT(v2_res.config.render_height == 1440u);
    VJ_EXPECT(v2_res.config.internal_scale_factor == 5u);
    VJ_EXPECT(!v2_res.config.enable_fxaa);
    VJ_EXPECT(!v2_res.config.remove_cinesco_bars);
    VJ_EXPECT(!v2_res.config.disable_copy_deflicker);
    VJ_EXPECT(!v2_res.config.enable_hd_chinese_font);
    VJ_EXPECT(v2_res.config.log_max_file_mb == 12u);
    VJ_EXPECT(v2_res.config.iso_path == fallback_iso);
    VJ_EXPECT(v2_res.report.iso_path_preserved);

    // 4. Canonical key takes precedence over legacy key when both are present
    const std::string old_iso = "D:/Old.iso"; // ngc-audit: allow-drive-path
    const std::string can_iso = "D:/Canonical.iso"; // ngc-audit: allow-drive-path
    const std::string mixed_json =
        "{\n"
        "  \"iso\": \"" + old_iso + "\",\n"
        "  \"iso_path\": \"" + can_iso + "\",\n"
        "  \"efb_scale\": 2,\n"
        "  \"internal_scale_factor\": 6\n"
        "}\n";
    const ConfigMigrationResult mixed_res = VjConfigSchemaMigrator::migrate_json_string(mixed_json);
    VJ_EXPECT(mixed_res.report.ok);
    VJ_EXPECT(mixed_res.config.iso_path == can_iso);
    VJ_EXPECT(mixed_res.config.internal_scale_factor == 6u);

    // 5. Strict template guard refusal: NEVER emit non-empty iso_path into *.template.json
    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "vj_work37_migrator_test";
    std::error_code ec;
    std::filesystem::create_directories(tmp_dir, ec);

    const std::string template_target = (tmp_dir / "game_settings.template.json").string();
    const std::string user_target     = (tmp_dir / "vj_settings.json").string();
    std::filesystem::remove(template_target, ec);
    std::filesystem::remove(user_target, ec);

    ConfigMigrationReport guard_report{};
    const bool blocked_nonempty = VjConfigSchemaMigrator::save_migrated_file(
        template_target, v1_res.config, &guard_report, v1_res.report.unknown_keys, true
    );
    VJ_EXPECT(!blocked_nonempty);
    VJ_EXPECT(guard_report.template_guard_blocked);
    VJ_EXPECT(!std::filesystem::exists(template_target));

    // Also refuse overwriting template without explicit opt-in even if iso_path is empty
    vj::RuntimeConfig clean_template_cfg{};
    clean_template_cfg.iso_path.clear();
    ConfigMigrationReport optin_report{};
    const bool blocked_no_optin = VjConfigSchemaMigrator::save_migrated_file(
        template_target, clean_template_cfg, &optin_report, {}, false
    );
    VJ_EXPECT(!blocked_no_optin);
    VJ_EXPECT(optin_report.template_guard_blocked);

    // Explicit opt-in with empty iso_path succeeds
    ConfigMigrationReport allow_report{};
    const bool allowed_empty = VjConfigSchemaMigrator::save_migrated_file(
        template_target, clean_template_cfg, &allow_report, {}, true
    );
    VJ_EXPECT(allowed_empty);
    VJ_EXPECT(allow_report.ok);
    const std::string emitted_template = read_entire_file(template_target);
    VJ_EXPECT(emitted_template.find("\"iso_path\": \"\"") != std::string::npos);

    // 6. Full round-trip save to user config preserves iso_path AND unknown keys
    ConfigMigrationReport save_report{};
    const bool saved_user = VjConfigSchemaMigrator::save_migrated_file(
        user_target, v1_res.config, &save_report, v1_res.report.unknown_keys, false
    );
    VJ_EXPECT(saved_user);
    VJ_EXPECT(save_report.ok);
    const ConfigMigrationResult reloaded = VjConfigSchemaMigrator::load_and_migrate_file(user_target);
    VJ_EXPECT(reloaded.report.ok);
    VJ_EXPECT(reloaded.report.source_schema_version == VjConfigSchemaMigrator::kCurrentSchemaVersion);
    VJ_EXPECT(reloaded.config.iso_path == sample_v1_iso);
    VJ_EXPECT(reloaded.report.unknown_keys.size() == 2u);

    // 7. Malformed JSON fails cleanly without throwing
    const ConfigMigrationResult bad_res = VjConfigSchemaMigrator::migrate_json_string("{ broken_json ");
    VJ_EXPECT(!bad_res.report.ok);
    VJ_EXPECT(!bad_res.report.error.empty());

    // Cleanup temporary files (all streams already closed)
    std::filesystem::remove(template_target, ec);
    std::filesystem::remove(user_target, ec);
    std::filesystem::remove(tmp_dir, ec);

    std::cout << "[test_config_schema_migrator] assertions=" << g_assertions
              << " failures=" << g_failures << "\n";
    return (g_failures == 0) ? 0 : 1;
}
