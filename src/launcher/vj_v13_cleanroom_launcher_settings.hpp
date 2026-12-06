#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ngc {

// Clean-room, game-agnostic static launcher settings model.
// Strictly static (zero animations, zero timers, zero platform headers).
// Defaults: backend = Vulkan13, iso_path = "" (empty by Rule 1).
// Supported game IDs are injected at runtime (zero hardcoded title IDs).

enum class NgcRenderBackend : uint8_t {
    Vulkan13 = 0u,
    Direct3D11Frozen = 1u
};

enum class NgcAspectMode : uint8_t {
    Aspect4x3 = 0u,
    Aspect16x9 = 1u,
    Aspect21x9 = 2u
};

enum class NgcInputPreset : uint8_t {
    ClassicGamepad = 0u,
    ModernGamepad = 1u,
    KeyboardWASD = 2u,
    KeyboardArrows = 3u
};

enum class NgcLocaleCode : uint8_t {
    ZhCN = 0u,
    EnUS = 1u,
    JaJP = 2u
};

struct NgcLauncherSettingsData {
    NgcRenderBackend backend = NgcRenderBackend::Vulkan13;
    NgcAspectMode aspect = NgcAspectMode::Aspect16x9;
    uint32_t resolution_scale = 2u;  // 1x..4x
    bool fxaa_enabled = true;
    uint32_t fps_lock = 60u;
    NgcInputPreset input_preset = NgcInputPreset::KeyboardWASD;
    bool playability_guard_opt_in = false;
    NgcLocaleCode locale = NgcLocaleCode::EnUS;
    std::string iso_path;          // Rule 1: strictly empty "" by default
    std::string selected_game_id;  // Runtime-selected from injected supported_game_ids
};

struct NgcSettingsValidationResult {
    bool valid = true;
    std::vector<std::string> errors;
};

class NgcCleanroomLauncherSettings {
public:
    explicit NgcCleanroomLauncherSettings(std::vector<std::string> supported_game_ids = {});

    [[nodiscard]] static NgcLauncherSettingsData make_clean_defaults();

    [[nodiscard]] const std::vector<std::string>& supported_game_ids() const noexcept {
        return supported_game_ids_;
    }

    [[nodiscard]] bool is_supported_game_id(const std::string& game_id) const noexcept;
    [[nodiscard]] NgcSettingsValidationResult validate(const NgcLauncherSettingsData& s) const;

    [[nodiscard]] static const char* backend_to_str(NgcRenderBackend b) noexcept;
    [[nodiscard]] static const char* aspect_to_str(NgcAspectMode a) noexcept;
    [[nodiscard]] static const char* preset_to_str(NgcInputPreset p) noexcept;
    [[nodiscard]] static const char* locale_to_str(NgcLocaleCode l) noexcept;

    [[nodiscard]] static std::string to_json(const NgcLauncherSettingsData& s);
    [[nodiscard]] static bool from_json(const std::string& json_text, NgcLauncherSettingsData& out);

    [[nodiscard]] static bool save_to_file(const std::string& file_path, const NgcLauncherSettingsData& s);
    [[nodiscard]] static bool load_from_file(const std::string& file_path, NgcLauncherSettingsData& out);

private:
    static std::string escape_json(const std::string& raw);
    std::vector<std::string> supported_game_ids_;
};

}  // namespace ngc
