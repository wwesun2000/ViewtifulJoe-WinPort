#include "vj_host_launcher_master_model.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <utility>

namespace vj::launcher {

VjHostLauncherMasterModel::VjHostLauncherMasterModel() {
    reset_all();
}

void VjHostLauncherMasterModel::reset_all() {
    profile_mgr_.reset_to_builtin_presets();
    mod_preview_.clear_mods();
    mod_preview_.set_hd_pack_state(ModPrevHdPackState{});
    gfx_diag_.set_adapters({});
    gfx_diag_.set_prefer_vulkan(true);
    gfx_diag_.set_workload(GfxDiagVramWorkload{});
    save_slots_.set_active_slot(SaveCardSlot::SlotA);
    save_slots_.cancel_export();
    accessibility_.reset_defaults();
    keyboard_hints_.reset_default_bindings();
    first_run_wizard_.reset();

    active_tab_           = MasterLauncherTab::Onboarding;
    active_locale_        = "zh_CN";
    active_game_id_       = "GVFJ08";
    last_disc_probe_      = RegionValDiscProbe{};
    onboarding_completed_ = false;

    mod_preview_.set_preview_locale(ModPrevLocale::ZhCn);
    keyboard_hints_.set_locale(KeyHintLocale::ZhCn);
    keyboard_hints_.set_device_mode(KeyHintDeviceMode::XInput);
}

bool VjHostLauncherMasterModel::set_active_tab(MasterLauncherTab tab) noexcept {
    const auto idx = static_cast<std::size_t>(tab);
    if (idx >= kTabCount) {
        return false;
    }
    active_tab_ = tab;
    return true;
}

MasterLauncherTab VjHostLauncherMasterModel::next_tab() noexcept {
    const std::size_t cur  = static_cast<std::size_t>(active_tab_);
    const std::size_t next = (cur + 1u) % kTabCount;
    active_tab_ = static_cast<MasterLauncherTab>(next);
    return active_tab_;
}

MasterLauncherTab VjHostLauncherMasterModel::prev_tab() noexcept {
    const std::size_t cur  = static_cast<std::size_t>(active_tab_);
    const std::size_t prev = (cur + kTabCount - 1u) % kTabCount;
    active_tab_ = static_cast<MasterLauncherTab>(prev);
    return active_tab_;
}

std::string VjHostLauncherMasterModel::tab_label(MasterLauncherTab tab, std::string_view locale) {
    const std::string norm = normalize_locale_tag(locale);
    const bool is_en = (norm == "en_US");
    const bool is_ja = (norm == "ja_JP");

    switch (tab) {
        case MasterLauncherTab::Onboarding:
            return is_en ? "First-Run Setup" : (is_ja ? "初回セットアップ" : "首次引导");
        case MasterLauncherTab::General:
            return is_en ? "General" : (is_ja ? "一般設定" : "常规设置");
        case MasterLauncherTab::GraphicsDiag:
            return is_en ? "Graphics & VRAM" : (is_ja ? "描画・VRAM診断" : "图形与显存诊断");
        case MasterLauncherTab::ModsAndHd:
            return is_en ? "Mods & HD Packs" : (is_ja ? "MOD・HDパック" : "模组与高清纹理");
        case MasterLauncherTab::SaveSlots:
            return is_en ? "Memory Cards" : (is_ja ? "メモリーカード" : "记忆卡存档");
        case MasterLauncherTab::Accessibility:
            return is_en ? "Accessibility" : (is_ja ? "アクセシビリティ" : "无障碍选项");
        case MasterLauncherTab::ControlsHints:
            return is_en ? "Controls & Glyphs" : (is_ja ? "操作・キー表示" : "按键与手柄提示");
        case MasterLauncherTab::Profiles:
            return is_en ? "Region Profiles" : (is_ja ? "リージョン設定" : "版本配置档");
        case MasterLauncherTab::Count:
        default:
            return "Unknown";
    }
}

bool VjHostLauncherMasterModel::set_locale(std::string_view locale_tag) {
    const std::string norm = normalize_locale_tag(locale_tag);
    if (norm.empty()) {
        return false;
    }
    active_locale_ = norm;
    mod_preview_.set_preview_locale(to_mod_locale(active_locale_));
    keyboard_hints_.set_locale(to_key_hint_locale(active_locale_));

    WizardControlsLanguage wiz_ctrl = first_run_wizard_.controls_language();
    wiz_ctrl.ui_locale = active_locale_;
    first_run_wizard_.set_controls_language(wiz_ctrl);
    return true;
}

bool VjHostLauncherMasterModel::set_active_game_id(std::string_view game_id) {
    if (!VjLauncherProfileManager::is_supported_game_id(game_id)) {
        return false;
    }
    active_game_id_ = std::string(game_id);
    if (!profile_mgr_.has_profile(active_game_id_)) {
        const LauncherProfile preset = VjLauncherProfileManager::make_default_preset(active_game_id_);
        (void)profile_mgr_.upsert_profile(preset);
    }
    return true;
}

RegionValDiscProbe VjHostLauncherMasterModel::validate_iso_header_bytes(
    std::span<const uint8_t> header_bytes,
    std::string_view display_path) {
    last_disc_probe_ = VjLauncherRegionValidator::probe_header_bytes(header_bytes);

    // Also evaluate via FirstRunWizard header probe for consistent validation.
    const WizardIsoValidation wiz_probe =
        VjLauncherFirstRunWizard::probe_iso_header_bytes(header_bytes, std::string(display_path));
    if (last_disc_probe_.is_supported_vj && wiz_probe.valid) {
        (void)set_active_game_id(last_disc_probe_.game_id);
    } else if (!last_disc_probe_.is_supported_vj) {
        onboarding_completed_ = false;
    }
    return last_disc_probe_;
}

RegionValDiscProbe VjHostLauncherMasterModel::validate_iso_file(const std::filesystem::path& iso_path) {
    last_disc_probe_ = VjLauncherRegionValidator::probe_disc_file(iso_path);
    const WizardIsoValidation wiz_val = first_run_wizard_.select_and_validate_iso_file(iso_path);
    if (last_disc_probe_.is_supported_vj && wiz_val.valid) {
        (void)set_active_game_id(last_disc_probe_.game_id);
    } else {
        onboarding_completed_ = false;
    }
    return last_disc_probe_;
}

void VjHostLauncherMasterModel::clear_iso_selection() noexcept {
    last_disc_probe_      = RegionValDiscProbe{};
    onboarding_completed_ = false;
    first_run_wizard_.clear_iso_selection();
}

std::string VjHostLauncherMasterModel::active_region_badge() const {
    return VjLauncherRegionValidator::format_region_badge(
        last_disc_probe_,
        to_region_locale(active_locale_));
}

bool VjHostLauncherMasterModel::advance_onboarding() {
    if (first_run_wizard_.current_step() == WizardStep::Step3ControlsLanguage) {
        if (!first_run_wizard_.can_launch()) {
            return false;
        }
        apply_wizard_to_subpanels();
        onboarding_completed_ = true;
        active_tab_           = MasterLauncherTab::General;
        return true;
    }

    if (!first_run_wizard_.next_step()) {
        return false;
    }
    apply_wizard_to_subpanels();
    return true;
}

bool VjHostLauncherMasterModel::retreat_onboarding() noexcept {
    return first_run_wizard_.prev_step();
}

bool VjHostLauncherMasterModel::jump_onboarding_step(WizardStep step) noexcept {
    return first_run_wizard_.jump_to_step(step);
}

void VjHostLauncherMasterModel::apply_wizard_to_subpanels() {
    const WizardDisplaySettings& disp = first_run_wizard_.display_settings();
    GfxDiagVramWorkload wl = gfx_diag_.workload();
    wl.efb_scale = VjLauncherGfxDiagPanel::clamp_efb_scale(disp.efb_scale);
    wl.hd_texture_pack_enabled = mod_preview_.hd_pack_state().hd_packs_enabled;
    wl.hd_texture_pack_mib     = static_cast<uint64_t>(mod_preview_.hd_pack_state().max_cache_mb);
    gfx_diag_.set_workload(wl);
    gfx_diag_.set_prefer_vulkan(disp.backend == WizardBackendChoice::Vulkan13);

    const WizardControlsLanguage& ctrl = first_run_wizard_.controls_language();
    keyboard_hints_.set_device_mode(
        ctrl.input_preset == WizardInputPreset::KeyboardDefault
            ? KeyHintDeviceMode::Keyboard
            : KeyHintDeviceMode::XInput);
    (void)set_locale(ctrl.ui_locale);
}

bool VjHostLauncherMasterModel::is_onboarding_complete() const noexcept {
    return onboarding_completed_ || first_run_wizard_.can_launch();
}

bool VjHostLauncherMasterModel::add_mod(ModPrevEntry entry) {
    return mod_preview_.add_mod(std::move(entry));
}

bool VjHostLauncherMasterModel::select_mod_index(std::size_t idx) noexcept {
    return mod_preview_.select_index(idx);
}

bool VjHostLauncherMasterModel::move_selected_mod_up() noexcept {
    return mod_preview_.move_selected_up();
}

bool VjHostLauncherMasterModel::move_selected_mod_down() noexcept {
    return mod_preview_.move_selected_down();
}

bool VjHostLauncherMasterModel::toggle_selected_mod_enabled() noexcept {
    return mod_preview_.toggle_selected_enabled();
}

void VjHostLauncherMasterModel::configure_save_directories(
    const std::filesystem::path& slot_a_dir,
    const std::filesystem::path& slot_b_dir) {
    save_slots_.set_slot_directories(slot_a_dir, slot_b_dir);
}

bool VjHostLauncherMasterModel::refresh_save_slots() {
    return save_slots_.refresh_slots();
}

void VjHostLauncherMasterModel::switch_save_slot(SaveCardSlot slot) noexcept {
    save_slots_.set_active_slot(slot);
}

std::size_t VjHostLauncherMasterModel::corrupt_save_count(SaveCardSlot slot) const noexcept {
    std::size_t count = 0u;
    const auto& entries = save_slots_.entries_for_slot(slot);
    for (const auto& entry : entries) {
        if (entry.health == SaveSlotCrcHealth::CorruptWithBackup ||
            entry.health == SaveSlotCrcHealth::CorruptNoBackup) {
            ++count;
        }
    }
    return count;
}

void VjHostLauncherMasterModel::set_subtitle_scale_percent(uint32_t scale_pct) noexcept {
    accessibility_.set_subtitle_scale_percent(scale_pct);
}

void VjHostLauncherMasterModel::set_high_contrast_bubbles(bool enabled) noexcept {
    accessibility_.set_high_contrast_bubbles(enabled);
}

void VjHostLauncherMasterModel::set_contrast_preset(A11yContrastPreset preset) noexcept {
    accessibility_.set_contrast_preset(preset);
}

void VjHostLauncherMasterModel::set_flash_dampen_level(A11yFlashDampenLevel level) noexcept {
    accessibility_.set_flash_dampen_level(level);
}

void VjHostLauncherMasterModel::set_vfx_assist_mode(A11yVfxAssistMode mode) noexcept {
    accessibility_.set_vfx_assist_mode(mode);
}

void VjHostLauncherMasterModel::set_bold_comic_outline(bool enabled) noexcept {
    accessibility_.set_bold_comic_outline(enabled);
}

MasterConfigValidation VjHostLauncherMasterModel::validate_all_configs() const {
    MasterConfigValidation result{};

    // 1. Profile validation
    const LauncherProfile active_profile = profile_mgr_.get_or_default_profile(active_game_id_);
    const ProfileValidationResult prof_val = VjLauncherProfileManager::validate_profile(active_profile, nullptr);
    if (!prof_val.ok) {
        for (const auto& err : prof_val.errors) {
            result.errors.push_back("profile: " + err);
        }
    }

    // 2. Clean template config validation (must have iso_path == "" and no drive letters)
    RegionValUserSettingsView view{};
    view.iso_path            = "";
    view.locale_overlay_path = "assets/locales/" + active_locale_ + ".json";
    view.save_dir            = "saves";
    view.internal_scale      = VjLauncherGfxDiagPanel::clamp_efb_scale(first_run_wizard_.display_settings().efb_scale);
    view.render_width        = first_run_wizard_.display_settings().width;
    view.render_height       = first_run_wizard_.display_settings().height;

    const RegionValTemplateCheck tmpl_view_check = VjLauncherRegionValidator::validate_clean_template(view);
    const std::string tmpl_json = export_clean_template_config_json();
    const RegionValTemplateCheck tmpl_json_check = VjLauncherRegionValidator::validate_template_json_text(tmpl_json);

    result.template_safe = tmpl_view_check.safe_for_tracking && tmpl_json_check.safe_for_tracking;
    for (const auto& v : tmpl_view_check.violations) {
        result.errors.push_back("template_view: " + v);
    }
    for (const auto& v : tmpl_json_check.violations) {
        result.errors.push_back("template_json: " + v);
    }

    // 3. Graphics adapter headroom check (warnings only unless unsupported)
    const auto gfx_rows = gfx_diag_.build_table_rows();
    if (!gfx_rows.empty()) {
        const std::size_t sel = gfx_diag_.selected_adapter_index();
        const std::size_t idx = (sel < gfx_rows.size()) ? sel : 0u;
        const auto& row = gfx_rows[idx];
        if (row.badge == GfxDiagReadinessBadge::Unsupported) {
            result.errors.push_back("gfx: selected GPU adapter is unsupported");
        } else if (row.badge == GfxDiagReadinessBadge::WarningLowVram) {
            result.warnings.push_back("gfx: selected GPU adapter has low VRAM headroom");
        } else if (row.badge == GfxDiagReadinessBadge::Fallback) {
            result.warnings.push_back("gfx: selected GPU adapter requires fallback backend");
        }
    }

    // 4. Keyboard hint bar UTF-8 check
    const KeyHintBarOutput bar = keyboard_hints_.build_hint_bar();
    if (!VjLauncherKeyboardHints::is_valid_utf8(bar.joined_bar_text)) {
        result.errors.push_back("keyboard_hints: invalid UTF-8 in hint bar output");
    }

    // 5. Save slot corruption advisory warnings
    const std::size_t corrupt_a = corrupt_save_count(SaveCardSlot::SlotA);
    const std::size_t corrupt_b = corrupt_save_count(SaveCardSlot::SlotB);
    if (corrupt_a > 0u || corrupt_b > 0u) {
        result.warnings.push_back("save_slots: corrupt save entries detected");
    }

    result.ok = result.errors.empty();
    return result;
}

MasterLaunchReadiness VjHostLauncherMasterModel::evaluate_launch_readiness() const {
    MasterLaunchReadiness out{};

    out.iso_valid = last_disc_probe_.valid_gc_magic &&
                    last_disc_probe_.is_supported_vj &&
                    first_run_wizard_.iso_validation().valid;
    if (!out.iso_valid) {
        out.blocking_reasons.push_back("Legal GameCube ISO (GVFJ08/GVFE08/GVFP08) not validated");
    }

    out.onboarding_complete = is_onboarding_complete();
    if (!out.onboarding_complete) {
        out.blocking_reasons.push_back("First-run onboarding has not reached Step 3");
    }

    const MasterConfigValidation cfg_val = validate_all_configs();
    out.profile_valid  = cfg_val.ok;
    out.template_clean = cfg_val.template_safe;
    if (!out.profile_valid) {
        for (const auto& err : cfg_val.errors) {
            out.blocking_reasons.push_back(err);
        }
    }

    const auto gfx_rows = gfx_diag_.build_table_rows();
    if (gfx_rows.empty()) {
        out.gfx_ready = true; // Headless / no adapters populated yet
    } else {
        const std::size_t sel = gfx_diag_.selected_adapter_index();
        const std::size_t idx = (sel < gfx_rows.size()) ? sel : 0u;
        out.gfx_ready = (gfx_rows[idx].badge != GfxDiagReadinessBadge::Unsupported);
        if (!out.gfx_ready) {
            out.blocking_reasons.push_back("Selected GPU adapter is unsupported");
        }
    }

    out.can_launch = out.iso_valid && out.onboarding_complete &&
                     out.profile_valid && out.gfx_ready && out.template_clean;
    return out;
}

MasterSnapshotSummary VjHostLauncherMasterModel::build_snapshot_summary() const {
    MasterSnapshotSummary snap{};
    snap.active_tab             = active_tab_;
    snap.wizard_step            = first_run_wizard_.current_step();
    snap.active_game_id         = active_game_id_;
    snap.active_locale          = active_locale_;
    snap.region_badge           = active_region_badge();
    snap.key_hint_bar           = keyboard_hints_.build_hint_bar().joined_bar_text;
    snap.enabled_mod_count      = mod_preview_.enabled_mod_count();
    snap.total_mod_count        = mod_preview_.mod_count();
    snap.active_save_count      = save_slots_.active_entries().size();
    snap.subtitle_scale_percent = accessibility_.preferences().subtitle_scale_percent;
    snap.high_contrast_enabled  = accessibility_.preferences().high_contrast_bubbles;
    snap.can_launch             = evaluate_launch_readiness().can_launch;
    return snap;
}

std::string VjHostLauncherMasterModel::export_clean_template_config_json() const {
    const WizardDisplaySettings& disp = first_run_wizard_.display_settings();
    const WizardControlsLanguage& ctrl = first_run_wizard_.controls_language();
    const A11yPreferences& a11y = accessibility_.preferences();
    const ModPrevHdPackState& hd = mod_preview_.hd_pack_state();

    std::ostringstream oss;
    oss << "{\n";
    oss << "  \"schema\": \"vj_launcher_master_template_v1\",\n";
    oss << "  \"dec004_zero_motion\": true,\n";
    oss << "  \"iso_path\": \"\",\n";
    oss << "  \"game_id\": \"" << json_escape(active_game_id_) << "\",\n";
    oss << "  \"ui_locale\": \"" << json_escape(active_locale_) << "\",\n";
    oss << "  \"locale_overlay_path\": \"assets/locales/" << json_escape(active_locale_) << ".json\",\n";
    oss << "  \"save_dir\": \"saves\",\n";
    oss << "  \"display\": {\n";
    oss << "    \"width\": " << disp.width << ",\n";
    oss << "    \"height\": " << disp.height << ",\n";
    oss << "    \"efb_scale\": " << VjLauncherGfxDiagPanel::clamp_efb_scale(disp.efb_scale) << ",\n";
    oss << "    \"backend\": \"" << (disp.backend == WizardBackendChoice::Vulkan13 ? "vulkan" : "d3d11") << "\",\n";
    oss << "    \"widescreen_16x9\": " << (disp.widescreen_16x9 ? "true" : "false") << "\n";
    oss << "  },\n";
    oss << "  \"controls\": {\n";
    oss << "    \"input_preset\": \"" << (ctrl.input_preset == WizardInputPreset::KeyboardDefault ? "keyboard" : "xinput") << "\"\n";
    oss << "  },\n";
    oss << "  \"accessibility\": {\n";
    oss << "    \"subtitle_scale_percent\": " << a11y.subtitle_scale_percent << ",\n";
    oss << "    \"high_contrast_bubbles\": " << (a11y.high_contrast_bubbles ? "true" : "false") << ",\n";
    oss << "    \"contrast_preset\": " << static_cast<uint32_t>(a11y.contrast_preset) << ",\n";
    oss << "    \"flash_dampen\": " << static_cast<uint32_t>(a11y.flash_dampen) << ",\n";
    oss << "    \"vfx_assist_mode\": " << static_cast<uint32_t>(a11y.vfx_assist_mode) << ",\n";
    oss << "    \"bold_comic_outline\": " << (a11y.bold_comic_outline ? "true" : "false") << "\n";
    oss << "  },\n";
    oss << "  \"mods\": {\n";
    oss << "    \"hd_packs_enabled\": " << (hd.hd_packs_enabled ? "true" : "false") << ",\n";
    oss << "    \"active_pack_name\": \"" << json_escape(hd.active_pack_name) << "\",\n";
    oss << "    \"max_cache_mb\": " << hd.max_cache_mb << ",\n";
    oss << "    \"order\": [";
    const auto& mods = mod_preview_.mods();
    for (std::size_t i = 0u; i < mods.size(); ++i) {
        if (i > 0u) {
            oss << ", ";
        }
        oss << "{\"id\": \"" << json_escape(mods[i].id)
            << "\", \"enabled\": " << (mods[i].enabled ? "true" : "false")
            << ", \"priority\": " << mods[i].priority << "}";
    }
    oss << "]\n";
    oss << "  }\n";
    oss << "}\n";
    return oss.str();
}

bool VjHostLauncherMasterModel::write_clean_template_config(
    const std::filesystem::path& out_path,
    std::string& out_err) const {
    const std::string json = export_clean_template_config_json();
    const RegionValTemplateCheck check = VjLauncherRegionValidator::validate_template_json_text(json);
    if (!check.safe_for_tracking) {
        out_err = check.violations.empty()
            ? "Template config failed clean-repo tracking validation"
            : check.violations.front();
        return false;
    }

    std::error_code ec;
    if (out_path.has_parent_path()) {
        std::filesystem::create_directories(out_path.parent_path(), ec);
        if (ec) {
            out_err = "Failed to create parent directory: " + ec.message();
            return false;
        }
    }

    {
        std::ofstream ofs(out_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            out_err = "Failed to open template output file for writing";
            return false;
        }
        ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
        ofs.flush();
        if (!ofs.good()) {
            out_err = "Failed to write template output file";
            ofs.close();
            return false;
        }
        ofs.close();
    }

    out_err.clear();
    return true;
}

RegionValBadgeLocale VjHostLauncherMasterModel::to_region_locale(std::string_view locale_tag) noexcept {
    if (locale_tag == "en_US") return RegionValBadgeLocale::EnUs;
    if (locale_tag == "ja_JP") return RegionValBadgeLocale::JaJp;
    return RegionValBadgeLocale::ZhCn;
}

ModPrevLocale VjHostLauncherMasterModel::to_mod_locale(std::string_view locale_tag) noexcept {
    if (locale_tag == "en_US") return ModPrevLocale::EnUs;
    if (locale_tag == "ja_JP") return ModPrevLocale::JaJp;
    return ModPrevLocale::ZhCn;
}

KeyHintLocale VjHostLauncherMasterModel::to_key_hint_locale(std::string_view locale_tag) noexcept {
    if (locale_tag == "en_US") return KeyHintLocale::EnUs;
    if (locale_tag == "ja_JP") return KeyHintLocale::JaJp;
    return KeyHintLocale::ZhCn;
}

std::string VjHostLauncherMasterModel::normalize_locale_tag(std::string_view raw) {
    if (raw == "zh_CN" || raw == "zh-CN" || raw == "zh") return "zh_CN";
    if (raw == "en_US" || raw == "en-US" || raw == "en") return "en_US";
    if (raw == "ja_JP" || raw == "ja-JP" || raw == "ja") return "ja_JP";
    return {};
}

std::string VjHostLauncherMasterModel::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (unsigned char ch : raw) {
        switch (ch) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b";  break;
            case '\f': out += "\\f";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (ch < 0x20u) {
                    char buf[8]{};
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(ch));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

} // namespace vj::launcher
