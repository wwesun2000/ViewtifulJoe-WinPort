#include "../../src/runtime/vj_v10_host_cli_binder.hpp"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {

enum class MockV9SessionMode : uint8_t {
    ReadOnlyShadow = 0u,
    DesktopPlayableOptIn = 1u
};

struct MockV9ControllerConfig {
    MockV9SessionMode mode = MockV9SessionMode::ReadOnlyShadow;
    bool vulkan_backend = true;
    std::string aspect = "16:9";
    std::string locale = "zh-CN";
};

void test_default_read_only_shadow_mode() {
    const char* argv[] = {"vj_port"};
    const auto res = vj::VjV10HostCliBinder::parse(1, argv);
    assert(res.ok);
    assert(res.options.shadow_mode);
    assert(!res.options.desktop_playable);
    assert(!res.options.playability_guard);
    assert(res.options.input_profile == "default");
    assert(res.options.quick_savestate_dir.empty());
    assert(res.options.aspect == vj::VjV10AspectPreset::Ratio16x9);
    assert(res.options.backend == vj::VjV10BackendKind::Vulkan);
    assert(res.options.lang == vj::VjV10LocaleCode::ZhCN);
}

void test_full_opt_in_cli_flags_and_v9_binding() {
    const char* argv[] = {
        "vj_port",
        "--desktop-playable",
        "--playability-guard",
        "--input-profile", "xinput_pro",
        "--quick-savestate-dir", "saves/quick",
        "--aspect", "21:9",
        "--backend", "d3d11",
        "--lang", "ja-JP",
        "--mcp-stdio"
    };
    const auto res = vj::VjV10HostCliBinder::parse(static_cast<int>(std::size(argv)), argv);
    assert(res.ok);
    assert(!res.options.shadow_mode);
    assert(res.options.desktop_playable);
    assert(res.options.playability_guard);
    assert(res.options.input_profile == "xinput_pro");
    assert(res.options.quick_savestate_dir == "saves/quick");
    assert(res.options.aspect == vj::VjV10AspectPreset::Ratio21x9);
    assert(res.options.backend == vj::VjV10BackendKind::D3D11);
    assert(res.options.lang == vj::VjV10LocaleCode::JaJP);
    assert(res.options.passthrough_args.size() == 1u);
    assert(res.options.passthrough_args[0] == "--mcp-stdio");

    MockV9ControllerConfig v9_cfg{};
    vj::VjV10HostCliBinder::apply_to_v9_controller_config(res.options, v9_cfg);
    assert(v9_cfg.mode == MockV9SessionMode::DesktopPlayableOptIn);
    assert(!v9_cfg.vulkan_backend);
    assert(v9_cfg.aspect == "21:9");
    assert(v9_cfg.locale == "ja-JP");

    const auto v9_argv = vj::VjV10HostCliBinder::build_v9_controller_argv(res.options);
    assert(v9_argv.size() == 8u);
    assert(v9_argv[1] == "--desktop-playable");
}

void test_inline_equals_syntax() {
    const char* argv[] = {
        "vj_port",
        "--aspect=4:3",
        "--backend=vulkan",
        "--lang=en-US",
        "--input-profile=keyboard"
    };
    const auto res = vj::VjV10HostCliBinder::parse(5, argv);
    assert(res.ok);
    assert(res.options.shadow_mode);
    assert(res.options.aspect == vj::VjV10AspectPreset::Ratio4x3);
    assert(res.options.backend == vj::VjV10BackendKind::Vulkan);
    assert(res.options.lang == vj::VjV10LocaleCode::EnUS);
    assert(res.options.input_profile == "keyboard");
}

void test_invalid_values_fail_cleanly() {
    const char* bad_aspect[] = {"vj_port", "--aspect", "32:9"};
    assert(!vj::VjV10HostCliBinder::parse(3, bad_aspect).ok);

    const char* bad_backend[] = {"vj_port", "--backend", "opengl"};
    assert(!vj::VjV10HostCliBinder::parse(3, bad_backend).ok);

    const char* bad_lang[] = {"vj_port", "--lang", "fr-FR"};
    assert(!vj::VjV10HostCliBinder::parse(3, bad_lang).ok);

    const char* missing_val[] = {"vj_port", "--quick-savestate-dir"};
    assert(!vj::VjV10HostCliBinder::parse(2, missing_val).ok);
}

} // namespace

int main() {
    test_default_read_only_shadow_mode();
    test_full_opt_in_cli_flags_and_v9_binding();
    test_inline_equals_syntax();
    test_invalid_values_fail_cleanly();
    std::cout << "[PASS] test_v10_host_cli_binder (all 4 test suites passed)\n";
    return 0;
}
