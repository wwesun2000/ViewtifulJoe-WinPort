#include "ngc_config_path.hpp"
#include "vj_launcher_window.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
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

uint16_t read_le16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>(p[0]) | static_cast<uint16_t>(static_cast<uint16_t>(p[1]) << 8u);
}

uint32_t read_le32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

bool validate_bmp24_header_bytes(const std::vector<uint8_t>& buf, uint32_t expect_w, uint32_t expect_h) noexcept {
    if (buf.size() < 54u) return false;
    const uint16_t bf_type = read_le16(buf.data() + 0u);
    const uint32_t bf_size = read_le32(buf.data() + 2u);
    const uint32_t bf_off  = read_le32(buf.data() + 10u);
    const uint32_t bi_size = read_le32(buf.data() + 14u);
    const uint32_t bi_w    = read_le32(buf.data() + 18u);
    const uint32_t bi_h    = read_le32(buf.data() + 22u);
    const uint16_t planes  = read_le16(buf.data() + 26u);
    const uint16_t bpp     = read_le16(buf.data() + 28u);
    const uint32_t comp    = read_le32(buf.data() + 30u);

    const uint32_t row_stride = ((expect_w * 3u + 3u) & ~3u);
    const uint32_t expect_total = 54u + row_stride * expect_h;

    return bf_type == 0x4D42u &&
           bf_off == 54u &&
           bi_size == 40u &&
           bi_w == expect_w &&
           bi_h == expect_h &&
           planes == 1u &&
           bpp == 24u &&
           comp == 0u &&
           bf_size == expect_total;
}

void write_synthetic_gc_header(const std::filesystem::path& path, const char gid[6]) {
    std::vector<uint8_t> hdr(64u, 0u);
    for (size_t i = 0u; i < 6u; ++i) hdr[i] = static_cast<uint8_t>(gid[i]);
    hdr[0x1C] = 0xC2u;
    hdr[0x1D] = 0x33u;
    hdr[0x1E] = 0x9Fu;
    hdr[0x1F] = 0x3Du;
    std::ofstream iso_out(path, std::ios::binary | std::ios::trunc);
    iso_out.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
}

void test_layout_hit_testing() {
    using namespace vj::launcher;
    // Reference SVG action bar and first-row control centers.
    const auto hit_launch = LauncherModel::hit_test(870, 620);
    CHECK(hit_launch.has_value() && *hit_launch == ControlId::LaunchGame);

    const auto hit_vk = LauncherModel::hit_test(249, 203);
    CHECK(hit_vk.has_value() && *hit_vk == ControlId::BackendVulkan);

    const auto hit_iso = LauncherModel::hit_test(944, 203);
    CHECK(hit_iso.has_value() && *hit_iso == ControlId::BrowseIso);

    // Gap outside any control
    const auto hit_miss = LauncherModel::hit_test(10, 10);
    CHECK(!hit_miss.has_value());

    // Exact static 4-state palette verification (DEC-004)
    CHECK(colors_for_state(ControlState::Normal).bg_rgba == palette::kComicPaperCream);
    CHECK(colors_for_state(ControlState::Hover).bg_rgba == palette::kVfxGold);
    CHECK(colors_for_state(ControlState::Focused).bg_rgba == palette::kCelCyan);
    CHECK(colors_for_state(ControlState::Pressed).bg_rgba == palette::kComicInkBlack);
}

void test_keyboard_focus_navigation() {
    using namespace vj::launcher;
    LauncherModel model("build/test_nonexistent_settings.json");
    CHECK(model.focused_control() == ControlId::LaunchGame);

    // Move forward wraps to BackendVulkan (index 0)
    const ControlId next0 = model.move_focus(+1);
    CHECK(next0 == ControlId::BackendVulkan);
    CHECK(model.control_state(ControlId::BackendVulkan) == ControlState::Focused);

    // Move backward wraps back to LaunchGame
    const ControlId prev0 = model.move_focus(-1);
    CHECK(prev0 == ControlId::LaunchGame);

    // Non-focusable badges must be skipped during keyboard navigation
    model.set_focused_control(ControlId::ControllerPreset);
    const ControlId after_preset = model.move_focus(+1);
    CHECK(after_preset == ControlId::GodMode);
}

