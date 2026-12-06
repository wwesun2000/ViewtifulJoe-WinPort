#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace vj {

// Zero-Motion Static Launcher Settings Model (DEC-004).
// Strictly zero animations, zero timers, zero <windows.h> in header.

enum class VjV8RenderBackend : uint8_t {
    Vulkan13 = 0u,
    D3D11 = 1u
};

enum class VjV8AspectMode : uint8_t {
    Aspect4x3 = 0u,
    Aspect16x9 = 1u,
    Aspect21x9 = 2u
};

enum class VjV8InputPreset : uint8_t {
    GameCubeClassicGamepad = 0u,
    ModernActionGamepad = 1u,
    KeyboardActionWASD = 2u,
    KeyboardArrowClassic = 3u
};

enum class VjV8LocaleCode : uint8_t {
    ZhCN = 0u,
    EnUS = 1u,
    JaJP = 2u
};

struct VjV8LauncherSettings {
    VjV8RenderBackend backend = VjV8RenderBackend::Vulkan13;
    VjV8AspectMode aspect = VjV8AspectMode::Aspect16x9;
    uint32_t resolution_scale = 2u; // 1x..4x
    bool fxaa_enabled = true;
    uint32_t fps_lock = 60u;
    VjV8InputPreset input_preset = VjV8InputPreset::KeyboardActionWASD;
    bool playability_guard_opt_in = false; // Default read-only shadow mode
    VjV8LocaleCode locale = VjV8LocaleCode::ZhCN;
    std::string iso_path; // Rule 1: strictly empty "" by default
};

struct VjV8SettingsValidationResult {
    bool valid = true;
    std::vector<std::string> errors;
};

class VjV8LauncherSettingsModel {
public:
    VjV8LauncherSettingsModel() noexcept = default;

    [[nodiscard]] static VjV8LauncherSettings make_clean_defaults();
    [[nodiscard]] static VjV8SettingsValidationResult validate(const VjV8LauncherSettings& s);

    [[nodiscard]] static const char* backend_to_str(VjV8RenderBackend b) noexcept;
    [[nodiscard]] static const char* aspect_to_str(VjV8AspectMode a) noexcept;
    [[nodiscard]] static const char* preset_to_str(VjV8InputPreset p) noexcept;
    [[nodiscard]] static const char* locale_to_str(VjV8LocaleCode l) noexcept;

    [[nodiscard]] static std::string to_json(const VjV8LauncherSettings& s);
    [[nodiscard]] static bool from_json(const std::string& json_text, VjV8LauncherSettings& out);

    // Safe persistence: always closes stream handles before returning.
    [[nodiscard]] static bool save_to_file(const std::string& file_path, const VjV8LauncherSettings& s);
    [[nodiscard]] static bool load_from_file(const std::string& file_path, VjV8LauncherSettings& out);

private:
    static std::string escape_json(const std::string& raw);
    static bool extract_string_field(const std::string& json, const std::string& key, std::string& out_val);
    static bool extract_uint_field(const std::string& json, const std::string& key, uint32_t& out_val);
    static bool extract_bool_field(const std::string& json, const std::string& key, bool& out_val);
};

} // namespace vj
