#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "decompiled/vj_recomp_cam_gx_pad_sys.hpp"
#include "decompiled/vj_recomp_combat_vfx_bosses.hpp"
#include "decompiled/vj_recomp_core_sys_fibers.hpp"
#include "launcher/vj_w7_win32_launcher_shell.hpp"
#include "ngc_logger.hpp"
#include "vj_config.hpp"
#include "vj_launcher_window.hpp"
#include "vj_mcp_server.hpp"
#include "vj_runtime_host.hpp"
#include "vj_v10_host_cli_binder.hpp"
#include "vj_v9_desktop_playability_controller.hpp"
#include "vj_w7_runtime_live_wiring_hub.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

#ifndef VJ_DESKTOP_AUTO_LAUNCHER
#define VJ_DESKTOP_AUTO_LAUNCHER 1
#endif

namespace {

void print_usage() {
    std::printf(
        "Viewtiful Joe WinPort Runtime (vj_port)\n"
        "Usage:\n"
        "  vj_port [options]\n"
        "Options:\n"
        "  --launcher              Open zero-motion static comic launcher UI\n"
        "  --dump-launcher <path>  Render static launcher UI offscreen to 24-bit BMP and exit\n"
        "  --probe-iso <path>      Probe GameCube ISO header (GameID/Region/Sweet Mode) and exit\n"
        "  --iso <path>            Mount GameCube .iso/.gcm image (or extracted directory)\n"
        "  --headless            Run in headless mode (no GUI window)\n"
        "  --windowed            Keep visible desktop window open even with --mcp-stdio\n"
        "  --mcp-stdio           Run embedded JSON-RPC 2.0 MCP debug server on stdin/stdout\n"
        "  --smoke-test          Run deterministic runtime + PPC + AX + HLE + GFX + MCP smoke test\n"
        "  --frames <N>          Step N frames in headless mode (default 1)\n"
        "  --max-insns <N>       Instruction budget per stepped frame (default 50000)\n"
        "  --dump-frame <path>   Write current framebuffer to 24-bit BMP file\n"
        "  --aspect <mode>       Aspect ratio: 4:3, 16:9, or 21:9\n"
        "  --backend <api>       Graphics backend: vulkan or d3d11\n"
        "  --scale <1..6>        Internal resolution scale factor override\n"
        "  --lang <locale>       Overlay language: zh-CN, ja-JP, or en-US\n"
        "  --log-dir <dir>       Runtime log directory (default logs)\n"
        "  --log-level <level>   trace|debug|info|warn|error|off\n"
        "  --desktop-playable    Enable live desktop interactive playability mode\n"
        "  --input-profile <p>   Input profile name (default|keyboard|gamepad)\n"
        "  --playability-guard   Enable desktop playability safety guardrails\n"
        "  --quick-savestate-dir <dir> Directory for quick savestates\n"
        "  --help                Show this help text\n"
    );
}

ngc::AspectRatioMode parse_aspect_mode(const std::string& s) {
    if (s == "16:9" || s == "wide" || s == "widescreen") return ngc::AspectRatioMode::Widescreen_16_9;
    if (s == "21:9" || s == "ultrawide") return ngc::AspectRatioMode::Ultrawide_21_9;
    return ngc::AspectRatioMode::Original_4_3;
}

std::filesystem::path locate_text_symbols_json() {
    std::error_code ec;
    std::filesystem::path cur = std::filesystem::current_path(ec);
    for (int depth = 0; depth < 5 && !cur.empty(); ++depth) {
        const auto cand = cur / "re_data" / "vj_text_symbols.json";
        if (std::filesystem::exists(cand, ec)) {
            return cand;
        }
        if (!cur.has_parent_path() || cur.parent_path() == cur) break;
        cur = cur.parent_path();
    }
    return {};
}

} // namespace