void test_runtime_config_sync_and_iso_probe() {
    using namespace vj::launcher;
    const std::filesystem::path tmp_cfg = std::filesystem::path("build") / "test_vj_launcher_settings.json";
    const std::filesystem::path tmp_iso = std::filesystem::path("build") / "test_synthetic_gvfj08.iso";
    std::filesystem::create_directories("build");
    std::filesystem::remove(tmp_cfg);

    // Create minimal synthetic 64-byte header (zero copyrighted data)
    write_synthetic_gc_header(tmp_iso, "GVFJ08");

    LauncherModel model(tmp_cfg.string());
    CHECK(model.set_and_probe_iso(tmp_iso.string()));
    CHECK(model.iso_summary().valid);
    CHECK(model.iso_summary().game_id == "GVFJ08");
    CHECK(model.iso_summary().sweet_mode_detected);

    // Mutate settings through UI controls
    CHECK(model.activate_control(ControlId::BackendD3D11) == LauncherCommand::None);
    CHECK(model.config().backend == vj::GraphicsBackend::Direct3D11);

    model.activate_control(ControlId::AspectRatio); // 16:9 -> 21:9
    CHECK(model.config().aspect_ratio == vj::AspectRatioMode::Ultrawide_21_9);

    model.activate_control(ControlId::FrameLock60); // true -> false
    CHECK(!model.config().limit_fps_60);

    model.set_volume_from_logical_x(650 + 115); // ~50%
    CHECK(model.config().audio_volume >= 0.45f && model.config().audio_volume <= 0.55f);

    CHECK(model.activate_control(ControlId::SaveSettings) == LauncherCommand::SaveSettings);

    // Reload into a fresh model and verify bidirectional persistence
    LauncherModel reloaded(tmp_cfg.string());
    CHECK(reloaded.config().backend == vj::GraphicsBackend::Direct3D11);
    CHECK(reloaded.config().aspect_ratio == vj::AspectRatioMode::Ultrawide_21_9);
    CHECK(!reloaded.config().limit_fps_60);
    CHECK(reloaded.iso_summary().game_id == "GVFJ08");
    CHECK(reloaded.iso_summary().sweet_mode_detected);

    // Launch action sets launch_requested without modifying ISO path
    CHECK(reloaded.activate_control(ControlId::LaunchGame) == LauncherCommand::LaunchGame);
    CHECK(reloaded.launch_requested());

    std::filesystem::remove(tmp_cfg);
    std::filesystem::remove(tmp_iso);
}

void test_cheat_toggle_persistence() {
    using namespace vj::launcher;
    const auto path = std::filesystem::path("build") / "test_launcher_cheat_settings.json";
    std::filesystem::remove(path);
    LauncherModel model(path.string());
    constexpr ControlId ids[] = {ControlId::GodMode, ControlId::InfiniteVfx,
                                 ControlId::InfiniteCredits, ControlId::UnlockAll};
    for (const auto selected : ids) {
        model.reset_to_defaults();
        for (const auto id : ids) CHECK(!model.control_checked(id));
        const LayoutRect r = kLauncherControls[static_cast<size_t>(selected)].rect;
        CHECK(model.hit_test(r.x+r.w/2,r.y+r.h/2) == selected);
        model.activate_control(selected);
        CHECK(model.focused_control() == selected);
        CHECK(model.save_to_disk());
        LauncherModel restored(path.string());
        for (const auto id : ids) CHECK(restored.control_checked(id) == (id == selected));
        const auto& cfg = restored.config();
        CHECK(cfg.cheat_god_mode == (selected == ControlId::GodMode));
        CHECK(cfg.cheat_infinite_energy == (selected == ControlId::InfiniteVfx));
        CHECK(cfg.cheat_infinite_credits == (selected == ControlId::InfiniteCredits));
        CHECK(cfg.cheat_unlock_all == (selected == ControlId::UnlockAll));
        restored.activate_control(selected);
        CHECK(!restored.control_checked(selected));
    }
    std::filesystem::remove(path);
}

