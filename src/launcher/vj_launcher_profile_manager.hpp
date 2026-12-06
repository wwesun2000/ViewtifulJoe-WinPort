#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher Profile Manager (DEC-004)
// Manages per-GameID (GVFJ08 / GVFE08 / GVFP08) static configuration presets,
// VjLauncherSubpanelsBridge conflict-free validation, sanitized template export
// (always keeping iso_path empty ""), and JSON persistence.
// Strictly ZERO timers, ZERO animations, ZERO Win32 header dependency.
// ============================================================================

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "gfx/vj_config.hpp"
#include "vj_launcher_subpanels_bridge.hpp"
#include "vj_launcher_window.hpp"

namespace vj::launcher {

struct LauncherProfile {
    std::string         game_id             = "GVFJ08";
    std::string         region_label        = "NTSC-J (Revival / Sweet Mode)";
    bool                sweet_mode_default  = true;
    LauncherSubpanelTab preferred_tab       = LauncherSubpanelTab::General;
    vj::RuntimeConfig   config{};
};

struct ProfileValidationResult {
    bool                     ok = false;
    std::vector<std::string> errors{};
};

struct ProfileExportResult {
    bool        ok = false;
    std::string error{};
    std::string json{};
};

class VjLauncherProfileManager {
public:
    VjLauncherProfileManager();
    ~VjLauncherProfileManager() = default;

    VjLauncherProfileManager(const VjLauncherProfileManager&) = delete;
    VjLauncherProfileManager& operator=(const VjLauncherProfileManager&) = delete;

    // Resets all stored profiles back to built-in per-GameID static defaults.
    void reset_to_builtin_presets();

    // Validates known 6-char GameIDs (GVFJ08, GVFE08, GVFP08).
    [[nodiscard]] static bool is_supported_game_id(std::string_view game_id) noexcept;

    // Returns a clean built-in static preset for GVFJ08 / GVFE08 / GVFP08 (iso_path always "").
    [[nodiscard]] static LauncherProfile make_default_preset(std::string_view game_id);

    // Profile registry management
    [[nodiscard]] bool has_profile(std::string_view game_id) const;
    [[nodiscard]] const LauncherProfile* find_profile(std::string_view game_id) const noexcept;
    [[nodiscard]] LauncherProfile get_or_default_profile(std::string_view game_id) const;
    [[nodiscard]] ProfileValidationResult upsert_profile(const LauncherProfile& profile);

    // Validates a RuntimeConfig + optional VjLauncherSubpanelsBridge for input binding conflicts.
    [[nodiscard]] static ProfileValidationResult validate_profile(
        const LauncherProfile& profile,
        const VjLauncherSubpanelsBridge* subpanels = nullptr
    );

    // Exports a profile to deterministic JSON; when as_template=true, always forces iso_path="".
    [[nodiscard]] ProfileExportResult export_profile_json(
        std::string_view game_id,
        bool as_template = true,
        const VjLauncherSubpanelsBridge* subpanels = nullptr
    ) const;

    // Parses a single profile JSON string into out_profile.
    [[nodiscard]] static bool parse_profile_json(
        std::string_view json_text,
        LauncherProfile& out_profile,
        std::string& out_err
    );

    // Disk persistence with strict inner-scope stream closure before file operations.
    [[nodiscard]] bool save_profile_file(
        std::string_view game_id,
        const std::filesystem::path& file_path,
        bool as_template,
        std::string& out_err,
        const VjLauncherSubpanelsBridge* subpanels = nullptr
    ) const;

    [[nodiscard]] bool load_profile_file(
        const std::filesystem::path& file_path,
        LauncherProfile& out_profile,
        std::string& out_err
    );

    [[nodiscard]] std::vector<std::string> list_profile_game_ids() const;

private:
    static std::string normalize_game_id(std::string_view raw);
    static std::string json_escape(std::string_view raw);
    static bool extract_raw_field(std::string_view json, std::string_view key, std::string& out_raw);
    static bool extract_string_field(std::string_view json, std::string_view key, std::string& out_str);
    static bool extract_i32_field(std::string_view json, std::string_view key, int32_t& out_val);
    static bool extract_u32_field(std::string_view json, std::string_view key, uint32_t& out_val);
    static bool extract_bool_field(std::string_view json, std::string_view key, bool& out_val);

    std::unordered_map<std::string, LauncherProfile> profiles_{};
};

} // namespace vj::launcher