int main(int argc, char** argv) {
    const auto v10_cli_res = vj::VjV10HostCliBinder::parse(argc, argv);
    if (!v10_cli_res.ok) {
        std::cerr << v10_cli_res.error_message << '\n';
        return 1;
    }
    vj::VjV9ControllerConfig v9_ctrl_cfg{};
    vj::VjV10HostCliBinder::apply_to_v9_controller_config(v10_cli_res.options, v9_ctrl_cfg);
    vj::VjV9DesktopPlayabilityController v9_desktop_controller(v9_ctrl_cfg);
    (void)v9_desktop_controller.is_shadow_mode();

    std::string iso_path;
    std::string probe_iso_path;
    std::string dump_frame_path;
    std::string dump_launcher_path;
    std::string log_dir = "logs";
    std::string log_level_str = "info";
    ngc::AspectRatioMode aspect = ngc::AspectRatioMode::Original_4_3;
    bool aspect_overridden = false;
    vj::GraphicsBackend backend = vj::GraphicsBackend::Vulkan13;
    bool backend_overridden = false;
    uint32_t scale_override = 0u;
    vj::GameLanguage lang_override = vj::GameLanguage::SimplifiedChinese;
    bool lang_overridden = false;
    bool open_launcher     = false;
    bool headless          = false;
    bool force_windowed    = false;
    bool mcp_stdio         = false;
    bool smoke_test        = false;
    uint32_t frames        = 1u;
    uint32_t max_insns     = 50000u;
    bool max_insns_overridden = false;
    bool launched_from_gui = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            print_usage();
            return 0;
        } else if (arg == "--launcher") {
            open_launcher = true;
        } else if (arg == "--dump-launcher" && i + 1 < argc) {
            dump_launcher_path = argv[++i];
        } else if (arg == "--probe-iso" && i + 1 < argc) {
            probe_iso_path = argv[++i];
        } else if (arg == "--iso" && i + 1 < argc) {
            iso_path = argv[++i];
        } else if (arg == "--headless") {
            headless = true;
        } else if (arg == "--windowed") {
            force_windowed = true;
            headless = false;
        } else if (arg == "--mcp-stdio") {
            mcp_stdio = true;
            if (!force_windowed) {
                headless = true;
            }
        } else if (arg == "--smoke-test") {
            smoke_test = true;
            headless = true;
        } else if (arg == "--frames" && i + 1 < argc) {
            frames = static_cast<uint32_t>(std::max(1, std::atoi(argv[++i])));
        } else if (arg == "--max-insns" && i + 1 < argc) {
            max_insns = static_cast<uint32_t>(std::max(1, std::atoi(argv[++i])));
            max_insns_overridden = true;
        } else if (arg == "--dump-frame" && i + 1 < argc) {
            dump_frame_path = argv[++i];
        } else if (arg == "--aspect" && i + 1 < argc) {
            aspect = parse_aspect_mode(argv[++i]);
            aspect_overridden = true;
        } else if (arg == "--backend" && i + 1 < argc) {
            const std::string b = argv[++i];
            if (b == "d3d11" || b == "dx11" || b == "Direct3D11") {
                backend = vj::GraphicsBackend::Direct3D11;
            } else {
                backend = vj::GraphicsBackend::Vulkan13;
            }
            backend_overridden = true;
        } else if (arg == "--scale" && i + 1 < argc) {
            scale_override = static_cast<uint32_t>(std::clamp(std::atoi(argv[++i]), 1, 6));
        } else if (arg == "--lang" && i + 1 < argc) {
            const std::string l = argv[++i];
            if (l == "ja" || l == "ja-JP" || l == "jp") {
                lang_override = vj::GameLanguage::Japanese;
            } else if (l == "en" || l == "en-US") {
                lang_override = vj::GameLanguage::English;
            } else {
                lang_override = vj::GameLanguage::SimplifiedChinese;
            }
            lang_overridden = true;
        } else if (arg == "--log-dir" && i + 1 < argc) {
            log_dir = argv[++i];
        } else if (arg == "--log-level" && i + 1 < argc) {
            log_level_str = argv[++i];
        } else if (arg == "--desktop-playable" || arg == "--playability-guard") {
            // Parsed by VjV10HostCliBinder above
        } else if ((arg == "--input-profile" || arg == "--quick-savestate-dir") && i + 1 < argc) {
            ++i; // Parsed by VjV10HostCliBinder above
        } else {
            std::fprintf(stderr, "Unknown argument: %s\n", arg.c_str());
            return 2;
        }
    }

    vj::RuntimeConfig runtime_cfg = vj::RuntimeConfig::load_from_json(
        vj::RuntimeConfig::resolve_config_path("config/game_settings.json"));
    if (!iso_path.empty()) {
        runtime_cfg.iso_path = iso_path;
    }
    if (aspect_overridden) {
        runtime_cfg.aspect_ratio = aspect;
    }
    if (backend_overridden) {
        runtime_cfg.backend = backend;
    }
    if (scale_override != 0u) {
        runtime_cfg.internal_scale_factor = scale_override;
    }
    if (lang_overridden) {
        runtime_cfg.language = lang_override;
        runtime_cfg.enable_hd_chinese_font = (lang_override != vj::GameLanguage::Japanese);
    }

    if (!probe_iso_path.empty()) {
        vj::launcher::VjW7Win32LauncherShell shell;
        const auto probe = shell.probe_iso_file(probe_iso_path);
        std::printf(
            "{\"valid\":%s,\"game_id\":\"%s\",\"region\":\"%s\",\"title\":\"%s\",\"sweet_mode_unlocked\":%s,\"recommended_locale\":\"%s\"}\n",
            probe.valid ? "true" : "false",
            probe.game_id.c_str(),
            probe.region.c_str(),
            probe.disc_title.c_str(),
            probe.sweet_mode_unlocked ? "true" : "false",
            probe.recommended_locale.c_str());
        return probe.valid ? 0 : 1;
    }

