#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher First-Run Legal-ISO Onboarding
// Stepper Model (DEC-004 Strictly Static Zero-Motion Model)
// Strict 3-step onboarding flow:
//   Step 1: Select Legal ISO (validates GVFJ08 / GVFE08 / GVFP08 + GC magic)
//   Step 2: Display & Backend (resolution, EFB scale, Vulkan/D3D11)
//   Step 3: Controls & Language (XInput/Keyboard, zh_CN/en_US/ja_JP)
// Enforces ISO validation before Launch and strict game_settings.template.json
// isolation (iso_path always "" in exported template).
// Zero Win32 headers, zero timers, zero animations, standalone C++20.
// ============================================================================

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace vj::launcher {

enum class WizardStep : uint8_t {
    Step1SelectLegalIso   = 0u,
    Step2DisplayBackend   = 1u,
    Step3ControlsLanguage = 2u
};

enum class WizardBackendChoice : uint8_t {
    Vulkan13   = 0u,
    Direct3D11 = 1u
};

enum class WizardInputPreset : uint8_t {
    XInputController = 0u,
    KeyboardDefault  = 1u
};

struct WizardIsoValidation {
    bool        valid               = false;
    std::string iso_path{};
    std::string game_id{};
    std::string region_label{};
    bool        sweet_mode_detected = false;
    std::string error_message{};
};

struct WizardDisplaySettings {
    uint32_t            width           = 1920u;
    uint32_t            height          = 1080u;
    uint32_t            efb_scale       = 3u;
    WizardBackendChoice backend         = WizardBackendChoice::Vulkan13;
    bool                widescreen_16x9 = true;
};

struct WizardControlsLanguage {
    WizardInputPreset input_preset = WizardInputPreset::XInputController;
    std::string       ui_locale    = "zh_CN";
};

struct WizardStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_win32_headers      = false;
};

class VjLauncherFirstRunWizard {
public:
    static constexpr uint32_t kGcDiscMagicWord = 0xC2339F3Du;

    VjLauncherFirstRunWizard() = default;

    void reset() noexcept;

    [[nodiscard]] WizardStep current_step() const noexcept { return step_; }
    [[nodiscard]] static std::string step_title(WizardStep step);

    // Validates a legal GameCube ISO header (offset 0x00 GameID + offset 0x1C magic 0xC2339F3D).
    [[nodiscard]] static WizardIsoValidation probe_iso_header_bytes(
        std::span<const uint8_t> header_bytes,
        std::string iso_path_display);

    // Reads the first 32 bytes from disk (closing stream immediately) and updates Step 1 state.
    [[nodiscard]] WizardIsoValidation select_and_validate_iso_file(
        const std::filesystem::path& iso_path);

    // Clears current ISO selection (automatically resets back to Step 1).
    void clear_iso_selection() noexcept;

    // Step 2 & Step 3 configuration mutators.
    void set_display_settings(const WizardDisplaySettings& settings) noexcept;
    void set_controls_language(const WizardControlsLanguage& settings);

    // Static Back / Next / Direct Jump transitions (no timers, no transition animations).
    [[nodiscard]] bool can_advance() const noexcept;
    [[nodiscard]] bool can_go_back() const noexcept;
    bool next_step() noexcept;
    bool prev_step() noexcept;
    bool jump_to_step(WizardStep target) noexcept;

    // Launch gate: requires valid legal ISO AND reaching Step 3.
    [[nodiscard]] bool can_launch() const noexcept;

    [[nodiscard]] const WizardIsoValidation& iso_validation() const noexcept { return iso_; }
    [[nodiscard]] const WizardDisplaySettings& display_settings() const noexcept { return display_; }
    [[nodiscard]] const WizardControlsLanguage& controls_language() const noexcept { return controls_; }

    // Clean game_settings.template.json export: ALWAYS forces "iso_path": "" for repo isolation.
    [[nodiscard]] std::string export_game_settings_template_json() const;

    // Local user game_settings.json export: retains validated local iso_path.
    [[nodiscard]] std::string export_user_settings_json() const;

    // Writes clean template JSON to disk (closing stream strictly before returning).
    [[nodiscard]] bool write_template_file(const std::filesystem::path& template_path,
                                           std::string& out_err) const;

    // DEC-004 static-only compliance descriptor.
    [[nodiscard]] static constexpr WizardStaticCompliance static_compliance() noexcept {
        return WizardStaticCompliance{true, false, false, false};
    }

private:
    static std::string json_escape(std::string_view raw);
    static bool is_supported_locale(std::string_view loc) noexcept;

    WizardStep             step_     = WizardStep::Step1SelectLegalIso;
    WizardIsoValidation    iso_{};
    WizardDisplaySettings  display_{};
    WizardControlsLanguage controls_{};
};

} // namespace vj::launcher