void test_trilingual_ui_labels_and_values() {
    using namespace vj::launcher;
    LauncherModel model("build/test_nonexistent_trilingual.json");

    // 1. Simplified Chinese (default)
    model.mutable_config().language = vj::GameLanguage::SimplifiedChinese;
    model.mutable_config().aspect_ratio = vj::AspectRatioMode::Widescreen_16_9;
    CHECK(model.format_control_label(ControlId::LaunchGame) == "启动游戏");
    CHECK(model.format_control_value(ControlId::AspectRatio) == "16:9 真宽屏");
    CHECK(model.format_control_value(ControlId::SweetModeBadge) == "甜蜜模式：待机");
    CHECK(model.format_section_header(false) == "显示与图形设置");
    CHECK(model.format_section_header(true) == "镜像、语言与输入");

    model.mutable_config().aspect_ratio = vj::AspectRatioMode::Ultrawide_21_9;
    CHECK(model.format_control_value(ControlId::AspectRatio) == "21:9 超宽");
    model.mutable_config().aspect_ratio = vj::AspectRatioMode::Original_4_3;
    CHECK(model.format_control_value(ControlId::AspectRatio) == "4:3 原比例");

    // 2. Cycle to Japanese via Language control
    CHECK(model.activate_control(ControlId::Language) == LauncherCommand::None);
    CHECK(model.config().language == vj::GameLanguage::Japanese);
    CHECK(model.config().locale_overlay_path == "assets/locales/ja_JP.json");
    CHECK(model.format_control_label(ControlId::LaunchGame) == "ゲーム起動");
    CHECK(model.format_control_value(ControlId::AspectRatio) == "4:3 オリジナル");
    CHECK(model.format_control_value(ControlId::SweetModeBadge) == "スイートモード：待機");
    CHECK(model.format_section_header(false) == "表示・グラフィック設定");
    CHECK(model.format_section_header(true) == "ISO・言語・入力設定");
    CHECK(!model.status_banner_message().empty());

    // 3. Cycle to English via Language control
    CHECK(model.activate_control(ControlId::Language) == LauncherCommand::None);
    CHECK(model.config().language == vj::GameLanguage::English);
    CHECK(model.config().locale_overlay_path == "assets/locales/en_US.json");
    CHECK(model.format_control_label(ControlId::LaunchGame) == "LAUNCH GAME");
    CHECK(model.format_control_label(ControlId::FrameLock60) == "60Hz Lock");
    CHECK(model.format_control_value(ControlId::AspectRatio) == "4:3 Original");
    CHECK(model.format_control_value(ControlId::SweetModeBadge) == "SWEET MODE: STANDBY");
    CHECK(model.format_section_header(false) == "DISPLAY & GRAPHICS");
    CHECK(model.format_section_header(true) == "ISO, LANGUAGE & INPUT");
}

void test_drag_drop_and_keyboard_shortcuts() {
    using namespace vj::launcher;
    const std::filesystem::path tmp_cfg = std::filesystem::path("build") / "test_vj_launcher_shortcuts.json";
    const std::filesystem::path tmp_gcm = std::filesystem::path("build") / "test_drop_gvfj08.gcm";
    const std::filesystem::path tmp_txt = std::filesystem::path("build") / "test_drop_invalid.txt";
    std::filesystem::create_directories("build");
    std::filesystem::remove(tmp_cfg);

    write_synthetic_gc_header(tmp_gcm, "GVFJ08");
    {
        std::ofstream f(tmp_txt, std::ios::trunc);
        f << "not an iso";
    }

    LauncherModel model(tmp_cfg.string());

    // Unsupported extension rejected cleanly
    CHECK(!LauncherModel::is_supported_iso_extension(tmp_txt.string()));
    CHECK(!model.handle_dropped_file(tmp_txt.string()));
    CHECK(!model.iso_summary().valid);
    CHECK(!model.status_banner_message().empty());

    // Valid .gcm drag-and-drop accepted and probed
    CHECK(LauncherModel::is_supported_iso_extension(tmp_gcm.string()));
    CHECK(model.handle_dropped_file(tmp_gcm.string()));
    CHECK(model.iso_summary().valid);
    CHECK(model.iso_summary().game_id == "GVFJ08");
    CHECK(model.iso_summary().region_label == "NTSC-J");
    CHECK(model.iso_summary().sweet_mode_detected);
    CHECK(model.format_control_value(ControlId::SweetModeBadge) == "甜蜜模式：已检测到 (GVFJ08)");

    // Ctrl+S saves configuration to disk
    CHECK(model.handle_shortcut(LauncherShortcut::CtrlS) == LauncherCommand::SaveSettings);
    CHECK(std::filesystem::exists(tmp_cfg));

    // F5 re-probes active ISO (swap header to GVFE08 to verify live refresh)
    write_synthetic_gc_header(tmp_gcm, "GVFE08");
    CHECK(model.handle_shortcut(LauncherShortcut::F5) == LauncherCommand::ReprobeIso);
    CHECK(model.iso_summary().valid);
    CHECK(model.iso_summary().game_id == "GVFE08");
    CHECK(model.iso_summary().region_label == "NTSC-U");
    CHECK(!model.iso_summary().sweet_mode_detected);

    // Esc cancels launch and signals CancelExit
    model.activate_control(ControlId::LaunchGame);
    CHECK(model.launch_requested());
    CHECK(model.handle_shortcut(LauncherShortcut::Escape) == LauncherCommand::CancelExit);
    CHECK(!model.launch_requested());

    std::filesystem::remove(tmp_cfg);
    std::filesystem::remove(tmp_gcm);
    std::filesystem::remove(tmp_txt);
}

