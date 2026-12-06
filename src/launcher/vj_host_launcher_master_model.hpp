#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Heavy Static Launcher Master ViewModel (DEC-004)
// Unifies all 8 static launcher sub-panel models under a single deterministic
// tab, onboarding, locale, and clean-template config validation state machine.
// Strictly ZERO timers, ZERO animations, ZERO alpha fades, ZERO Win32 headers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "vj_launcher_accessibility_panel.hpp"
#include "vj_launcher_first_run_wizard.hpp"
#include "vj_launcher_gfx_diag_panel.hpp"
#include "vj_launcher_keyboard_hints.hpp"
#include "vj_launcher_mod_preview_model.hpp"
#include "vj_launcher_profile_manager.hpp"
#include "vj_launcher_region_validator.hpp"
#include "vj_launcher_save_slot_panel.hpp"
#include "vj_launcher_window.hpp"

namespace vj::launcher {

enum class MasterLauncherTab : uint8_t {
    Onboarding    = 0u,
    General       = 1u,
    GraphicsDiag  = 2u,
    ModsAndHd     = 3u,
    SaveSlots     = 4u,
    Accessibility = 5u,
    ControlsHints = 6u,
    Profiles      = 7u,
    Count         = 8u
};

struct MasterConfigValidation {
    bool                     ok            = false;
    bool                     template_safe = false;
    std::vector<std::string> errors{};
    std::vector<std::string> warnings{};
};

struct MasterLaunchReadiness {
    bool                     can_launch          = false;
    bool                     iso_valid           = false;
    bool                     onboarding_complete = false;
    bool                     profile_valid       = false;
    bool                     gfx_ready           = false;
    bool                     template_clean      = false;
    std::vector<std::string> blocking_reasons{};
};

struct MasterStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_alpha_fades        = false;
    bool uses_win32_headers      = false;
};

struct MasterSnapshotSummary {
    MasterLauncherTab active_tab             = MasterLauncherTab::Onboarding;
    WizardStep        wizard_step            = WizardStep::Step1SelectLegalIso;
    std::string       active_game_id         = "GVFJ08";
    std::string       active_locale          = "zh_CN";
    std::string       region_badge{};
    std::string       key_hint_bar{};
    std::size_t       enabled_mod_count      = 0u;
    std::size_t       total_mod_count        = 0u;
    std::size_t       active_save_count      = 0u;
    uint32_t          subtitle_scale_percent = 100u;
    bool              high_contrast_enabled  = false;
    bool              can_launch             = false;
};

class VjHostLauncherMasterModel {
public:
    static constexpr std::size_t kTabCount = static_cast<std::size_t>(MasterLauncherTab::Count);

    VjHostLauncherMasterModel();
    ~VjHostLauncherMasterModel() = default;

    VjHostLauncherMasterModel(const VjHostLauncherMasterModel&) = delete;
    VjHostLauncherMasterModel& operator=(const VjHostLauncherMasterModel&) = delete;

    // Resets all 8 sub-panels and master state back to clean static defaults.
    void reset_all();

    // Unified static tab switching (DEC-004: instant transition, zero animation).
    [[nodiscard]] MasterLauncherTab active_tab() const noexcept { return active_tab_; }
    bool set_active_tab(MasterLauncherTab tab) noexcept;
    MasterLauncherTab next_tab() noexcept;
    MasterLauncherTab prev_tab() noexcept;
    [[nodiscard]] static std::string tab_label(MasterLauncherTab tab, std::string_view locale = "zh_CN");

    // Synchronized locale across RegionValidator, ModPreview, KeyboardHints, and FirstRunWizard.
    bool set_locale(std::string_view locale_tag);
    [[nodiscard]] const std::string& active_locale() const noexcept { return active_locale_; }

    // Active GameID selection synced with ProfileManager.
    bool set_active_game_id(std::string_view game_id);
    [[nodiscard]] const std::string& active_game_id() const noexcept { return active_game_id_; }

    // Legal ISO validation & region auto-detection (updates RegionValidator + FirstRunWizard + Profile).
    [[nodiscard]] RegionValDiscProbe validate_iso_header_bytes(
        std::span<const uint8_t> header_bytes,
        std::string_view display_path = "");
    [[nodiscard]] RegionValDiscProbe validate_iso_file(const std::filesystem::path& iso_path);
    void clear_iso_selection() noexcept;
    [[nodiscard]] const RegionValDiscProbe& last_disc_probe() const noexcept { return last_disc_probe_; }
    [[nodiscard]] std::string active_region_badge() const;

    // Onboarding wizard coordination (Step 1 -> Step 2 -> Step 3 -> General tab).
    bool advance_onboarding();
    bool retreat_onboarding() noexcept;
    bool jump_onboarding_step(WizardStep step) noexcept;
    void apply_wizard_to_subpanels();
    [[nodiscard]] bool is_onboarding_complete() const noexcept;

    // Mod preview & priority reorder delegation.
    bool add_mod(ModPrevEntry entry);
    bool select_mod_index(std::size_t idx) noexcept;
    bool move_selected_mod_up() noexcept;
    bool move_selected_mod_down() noexcept;
    bool toggle_selected_mod_enabled() noexcept;

    // Memory Card Slot A/B inspection & recovery delegation.
    void configure_save_directories(const std::filesystem::path& slot_a_dir,
                                    const std::filesystem::path& slot_b_dir);
    bool refresh_save_slots();
    void switch_save_slot(SaveCardSlot slot) noexcept;
    [[nodiscard]] std::size_t corrupt_save_count(SaveCardSlot slot) const noexcept;

