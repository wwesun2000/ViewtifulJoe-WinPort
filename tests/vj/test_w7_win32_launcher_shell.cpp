#include "launcher/vj_w7_win32_launcher_shell.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

std::vector<uint8_t> make_synthetic_gc_header(const std::string& gid, const std::string& title, bool valid_magic = true) {
    std::vector<uint8_t> buf(0x100u, 0u);
    for (size_t i = 0u; i < gid.size() && i < 6u; ++i) {
        buf[i] = static_cast<uint8_t>(gid[i]);
    }
    if (valid_magic) {
        buf[0x1Cu] = 0xC2u;
        buf[0x1Du] = 0x33u;
        buf[0x1Eu] = 0x9Fu;
        buf[0x1Fu] = 0x3Du;
    }
    for (size_t i = 0u; i < title.size() && (0x20u + i) < 0x60u; ++i) {
        buf[0x20u + i] = static_cast<uint8_t>(title[i]);
    }
    return buf;
}

} // namespace

int main() {
    using namespace vj::launcher;

    VjW7Win32LauncherShell shell;

    // 1. Clean default state & DEC-004 static compliance
    VJ_CHECK(shell.settings().iso_path.empty());
    VJ_CHECK(shell.settings().backend == W7LauncherBackend::Vulkan13);
    VJ_CHECK(shell.settings().aspect == W7LauncherAspect::Ratio16x9);
    VJ_CHECK(shell.settings().internal_scale == 2u);
    VJ_CHECK(shell.settings().anti_aliasing == W7LauncherAA::Fxaa);
    VJ_CHECK(shell.settings().fps_cap == 60u);
    VJ_CHECK(shell.settings().comic_subtitle_overlay);
    const auto audit = shell.audit_static_compliance();
    VJ_CHECK(audit.zero_motion_only && audit.opaque_panels_only && audit.pure_cpp_header && audit.clean_template_iso);

    // 2. ISO header probe across all 3 regions (GVFJ08 / GVFE08 / GVFP08) + invalid cases
    const auto hdr_jp = make_synthetic_gc_header("GVFJ08", "Viewtiful Joe Revival");
    const auto p_jp = shell.probe_iso_header_bytes(hdr_jp);
    VJ_CHECK(p_jp.valid);
    VJ_CHECK(p_jp.game_id == "GVFJ08");
    VJ_CHECK(p_jp.region == "NTSC-J");
    VJ_CHECK(p_jp.sweet_mode_unlocked);
    VJ_CHECK(p_jp.disc_title == "Viewtiful Joe Revival");
    VJ_CHECK(p_jp.recommended_locale == "zh_CN");

    const auto hdr_us = make_synthetic_gc_header("GVFE08", "Viewtiful Joe");
    const auto p_us = shell.probe_iso_header_bytes(hdr_us);
    VJ_CHECK(p_us.valid);
    VJ_CHECK(p_us.game_id == "GVFE08");
    VJ_CHECK(p_us.region == "NTSC-U");
    VJ_CHECK(!p_us.sweet_mode_unlocked);
    VJ_CHECK(p_us.recommended_locale == "en_US");

    const auto hdr_pal = make_synthetic_gc_header("GVFP08", "Viewtiful Joe PAL");
    const auto p_pal = shell.probe_iso_header_bytes(hdr_pal);
    VJ_CHECK(p_pal.valid);
    VJ_CHECK(p_pal.game_id == "GVFP08");
    VJ_CHECK(p_pal.region == "PAL");
    VJ_CHECK(!p_pal.sweet_mode_unlocked);

    const auto hdr_bad_magic = make_synthetic_gc_header("GVFJ08", "Bad Magic", false);
    VJ_CHECK(!shell.probe_iso_header_bytes(hdr_bad_magic).valid);

    const auto hdr_bad_gid = make_synthetic_gc_header("GALE01", "Other Game", true);
    VJ_CHECK(!shell.probe_iso_header_bytes(hdr_bad_gid).valid);

    // 3. Real-file ISO probe using temp file (strict .close() before std::filesystem::remove)
    const auto tmp_dir = std::filesystem::temp_directory_path() / "vj_w7_launcher_shell_test";
    std::filesystem::create_directories(tmp_dir);
    const auto tmp_iso = tmp_dir / "synthetic_gvfj08.bin";
    {
        std::ofstream ofs(tmp_iso, std::ios::binary | std::ios::trunc);
        ofs.write(reinterpret_cast<const char*>(hdr_jp.data()), static_cast<std::streamsize>(hdr_jp.size()));
        ofs.close();
    }
    const auto p_file = shell.probe_iso_file(tmp_iso);
    VJ_CHECK(p_file.valid && p_file.game_id == "GVFJ08" && p_file.sweet_mode_unlocked);
    VJ_CHECK(!shell.settings().iso_path.empty());

    // 4. Headless static paint-command layout validation (all opaque, crisp static commands)
    const auto cmds = shell.build_static_paint_commands(960u, 600u);
    VJ_CHECK(cmds.size() == 11u);
    bool saw_badge = false;
    bool saw_label = false;
    for (const auto& c : cmds) {
        VJ_CHECK((c.rgba8 & 0xFFu) == 0xFFu); // Strictly opaque 0xFF alpha
        if (c.op == W7StaticPaintOp::DrawRegionBadge) {
            saw_badge = true;
            VJ_CHECK(c.text.find("GVFJ08") != std::string::npos);
            VJ_CHECK(c.text.find("SWEET") != std::string::npos);
        }
        if (c.op == W7StaticPaintOp::DrawStaticLabel && c.text.find("GFX:") != std::string::npos) {
            saw_label = true;
        }
    }
    VJ_CHECK(saw_badge && saw_label);

    // 5. Settings mutators, clamping, clean template guard & JSON file round-trip
    shell.set_backend(W7LauncherBackend::Direct3D11);
    shell.set_aspect(W7LauncherAspect::Ratio21x9);
    shell.set_internal_scale(9u); // Clamps to 6
    shell.set_anti_aliasing(W7LauncherAA::Msaa);
    shell.set_fps_cap(120u);
    shell.set_comic_subtitle_overlay(false);
    shell.set_ui_locale(W7LauncherLocale::JaJp);
    VJ_CHECK(shell.settings().internal_scale == 6u);
    VJ_CHECK(shell.settings().fps_cap == 120u);

    // Clean template serialization MUST force iso_path == ""
    const std::string tmpl_json = shell.serialize_settings_json(true);
    VJ_CHECK(tmpl_json.find("\"iso_path\": \"\"") != std::string::npos);

    const auto tmp_cfg = tmp_dir / "game_settings.json";
    std::string io_err;
    VJ_CHECK(shell.save_settings_json(tmp_cfg, false, io_err));
    VJ_CHECK(io_err.empty());

    VjW7Win32LauncherShell reloaded;
    VJ_CHECK(reloaded.load_settings_json(tmp_cfg, io_err));
    VJ_CHECK(io_err.empty());
    VJ_CHECK(reloaded.settings().backend == W7LauncherBackend::Direct3D11);
    VJ_CHECK(reloaded.settings().aspect == W7LauncherAspect::Ratio21x9);
    VJ_CHECK(reloaded.settings().internal_scale == 6u);
    VJ_CHECK(reloaded.settings().anti_aliasing == W7LauncherAA::Msaa);
    VJ_CHECK(reloaded.settings().fps_cap == 120u);
    VJ_CHECK(!reloaded.settings().comic_subtitle_overlay);
    VJ_CHECK(reloaded.settings().ui_locale == W7LauncherLocale::JaJp);

    // Malformed JSON rejection
    VJ_CHECK(!reloaded.parse_settings_json("not_json", io_err));
    VJ_CHECK(!io_err.empty());

    // Cleanup temp files cleanly (all streams already closed)
    std::error_code ec;
    std::filesystem::remove(tmp_iso, ec);
    std::filesystem::remove(tmp_cfg, ec);
    std::filesystem::remove(tmp_dir, ec);

    std::cout << "[test_w7_win32_launcher_shell] passed=" << g_pass
              << " failed=" << g_fail << "\n";
    return (g_fail == 0 && g_pass >= 40) ? 0 : 1;
}
