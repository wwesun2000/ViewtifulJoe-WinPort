#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08) — Zero-Motion Static Comic Launcher (DEC-004)
// Pure static Win32 + GDI double-buffered window and headless state model.
// Strictly NO timers, NO alpha transitions, NO easing, NO micro-animations.
// ============================================================================

#include "vj_config.hpp"
#include "vj_launcher_layout.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace vj::launcher {

inline constexpr uint32_t kBaseDpi = 96u;
inline constexpr uint32_t kMinDpi  = 96u;
inline constexpr uint32_t kMaxDpi  = 384u;

// Pure static DPI scaling metrics for crisp 1:1 physical-pixel rendering (DEC-004)
struct DpiMetrics {
    uint32_t dpi = kBaseDpi;

    [[nodiscard]] static constexpr uint32_t clamp_dpi(uint32_t raw_dpi) noexcept {
        if (raw_dpi < kMinDpi) return kMinDpi;
        if (raw_dpi > kMaxDpi) return kMaxDpi;
        return raw_dpi;
    }

    [[nodiscard]] static constexpr DpiMetrics from_dpi(uint32_t raw_dpi) noexcept {
        return DpiMetrics{clamp_dpi(raw_dpi)};
    }

    [[nodiscard]] constexpr int32_t scale(int32_t logical_px) const noexcept {
        if (logical_px == 0) return 0;
        const bool neg = logical_px < 0;
        const int64_t mag = neg ? -static_cast<int64_t>(logical_px) : static_cast<int64_t>(logical_px);
        const int64_t scaled = (mag * static_cast<int64_t>(dpi) + static_cast<int64_t>(kBaseDpi / 2u))
                             / static_cast<int64_t>(kBaseDpi);
        const int32_t out = (scaled < 1) ? 1 : static_cast<int32_t>(scaled);
        return neg ? -out : out;
    }

    [[nodiscard]] constexpr int32_t unscale(int32_t physical_px) const noexcept {
        if (physical_px == 0) return 0;
        const bool neg = physical_px < 0;
        const int64_t mag = neg ? -static_cast<int64_t>(physical_px) : static_cast<int64_t>(physical_px);
        const int64_t unscaled = (mag * static_cast<int64_t>(kBaseDpi) + static_cast<int64_t>(dpi / 2u))
                               / static_cast<int64_t>(dpi);
        const int32_t out = static_cast<int32_t>(unscaled);
        return neg ? -out : out;
    }

    [[nodiscard]] constexpr int32_t canvas_width_px() const noexcept {
        return scale(kCanvasWidth);
    }

    [[nodiscard]] constexpr int32_t canvas_height_px() const noexcept {
        return scale(kCanvasHeight);
    }
};

struct IsoProbeSummary {
    bool        valid               = false;
    std::string game_id;
    std::string region_label        = "UNKNOWN";
    bool        sweet_mode_detected = false;
    std::string badge_text          = "NO ISO SELECTED";
};

enum class LauncherCommand : uint8_t {
    None = 0,
    BrowseIso,
    SaveSettings,
    ResetDefaults,
    LaunchGame,
    ReprobeIso,
    CancelExit
};

enum class LauncherShortcut : uint8_t {
    None = 0,
    CtrlS,
    F5,
    Escape
};

enum class FocusNavDirection : uint8_t {
    Next = 0,
    Prev,
    Up,
    Down,
    Left,
    Right,
    First,
    Last
};

struct ResolutionPreset {
    uint32_t    width;
    uint32_t    height;
    const char* label;
};

inline constexpr std::array<ResolutionPreset, 4> kResolutionPresets = {{
    {1280u, 720u,  "1280x720 (720p)"},
    {1920u, 1080u, "1920x1080 (1080p)"},
    {2560u, 1440u, "2560x1440 (1440p)"},
    {3840u, 2160u, "3840x2160 (4K)"}
}};

// Headless-testable static launcher model synchronized with vj::RuntimeConfig.
class LauncherModel {
public:
    static constexpr size_t kDefaultHintWindowCols = 48u;
    static constexpr int    kWheelNotchDelta       = 120;

    explicit LauncherModel(std::string config_path = "config/game_settings.json");

    [[nodiscard]] const char* pick_trilingual(const char* zh, const char* en, const char* ja) const noexcept;
    [[nodiscard]] bool control_checked(ControlId id) const noexcept;
    void load_from_disk();
    bool save_to_disk() const;
    void reset_to_defaults();

    void set_config(const RuntimeConfig& cfg);
    [[nodiscard]] const RuntimeConfig& config() const noexcept { return config_; }
    [[nodiscard]] RuntimeConfig& mutable_config() noexcept { return config_; }

    [[nodiscard]] const std::string& config_path() const noexcept { return config_path_; }
    void set_config_path(std::string path);

    void set_dpi(uint32_t dpi) noexcept { dpi_metrics_ = DpiMetrics::from_dpi(dpi); }
    [[nodiscard]] DpiMetrics dpi_metrics() const noexcept { return dpi_metrics_; }