    // Accessibility controls delegation.
    void set_subtitle_scale_percent(uint32_t scale_pct) noexcept;
    void set_high_contrast_bubbles(bool enabled) noexcept;
    void set_contrast_preset(A11yContrastPreset preset) noexcept;
    void set_flash_dampen_level(A11yFlashDampenLevel level) noexcept;
    void set_vfx_assist_mode(A11yVfxAssistMode mode) noexcept;
    void set_bold_comic_outline(bool enabled) noexcept;

    // Unified validation, readiness evaluation, and headless snapshot summary.
    [[nodiscard]] MasterConfigValidation validate_all_configs() const;
    [[nodiscard]] MasterLaunchReadiness evaluate_launch_readiness() const;
    [[nodiscard]] MasterSnapshotSummary build_snapshot_summary() const;

    // Clean tracked-repo template config export (ALWAYS forces "iso_path": "").
    [[nodiscard]] std::string export_clean_template_config_json() const;
    [[nodiscard]] bool write_clean_template_config(const std::filesystem::path& out_path,
                                                   std::string& out_err) const;

    // Direct accessors to all 8 bound launcher sub-panel models.
    [[nodiscard]] VjLauncherProfileManager& profile_manager() noexcept { return profile_mgr_; }
    [[nodiscard]] const VjLauncherProfileManager& profile_manager() const noexcept { return profile_mgr_; }

    [[nodiscard]] VjLauncherRegionValidator& region_validator() noexcept { return region_validator_; }
    [[nodiscard]] const VjLauncherRegionValidator& region_validator() const noexcept { return region_validator_; }

    [[nodiscard]] VjLauncherModPreviewModel& mod_preview() noexcept { return mod_preview_; }
    [[nodiscard]] const VjLauncherModPreviewModel& mod_preview() const noexcept { return mod_preview_; }

    [[nodiscard]] VjLauncherGfxDiagPanel& gfx_diag() noexcept { return gfx_diag_; }
    [[nodiscard]] const VjLauncherGfxDiagPanel& gfx_diag() const noexcept { return gfx_diag_; }

    [[nodiscard]] VjLauncherSaveSlotPanel& save_slots() noexcept { return save_slots_; }
    [[nodiscard]] const VjLauncherSaveSlotPanel& save_slots() const noexcept { return save_slots_; }

    [[nodiscard]] VjLauncherAccessibilityPanel& accessibility() noexcept { return accessibility_; }
    [[nodiscard]] const VjLauncherAccessibilityPanel& accessibility() const noexcept { return accessibility_; }

    [[nodiscard]] VjLauncherKeyboardHints& keyboard_hints() noexcept { return keyboard_hints_; }
    [[nodiscard]] const VjLauncherKeyboardHints& keyboard_hints() const noexcept { return keyboard_hints_; }

    [[nodiscard]] VjLauncherFirstRunWizard& first_run_wizard() noexcept { return first_run_wizard_; }
    [[nodiscard]] const VjLauncherFirstRunWizard& first_run_wizard() const noexcept { return first_run_wizard_; }

    // DEC-004 static-only compliance verification across master + sub-panels.
    [[nodiscard]] static constexpr MasterStaticCompliance static_compliance() noexcept {
        constexpr auto gfx_c  = VjLauncherGfxDiagPanel::static_compliance();
        constexpr auto save_c = VjLauncherSaveSlotPanel::static_compliance();
        constexpr auto a11y_c = VjLauncherAccessibilityPanel::static_compliance();
        constexpr auto key_c  = VjLauncherKeyboardHints::static_compliance();
        constexpr auto wiz_c  = VjLauncherFirstRunWizard::static_compliance();
        const bool all_static =
            gfx_c.zero_motion_static_only && !gfx_c.uses_timers && !gfx_c.uses_animations &&
            save_c.zero_motion_static_only && !save_c.uses_timers && !save_c.uses_animations &&
            a11y_c.zero_motion_static_only && !a11y_c.uses_timers && !a11y_c.uses_animations &&
            key_c.zero_motion_static_only && !key_c.uses_timers && !key_c.uses_animations &&
            wiz_c.zero_motion_static_only && !wiz_c.uses_timers && !wiz_c.uses_animations;
        return MasterStaticCompliance{all_static, false, false, false, false};
    }

private:
    static RegionValBadgeLocale to_region_locale(std::string_view locale_tag) noexcept;
    static ModPrevLocale to_mod_locale(std::string_view locale_tag) noexcept;
    static KeyHintLocale to_key_hint_locale(std::string_view locale_tag) noexcept;
    static std::string normalize_locale_tag(std::string_view raw);
    static std::string json_escape(std::string_view raw);

    VjLauncherProfileManager     profile_mgr_{};
    VjLauncherRegionValidator    region_validator_{};
    VjLauncherModPreviewModel    mod_preview_{};
    VjLauncherGfxDiagPanel       gfx_diag_{};
    VjLauncherSaveSlotPanel      save_slots_{};
    VjLauncherAccessibilityPanel accessibility_{};
    VjLauncherKeyboardHints      keyboard_hints_{};
    VjLauncherFirstRunWizard     first_run_wizard_{};

    MasterLauncherTab  active_tab_           = MasterLauncherTab::Onboarding;
    std::string        active_locale_        = "zh_CN";
    std::string        active_game_id_       = "GVFJ08";
    RegionValDiscProbe last_disc_probe_{};
    bool               onboarding_completed_ = false;
};

} // namespace vj::launcher
