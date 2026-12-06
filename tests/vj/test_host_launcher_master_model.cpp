#include "launcher/vj_host_launcher_master_model.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

std::vector<uint8_t> make_synthetic_gc_header(const char* game_id_6, bool valid_magic) {
    std::vector<uint8_t> buf(64u, uint8_t{0});
    for (std::size_t i = 0u; i < 6u && game_id_6[i] != '\0'; ++i) {
        buf[i] = static_cast<uint8_t>(game_id_6[i]);
    }
    if (valid_magic) {
        buf[0x1Cu] = 0xC2u;
        buf[0x1Du] = 0x33u;
        buf[0x1Eu] = 0x9Fu;
        buf[0x1Fu] = 0x3Du;
    }
    const char* title = "Viewtiful Joe";
    for (std::size_t i = 0u; title[i] != '\0' && (0x20u + i) < buf.size(); ++i) {
        buf[0x20u + i] = static_cast<uint8_t>(title[i]);
    }
    return buf;
}

bool write_bytes_closed(const std::filesystem::path& p, const std::vector<uint8_t>& data) {
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    const bool ok = ofs.good();
    ofs.close();
    return ok;
}

} // namespace

int main() {
    using namespace vj::launcher;

    // 1. DEC-004 static compliance
    constexpr auto comp = VjHostLauncherMasterModel::static_compliance();
    VJ_CHECK(comp.zero_motion_static_only);
    VJ_CHECK(!comp.uses_timers);
    VJ_CHECK(!comp.uses_animations);
    VJ_CHECK(!comp.uses_alpha_fades);
    VJ_CHECK(!comp.uses_win32_headers);

    VjHostLauncherMasterModel model;

    // 2. Unified tab switching & localization
    VJ_CHECK(model.active_tab() == MasterLauncherTab::Onboarding);
    VJ_CHECK(model.next_tab() == MasterLauncherTab::General);
    VJ_CHECK(model.next_tab() == MasterLauncherTab::GraphicsDiag);
    VJ_CHECK(model.prev_tab() == MasterLauncherTab::General);
    VJ_CHECK(model.set_active_tab(MasterLauncherTab::Profiles));
    VJ_CHECK(model.next_tab() == MasterLauncherTab::Onboarding);
    VJ_CHECK(!model.set_active_tab(MasterLauncherTab::Count));

    VJ_CHECK(model.set_locale("en_US"));
    VJ_CHECK(model.active_locale() == "en_US");
    VJ_CHECK(VjHostLauncherMasterModel::tab_label(MasterLauncherTab::GraphicsDiag, "en_US") == "Graphics & VRAM");
    VJ_CHECK(model.set_locale("ja_JP"));
    VJ_CHECK(VjHostLauncherMasterModel::tab_label(MasterLauncherTab::SaveSlots, "ja_JP") == "メモリーカード");
    VJ_CHECK(!model.set_locale("xx_XX"));
    VJ_CHECK(model.set_locale("zh_CN"));

    // 3. Synthetic ISO file validation & onboarding stepper
    const std::filesystem::path tmp_root =
        std::filesystem::temp_directory_path() / "vj_master_model_test_w32";
    std::error_code ec;
    std::filesystem::remove_all(tmp_root, ec);
    std::filesystem::create_directories(tmp_root, ec);

    const std::filesystem::path iso_file = tmp_root / "synthetic_gvfj08.bin";
    const auto valid_hdr = make_synthetic_gc_header("GVFJ08", true);
    VJ_CHECK(write_bytes_closed(iso_file, valid_hdr));

    // Before ISO validation, launch must be blocked
    const auto pre_ready = model.evaluate_launch_readiness();
    VJ_CHECK(!pre_ready.can_launch);
    VJ_CHECK(!pre_ready.iso_valid);

    // Invalid header bytes rejected
    const auto bad_hdr = make_synthetic_gc_header("BADG99", false);
    const auto bad_probe = model.validate_iso_header_bytes(bad_hdr, "bad.bin");
    VJ_CHECK(!bad_probe.is_supported_vj);

    // Valid ISO file accepted
    const auto good_probe = model.validate_iso_file(iso_file);
    VJ_CHECK(good_probe.valid_gc_magic);
    VJ_CHECK(good_probe.is_supported_vj);
    VJ_CHECK(model.active_game_id() == "GVFJ08");
    VJ_CHECK(!model.active_region_badge().empty());

    // Advance onboarding Step 1 -> Step 2 -> Step 3 -> General tab
    VJ_CHECK(model.advance_onboarding());
    VJ_CHECK(model.first_run_wizard().current_step() == WizardStep::Step2DisplayBackend);

    WizardDisplaySettings disp{};
    disp.width           = 2560u;
    disp.height          = 1440u;
    disp.efb_scale       = 4u;
    disp.backend         = WizardBackendChoice::Vulkan13;
    disp.widescreen_16x9 = true;
    model.first_run_wizard().set_display_settings(disp);

    VJ_CHECK(model.advance_onboarding());
    VJ_CHECK(model.first_run_wizard().current_step() == WizardStep::Step3ControlsLanguage);

    WizardControlsLanguage ctrl{};
    ctrl.input_preset = WizardInputPreset::KeyboardDefault;
    ctrl.ui_locale    = "en_US";
    model.first_run_wizard().set_controls_language(ctrl);

    VJ_CHECK(model.advance_onboarding());
    VJ_CHECK(model.active_tab() == MasterLauncherTab::General);
    VJ_CHECK(model.is_onboarding_complete());
    VJ_CHECK(model.keyboard_hints().device_mode() == KeyHintDeviceMode::Keyboard);

    // 4. Graphics diagnostics binding
    GfxDiagAdapterInfo gpu{};
    gpu.adapter_index      = 0u;
    gpu.adapter_name       = "Synthetic Comic GPU 8GB";
    gpu.vendor_name        = "SyntheticVendor";
    gpu.dedicated_vram_mib = 8192ull;
    gpu.supports_vulkan_13 = true;
    gpu.supports_d3d11_fl11 = true;
    model.gfx_diag().set_adapters({gpu});
    VJ_CHECK(model.gfx_diag().adapter_count() == 1u);

    // 5. Mod reorder & enable toggle
    ModPrevEntry mod_a{"mod_cel", "Cel Outline Tweaks", "1.1.0", true, 0};
    ModPrevEntry mod_b{"mod_hud", "HD Comic HUD", "2.0.0", true, 0};
    VJ_CHECK(model.add_mod(mod_a));
    VJ_CHECK(model.add_mod(mod_b));
    VJ_CHECK(model.select_mod_index(1u));
    VJ_CHECK(model.move_selected_mod_up());
    VJ_CHECK(model.mod_preview().mods().front().id == "mod_hud");
    VJ_CHECK(model.toggle_selected_mod_enabled());
    VJ_CHECK(model.mod_preview().enabled_mod_count() == 1u);

    // 6. Save slot inspect
    const std::filesystem::path slot_a = tmp_root / "slot_a";
    const std::filesystem::path slot_b = tmp_root / "slot_b";
    std::filesystem::create_directories(slot_a, ec);
    std::filesystem::create_directories(slot_b, ec);
    const std::vector<uint8_t> payload = {0x56u, 0x4Au, 0x01u, 0x02u, 0x03u, 0x04u};
    const auto framed = VjLauncherSaveSlotPanel::encode_framed_save(payload);
    VJ_CHECK(write_bytes_closed(slot_a / "vj_slot01.gci", framed));
    model.configure_save_directories(slot_a, slot_b);
    VJ_CHECK(model.refresh_save_slots());
    VJ_CHECK(model.save_slots().active_entries().size() == 1u);
    VJ_CHECK(model.corrupt_save_count(SaveCardSlot::SlotA) == 0u);
    model.switch_save_slot(SaveCardSlot::SlotB);
    VJ_CHECK(model.save_slots().active_slot() == SaveCardSlot::SlotB);
    model.switch_save_slot(SaveCardSlot::SlotA);

    // 7. Accessibility toggles
    model.set_subtitle_scale_percent(135u);
    model.set_high_contrast_bubbles(true);
    model.set_contrast_preset(A11yContrastPreset::HighContrastYellowOnBlack);
    model.set_flash_dampen_level(A11yFlashDampenLevel::StrictPhotosensitive);
    model.set_vfx_assist_mode(A11yVfxAssistMode::ToggleSlow);
    model.set_bold_comic_outline(true);
    VJ_CHECK(model.accessibility().preferences().subtitle_scale_percent == 135u);
    VJ_CHECK(model.accessibility().preferences().high_contrast_bubbles);
    VJ_CHECK(model.accessibility().preferences().flash_dampen == A11yFlashDampenLevel::StrictPhotosensitive);

    // 8. Unified readiness & clean template config export
    const auto readiness = model.evaluate_launch_readiness();
    VJ_CHECK(readiness.can_launch);
    VJ_CHECK(readiness.template_clean);

    const auto snap = model.build_snapshot_summary();
    VJ_CHECK(snap.can_launch);
    VJ_CHECK(snap.subtitle_scale_percent == 135u);
    VJ_CHECK(snap.high_contrast_enabled);
    VJ_CHECK(snap.total_mod_count == 2u);

    const std::filesystem::path tmpl_path = tmp_root / "game_settings.template.json";
    std::string write_err;
    VJ_CHECK(model.write_clean_template_config(tmpl_path, write_err));
    VJ_CHECK(write_err.empty());

    std::string exported_text;
    {
        std::ifstream ifs(tmpl_path, std::ios::binary);
        VJ_CHECK(ifs.is_open());
        exported_text.assign(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
        ifs.close();
    }
    VJ_CHECK(exported_text.find("\"iso_path\": \"\"") != std::string::npos);
    VJ_CHECK(exported_text.find("\"dec004_zero_motion\": true") != std::string::npos);

    // Cleanup all temporary files after closing streams
    std::filesystem::remove_all(tmp_root, ec);

    std::cout << "work32 test_host_launcher_master_model: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0 && g_assertions >= 32) ? 0 : 1;
}
