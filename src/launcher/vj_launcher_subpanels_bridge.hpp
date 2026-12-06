#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Purely Static Launcher Subpanels Bridge (DEC-004)
// Manages Active Tab (General / InputRemap / CheatsAndUnlocks), Keyboard Focus
// Navigation, Input Conflict Validation, and RuntimeConfig / JSON Persistence.
// Strictly ZERO timers, ZERO animations, ZERO <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "vj_cheat_and_unlock_panel.hpp"
#include "vj_controller_remap_model.hpp"
#include "vj_launcher_window.hpp"

namespace vj::launcher {

enum class LauncherSubpanelTab : uint8_t {
    General          = 0u,
    InputRemap       = 1u,
    CheatsAndUnlocks = 2u
};

struct SubpanelSyncResult {
    bool                      ok                  = false;
    bool                      has_input_conflicts = false;
    std::vector<BindConflict> conflicts{};
    std::string               error{};
    std::string               serialized_json{};
};

class VjLauncherSubpanelsBridge {
public:
    static constexpr size_t kTabCount                = 3u;
    static constexpr size_t kRemapBaseFocusItems     = static_cast<size_t>(GcAction::Count) + 3u; // 12 actions + preset + stick + trigger
    static constexpr size_t kCheatBaseToggleItems    = 7u;                                        // 7 TrainerToggleState switches

    explicit VjLauncherSubpanelsBridge(std::string config_path = "config/game_settings.json");
    ~VjLauncherSubpanelsBridge() = default;

    VjLauncherSubpanelsBridge(const VjLauncherSubpanelsBridge&) = delete;
    VjLauncherSubpanelsBridge& operator=(const VjLauncherSubpanelsBridge&) = delete;

    // Pure-static tab state machine (DEC-004: instant state transition, zero motion)
    void set_active_tab(LauncherSubpanelTab tab) noexcept;
    LauncherSubpanelTab cycle_tab(int delta) noexcept;
    [[nodiscard]] LauncherSubpanelTab active_tab() const noexcept { return active_tab_; }
    [[nodiscard]] static const char* tab_name(LauncherSubpanelTab tab) noexcept;
    [[nodiscard]] static LauncherSubpanelTab parse_tab_name(std::string_view name) noexcept;

    // Pure-static keyboard focus navigation across active tab controls
    size_t navigate_focus(FocusNavDirection dir) noexcept;
    [[nodiscard]] size_t focused_item_index() const noexcept;
    void set_focused_item_index(size_t index) noexcept;
    [[nodiscard]] size_t current_tab_item_count() const noexcept;

    // Bidirectional synchronization between subpanels and LauncherModel::config()
    void sync_subpanels_to_runtime_config() noexcept;
    void sync_runtime_config_to_subpanels() noexcept;

    // Validates input bindings for conflicts and serializes unified subpanel state to JSON.
    // Fails cleanly when binding conflicts are detected.
    [[nodiscard]] SubpanelSyncResult validate_and_serialize_json() const;

    // Restores tab, remap model, cheat model, and RuntimeConfig fields from JSON text.
    bool deserialize_json(std::string_view json_text, std::string& err_msg);

    // Validates conflict-free state, syncs to RuntimeConfig, and persists via LauncherModel.
    SubpanelSyncResult save_all_to_disk();

    // Resets launcher, input remap, cheat model, active tab, and focus indices to defaults.
    void reset_all();

    [[nodiscard]] const LauncherModel& launcher() const noexcept { return launcher_; }
    [[nodiscard]] LauncherModel& launcher() noexcept { return launcher_; }

    [[nodiscard]] const ControllerRemapModel& remap() const noexcept { return remap_; }
    [[nodiscard]] ControllerRemapModel& remap() noexcept { return remap_; }

    [[nodiscard]] const VjCheatAndUnlockModel& cheats() const noexcept { return cheats_; }
    [[nodiscard]] VjCheatAndUnlockModel& cheats() noexcept { return cheats_; }

private:
    static std::string escape_json_string(std::string_view raw);
    static bool extract_json_string_field(
        std::string_view json_text,
        std::string_view field_name,
        std::string& out_value
    );

    LauncherModel         launcher_;
    ControllerRemapModel  remap_{};
    VjCheatAndUnlockModel cheats_{};

    LauncherSubpanelTab active_tab_          = LauncherSubpanelTab::General;
    size_t              remap_focus_idx_     = 0u;
    size_t              cheat_focus_idx_     = 0u;
};

} // namespace vj::launcher