#if VJ_DESKTOP_AUTO_LAUNCHER
    if (argc == 1 && !runtime_cfg.skip_launcher_gui) open_launcher = true;
#endif
    if ((open_launcher || !dump_launcher_path.empty()) && runtime_cfg.iso_path.empty())
        runtime_cfg.iso_path = vj::runtime::IsoStreamReader::auto_detect_iso_in_dir(".");

    if (!dump_launcher_path.empty()) {
        const bool ok = vj::launcher::dump_static_launcher_bmp(runtime_cfg, dump_launcher_path, "config/game_settings.json");
        std::printf("{\"ok\":%s,\"launcher_dump\":\"%s\"}\n", ok ? "true" : "false", dump_launcher_path.c_str());
        return ok ? 0 : 1;
    }


    if (open_launcher && !headless) {
        bool launch_requested = false;
        vj::launcher::run_static_launcher(runtime_cfg, launch_requested, "config/game_settings.json");
        if (!launch_requested) {
            return 0;
        }
        launched_from_gui = true;
        iso_path = runtime_cfg.iso_path;
        aspect   = runtime_cfg.aspect_ratio;
    } else if (!aspect_overridden && argc == 1) {
        aspect = runtime_cfg.aspect_ratio;
    }

    ngc::LogConfig lc{};
    lc.log_dir       = log_dir;
    lc.base_name     = "vj_runtime";
    lc.min_level     = ngc::Logger::parse_level(log_level_str, ngc::LogLevel::Info);
    lc.mirror_stderr = false;
    ngc::global_logger().init(lc);

    vj::runtime::VjRuntimeHost host;
    host.set_headless(headless);
    host.set_gfx_config(runtime_cfg);
    host.configure_input_from_config(runtime_cfg);
    host.set_aspect_mode(aspect_overridden || open_launcher ? aspect : runtime_cfg.aspect_ratio);
    if (backend_overridden) {
        host.set_backend(backend);
    }

    // Wire Wave 7 live runtime coordinator & verified DOL .text static-recompilation dispatch catalog
    vj::runtime::VjW7RuntimeLiveWiringHub live_wiring_hub;
    {
        vj::runtime::W7RuntimeWiringConfig wcfg{};
        wcfg.iso_path = iso_path;
        wcfg.headless = headless;
        wcfg.allow_synthetic_mem1_fallback = true;
        std::string wiring_err;
        (void)live_wiring_hub.attach_and_boot(wcfg, wiring_err);
    }
    vj::runtime::W7RuntimeExternalHooks shadow_hooks{};
    shadow_hooks.on_read_mem1_u32_be = [&host](uint32_t va, uint32_t& out_val) -> bool {
        if (!host.iso().is_open()) return false;
        std::string err;
        return host.mcp_read_be_u32(va, out_val, err);
    };
    live_wiring_hub.set_external_hooks(std::move(shadow_hooks));
    host.attach_live_wiring_hub(&live_wiring_hub);
    vj::decompiled::DecompDispatchRegistry recomp_dispatch(
        vj::decompiled::recomp_core_addrs::kTextStart,
        vj::decompiled::recomp_core_addrs::kTextEnd);
    const std::filesystem::path symbols_path = locate_text_symbols_json();
    const auto recomp_core = vj::decompiled::register_recomp_core_sys_fibers(recomp_dispatch, symbols_path);
    const auto recomp_cam  = vj::decompiled::register_recomp_cam_gx_pad_sys(recomp_dispatch, symbols_path);
    const auto recomp_cmbt = vj::decompiled::register_recomp_combat_vfx_bosses(recomp_dispatch, symbols_path);
    ngc::global_logger().logf(
        ngc::LogLevel::Info,
        "RECOMP_W7",
        "Registered Wave 7 verified DOL .text handlers: core=%zu cam_gx_pad=%zu combat_vfx=%zu rejected_non_entry=%zu",
        recomp_core.handlers_registered,
        recomp_cam.handlers_registered,
        recomp_cmbt.handlers_registered,
        static_cast<size_t>(recomp_core.rejected_non_entry + recomp_cam.rejected_non_entry + recomp_cmbt.rejected_non_entry));

    if (smoke_test) {
        std::string report;
        const bool ok = host.run_self_smoke_test(iso_path, report);
        std::printf("%s\n", report.c_str());
        if (ok && !dump_frame_path.empty()) {
            vj::mcp::FramebufferInfo fb{};
            std::string err;
            if (!host.mcp_save_screenshot_bmp(dump_frame_path, fb, err)) {
                std::fprintf(stderr, "Screenshot failed: %s\n", err.c_str());
                ngc::global_logger().shutdown();
                return 1;
            }
        }
        ngc::global_logger().shutdown();
        return ok ? 0 : 1;
    }

    if (mcp_stdio) {
        if (!iso_path.empty()) {
            std::string msg;
            host.mcp_boot(iso_path, msg);
        }
        vj::mcp::McpStdioServer server(host);
        const int rc = server.run_stdio(std::cin, std::cout);
        ngc::global_logger().shutdown();
        return rc;
    }

    if (!headless && (launched_from_gui || !iso_path.empty() || v10_cli_res.options.desktop_playable)) {
        const uint32_t desktop_insns = max_insns_overridden ? max_insns : 2000000u;
        const int rc = host.run_desktop_interactive_loop(iso_path, desktop_insns);
        ngc::global_logger().shutdown();
        return rc;
    }

    if (headless || !iso_path.empty()) {
        std::string boot_msg;
        if (!host.mcp_boot(iso_path, boot_msg)) {
            std::fprintf(stderr, "Boot failed: %s\n", boot_msg.c_str());
            ngc::global_logger().shutdown();
            return 1;
        }
        std::string summary;
        host.mcp_step_frames(frames, max_insns, summary);
        const auto fb = host.mcp_framebuffer_info();
        const auto& rp = host.region_profile();
        std::printf(
            "{\"ok\":true,\"boot\":\"%s\",\"region\":\"%.*s\",\"safe_mode\":%s,\"step\":\"%s\",\"fb_width\":%u,\"fb_height\":%u,\"fb_hash\":\"0x%016llX\",\"gfx\":\"%s\"}\n",
            boot_msg.c_str(),
            static_cast<int>(rp.canonical_game_id.size()),
            rp.canonical_game_id.data(),
            rp.allow_static_text_hooks ? "false" : "true",
            summary.c_str(),
            fb.width,
            fb.height,
            static_cast<unsigned long long>(fb.hash_fnv1a),
            host.active_gfx_backend_name().c_str());

        if (!dump_frame_path.empty()) {
            vj::mcp::FramebufferInfo out_fb{};
            std::string err;
            if (!host.mcp_save_screenshot_bmp(dump_frame_path, out_fb, err)) {
                std::fprintf(stderr, "Failed to write BMP: %s\n", err.c_str());
                ngc::global_logger().shutdown();
                return 1;
            }
        }
        ngc::global_logger().shutdown();
        return 0;
    }

    print_usage();
    ngc::global_logger().shutdown();
    return 0;
}
