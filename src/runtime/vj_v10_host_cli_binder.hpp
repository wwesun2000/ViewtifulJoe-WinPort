#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj {

// Production Host CLI & Desktop Playability Binder (VjV10).
// Strictly defaults to Read-Only Shadow Mode unless --desktop-playable is explicitly passed.
// Header-clean: no Win32 platform includes; zero animations/timers (DEC-004).

enum class VjV10BackendKind : uint8_t {
    Vulkan = 0u,
    D3D11 = 1u
};

enum class VjV10AspectPreset : uint8_t {
    Ratio4x3 = 0u,
    Ratio16x9 = 1u,
    Ratio21x9 = 2u
};

enum class VjV10LocaleCode : uint8_t {
    ZhCN = 0u,
    EnUS = 1u,
    JaJP = 2u
};

struct VjV10HostCliOptions {
    bool shadow_mode = true;
    bool desktop_playable = false;
    bool playability_guard = false;
    std::string input_profile = "default";
    std::string quick_savestate_dir;
    VjV10AspectPreset aspect = VjV10AspectPreset::Ratio16x9;
    VjV10BackendKind backend = VjV10BackendKind::Vulkan;
    VjV10LocaleCode lang = VjV10LocaleCode::ZhCN;
    std::vector<std::string> passthrough_args;
};

struct VjV10CliParseResult {
    bool ok = true;
    VjV10HostCliOptions options{};
    std::string error_message;
};

class VjV10HostCliBinder {
public:
    [[nodiscard]] static VjV10CliParseResult parse(int argc, const char* const* argv);

    [[nodiscard]] static std::string aspect_to_string(VjV10AspectPreset aspect);
    [[nodiscard]] static std::string backend_to_string(VjV10BackendKind backend);
    [[nodiscard]] static std::string locale_to_string(VjV10LocaleCode lang);

    // Builds canonical CLI argument vector suitable for VjV9DesktopPlayabilityController::parse_cli_flags.
    [[nodiscard]] static std::vector<std::string> build_v9_controller_argv(const VjV10HostCliOptions& options);

    // Zero-dependency template binder directly populating VjV9ControllerConfig fields.
    template <typename V9ConfigT>
    static void apply_to_v9_controller_config(const VjV10HostCliOptions& options, V9ConfigT& out_cfg) {
        using ModeT = decltype(out_cfg.mode);
        out_cfg.mode = options.desktop_playable
            ? static_cast<ModeT>(1u)
            : static_cast<ModeT>(0u);
        out_cfg.vulkan_backend = (options.backend == VjV10BackendKind::Vulkan);
        out_cfg.aspect = aspect_to_string(options.aspect);
        out_cfg.locale = locale_to_string(options.lang);
    }
};

} // namespace vj