void test_config_path_normalization_and_proton_fallback() {
    // Relative path normalization, duplicate slashes, dot segments, and whitespace trimming
    CHECK(ngc::normalize_config_json_path("  ./config//sub/../game_settings.json  ") ==
          "config/game_settings.json");
    CHECK(ngc::normalize_config_json_path("config/./nested//settings.json") ==
          "config/nested/settings.json");

    // Proton Z:/ drive mapping detection and POSIX stripping (constructed without literal drive strings)  // ngc-audit: allow-drive-path
    const std::string proton_upper = std::string("Z") + ":/home/deck/vj/config/game_settings.json";
    const std::string proton_lower = std::string("z") + ":/home/deck//vj/./config/game_settings.json";
    CHECK(ngc::is_proton_z_drive_path(proton_upper));
    CHECK(ngc::is_proton_z_drive_path(proton_lower));
    CHECK(!ngc::is_proton_z_drive_path("config/game_settings.json"));
    CHECK(ngc::strip_proton_z_prefix(proton_upper) == "/home/deck/vj/config/game_settings.json");
    CHECK(ngc::strip_proton_z_prefix(proton_lower) == "/home/deck/vj/config/game_settings.json");

    // Explicit non-default path resolution normalizes path consistently
    const std::string resolved = ngc::resolve_config_path("./build//w48_tmp/../w48_tmp/custom.json");
    CHECK(resolved == "build/w48_tmp/custom.json");

    // Clean default template contract: iso_path must be empty
    const vj::RuntimeConfig clean_defaults{};
    CHECK(ngc::is_clean_template_iso_path(clean_defaults.iso_path));
    CHECK(ngc::is_clean_template_iso_path("   "));
    CHECK(!ngc::is_clean_template_iso_path("game.iso"));
}

void test_corrupted_json_recovery_and_sanitization() {
    const std::filesystem::path bad_json = std::filesystem::path("build") / "test_corrupted_settings.json";
    const std::filesystem::path oob_json = std::filesystem::path("build") / "test_oob_settings.json";
    std::filesystem::create_directories("build");

    // 1. Truncated / malformed JSON must fall back cleanly to valid defaults with empty iso_path
    {
        std::ofstream f(bad_json, std::ios::trunc);
        f << "{ \"backend\": \"corrupted_non_int\", \"render_width\": [broken";
    }
    const vj::RuntimeConfig recovered = vj::RuntimeConfig::load_from_json(bad_json.string());
    CHECK(ngc::is_clean_template_iso_path(recovered.iso_path));
    CHECK(recovered.internal_scale_factor >= vj::RuntimeConfig::kMinEfbScale &&
          recovered.internal_scale_factor <= vj::RuntimeConfig::kMaxEfbScale);
    CHECK(recovered.render_width >= vj::RuntimeConfig::kMinRenderWidth &&
          recovered.render_height >= vj::RuntimeConfig::kMinRenderHeight);
    CHECK(recovered.audio_volume >= 0.0f && recovered.audio_volume <= 1.0f);

    // 2. Out-of-bounds numeric/enum JSON values must be clamped/sanitized automatically
    {
        std::ofstream f(oob_json, std::ios::trunc);
        f << "{\n"
          << "  \"iso_path\": \"\",\n"
          << "  \"backend\": 999,\n"
          << "  \"render_width\": 16,\n"
          << "  \"render_height\": 99999,\n"
          << "  \"internal_scale_factor\": 42,\n"
          << "  \"anisotropic_filtering\": 7,\n"
          << "  \"audio_volume\": -3.5,\n"
          << "  \"brightness\": 9.0\n"
          << "}\n";
    }
    vj::launcher::LauncherModel model(oob_json.string());
    CHECK(ngc::is_clean_template_iso_path(model.config().iso_path));
    CHECK(model.config().internal_scale_factor >= 1u && model.config().internal_scale_factor <= 6u);
    CHECK(model.config().render_width >= vj::RuntimeConfig::kMinRenderWidth);
    CHECK(model.config().render_height <= vj::RuntimeConfig::kMaxRenderHeight);
    CHECK(model.config().audio_volume >= 0.0f && model.config().audio_volume <= 1.0f);
    CHECK(model.config().brightness >= 0.5f && model.config().brightness <= 2.0f);
    CHECK(model.config().anisotropic_filtering == 1u ||
          model.config().anisotropic_filtering == 2u ||
          model.config().anisotropic_filtering == 4u ||
          model.config().anisotropic_filtering == 8u ||
          model.config().anisotropic_filtering == 16u);

    std::filesystem::remove(bad_json);
    std::filesystem::remove(oob_json);
}