    [[nodiscard]] const IsoProbeSummary& iso_summary() const noexcept { return iso_summary_; }
    bool set_and_probe_iso(const std::string& path);
    bool handle_dropped_file(const std::string& path);
    [[nodiscard]] static bool is_supported_iso_extension(const std::string& path) noexcept;
    static IsoProbeSummary probe_iso_header(const std::string& path);

    // Layout hit-testing and 4-state static interaction (Normal / Hover / Focused / Pressed)
    [[nodiscard]] static std::optional<ControlId> hit_test(int32_t logical_x, int32_t logical_y) noexcept;
    [[nodiscard]] static bool is_focusable(ControlId id) noexcept;
    [[nodiscard]] static ControlId first_focusable_control() noexcept;
    [[nodiscard]] static ControlId last_focusable_control() noexcept;
    [[nodiscard]] ControlId focused_control() const noexcept { return focused_; }
    void set_focused_control(ControlId id) noexcept;
    ControlId move_focus(int delta) noexcept;
    ControlId navigate_focus(FocusNavDirection dir) noexcept;

    void set_hovered_control(std::optional<ControlId> id) noexcept { hovered_ = id; }
    void set_pressed_control(std::optional<ControlId> id) noexcept { pressed_ = id; }
    [[nodiscard]] std::optional<ControlId> hovered_control() const noexcept { return hovered_; }
    [[nodiscard]] std::optional<ControlId> pressed_control() const noexcept { return pressed_; }

    [[nodiscard]] ControlState control_state(ControlId id) const noexcept;

    // Activates a control (toggles checkboxes, cycles dropdowns, switches backend, or returns action)
    LauncherCommand activate_control(ControlId id);
    LauncherCommand handle_shortcut(LauncherShortcut shortcut);
    void set_volume_from_logical_x(int32_t logical_x) noexcept;
    void adjust_volume_step(int delta_steps) noexcept;

    [[nodiscard]] std::string format_window_title() const;
    [[nodiscard]] std::string format_control_label(ControlId id) const;
    [[nodiscard]] std::string format_control_value(ControlId id) const;
    [[nodiscard]] std::string format_control_hint(ControlId id) const;
    [[nodiscard]] std::string format_section_header(bool right_panel) const;
    [[nodiscard]] std::string format_default_subtitle() const;
    [[nodiscard]] const std::string& status_banner_message() const noexcept { return status_msg_; }
    void set_status_banner_message(std::string msg);

    // Pure-static discrete mouse-wheel scrolling for long hint/status text (zero easing/timers)
    [[nodiscard]] std::string active_hint_or_status_text() const;
    bool scroll_hint_by_wheel(int wheel_delta, size_t window_cols = kDefaultHintWindowCols) noexcept;
    bool scroll_hint_steps(int step_delta, size_t window_cols = kDefaultHintWindowCols) noexcept;
    void reset_hint_scroll() noexcept;
    [[nodiscard]] size_t hint_scroll_offset() const noexcept { return hint_scroll_offset_; }
    [[nodiscard]] size_t max_hint_scroll_offset(size_t window_cols = kDefaultHintWindowCols) const noexcept;
    [[nodiscard]] std::string visible_hint_window_text(size_t window_cols = kDefaultHintWindowCols) const;

    [[nodiscard]] bool launch_requested() const noexcept { return launch_requested_; }
    void clear_launch_request() noexcept { launch_requested_ = false; }

private:
    void cycle_resolution();
    void cycle_efb_scale();
    void cycle_aspect_ratio();
    void cycle_window_mode();
    void cycle_anti_aliasing();
    void cycle_language();
    void cycle_controller_preset();
    static bool is_english_ui(const RuntimeConfig& cfg) noexcept;

    RuntimeConfig            config_{};
    std::string              config_path_ = "config/game_settings.json";
    DpiMetrics               dpi_metrics_{};
    IsoProbeSummary          iso_summary_{};
    ControlId                focused_            = ControlId::LaunchGame;
    std::optional<ControlId> hovered_{};
    std::optional<ControlId> pressed_{};
    bool                     launch_requested_   = false;
    std::string              status_msg_;
    size_t                   hint_scroll_offset_ = 0u;
    int                      wheel_remainder_    = 0;
};

// Launches the native Win32 + GDI static comic launcher (DEC-004: zero motion).
// Returns true if the user clicked "Launch Game", cleanly destroying the launcher window first.
// On non-Win32 platforms, returns false without opening a window.
bool run_static_launcher(
    RuntimeConfig& io_config,
    bool& out_launch_requested,
    const std::string& config_path = "config/game_settings.json"
);

// Offscreen GDI snapshot of the 1040x680 static comic launcher as a 24-bit BMP.
bool dump_static_launcher_bmp(
    const RuntimeConfig& config,
    const std::string& out_bmp_path,
    const std::string& config_path = "config/game_settings.json"
);

} // namespace vj::launcher