void test_dump_launcher_bmp_header_validation() {
    using namespace vj::launcher;
    const vj::RuntimeConfig cfg{};

#ifdef _WIN32
    const std::filesystem::path bmp_path = std::filesystem::path("build") / "test_dump_launcher.bmp";
    std::filesystem::create_directories("build");
    std::filesystem::remove(bmp_path);

    CHECK(dump_static_launcher_bmp(cfg, bmp_path.string(), "build/test_nonexistent_dump.json"));
    CHECK(std::filesystem::exists(bmp_path));

    {
        std::ifstream in(bmp_path, std::ios::binary);
        std::vector<uint8_t> hdr(54u, 0u);
        in.read(reinterpret_cast<char*>(hdr.data()), 54);
        CHECK(in.gcount() == 54);
        CHECK(validate_bmp24_header_bytes(hdr, static_cast<uint32_t>(kCanvasWidth), static_cast<uint32_t>(kCanvasHeight)));
    }
    const auto fsize = std::filesystem::file_size(bmp_path);
    const uint32_t expect_size = 54u + (((static_cast<uint32_t>(kCanvasWidth) * 3u + 3u) & ~3u) *
                                        static_cast<uint32_t>(kCanvasHeight));
    CHECK(fsize == expect_size);
    std::error_code rm_ec;
    std::filesystem::remove(bmp_path, rm_ec);
    CHECK(!rm_ec);
#else
    // On non-Win32 headless hosts, dump_static_launcher_bmp must fail gracefully without crashing.
    CHECK(!dump_static_launcher_bmp(cfg, "build/test_nonwin32_dump.bmp", "build/test_nonexistent_dump.json"));

    // Also validate the exact 54-byte 1040x680 24-bit BMP header layout contract.
    std::vector<uint8_t> synth_hdr(54u, 0u);
    const uint32_t w = static_cast<uint32_t>(kCanvasWidth);
    const uint32_t h = static_cast<uint32_t>(kCanvasHeight);
    const uint32_t total = 54u + (((w * 3u + 3u) & ~3u) * h);
    synth_hdr[0] = 'B';
    synth_hdr[1] = 'M';
    synth_hdr[2] = static_cast<uint8_t>(total & 0xFFu);
    synth_hdr[3] = static_cast<uint8_t>((total >> 8u) & 0xFFu);
    synth_hdr[4] = static_cast<uint8_t>((total >> 16u) & 0xFFu);
    synth_hdr[5] = static_cast<uint8_t>((total >> 24u) & 0xFFu);
    synth_hdr[10] = 54u;
    synth_hdr[14] = 40u;
    synth_hdr[18] = static_cast<uint8_t>(w & 0xFFu);
    synth_hdr[19] = static_cast<uint8_t>((w >> 8u) & 0xFFu);
    synth_hdr[22] = static_cast<uint8_t>(h & 0xFFu);
    synth_hdr[23] = static_cast<uint8_t>((h >> 8u) & 0xFFu);
    synth_hdr[26] = 1u;
    synth_hdr[28] = 24u;
    CHECK(validate_bmp24_header_bytes(synth_hdr, w, h));
    synth_hdr[0] = 'X';
    CHECK(!validate_bmp24_header_bytes(synth_hdr, w, h));
#endif
}

} // namespace

int main() {
    test_cheat_toggle_persistence();
    test_layout_hit_testing();
    test_keyboard_focus_navigation();
    test_runtime_config_sync_and_iso_probe();
    test_trilingual_ui_labels_and_values();
    test_drag_drop_and_keyboard_shortcuts();
    test_config_path_normalization_and_proton_fallback();
    test_corrupted_json_recovery_and_sanitization();
    test_dump_launcher_bmp_header_validation();

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAIL] test_launcher_config: %d failure(s).\n", g_failures);
        return 1;
    }
    std::printf("[PASS] test_launcher_config: all checks passed.\n");
    return 0;
}
