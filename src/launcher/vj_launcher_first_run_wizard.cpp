#include "vj_launcher_first_run_wizard.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>

namespace vj::launcher {

namespace {

uint32_t read_u32_be(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}

} // namespace

void VjLauncherFirstRunWizard::reset() noexcept {
    step_ = WizardStep::Step1SelectLegalIso;
    iso_ = WizardIsoValidation{};
    display_ = WizardDisplaySettings{};
    controls_ = WizardControlsLanguage{};
}

std::string VjLauncherFirstRunWizard::step_title(WizardStep step) {
    switch (step) {
        case WizardStep::Step1SelectLegalIso:   return "Step 1: Select Legal ISO";
        case WizardStep::Step2DisplayBackend:   return "Step 2: Display & Backend";
        case WizardStep::Step3ControlsLanguage: return "Step 3: Controls & Language";
    }
    return "Step 1: Select Legal ISO";
}

WizardIsoValidation VjLauncherFirstRunWizard::probe_iso_header_bytes(
    std::span<const uint8_t> header_bytes,
    std::string iso_path_display) {
    WizardIsoValidation res{};
    res.iso_path = std::move(iso_path_display);

    if (header_bytes.size() < 32u) {
        res.valid = false;
        res.error_message = "ISO header shorter than 32 bytes.";
        return res;
    }

    const uint32_t magic = read_u32_be(header_bytes.data() + 28u);
    if (magic != kGcDiscMagicWord) {
        res.valid = false;
        res.error_message = "Missing GameCube disc magic word at offset 0x1C.";
        return res;
    }

    std::string gid(6u, '\0');
    for (std::size_t i = 0u; i < 6u; ++i) {
        gid[i] = static_cast<char>(header_bytes[i]);
    }
    res.game_id = gid;

    if (gid == "GVFJ08") {
        res.valid = true;
        res.region_label = "NTSC-J (Revival / Sweet Mode)";
        res.sweet_mode_detected = true;
    } else if (gid == "GVFE08") {
        res.valid = true;
        res.region_label = "NTSC-U (North America)";
        res.sweet_mode_detected = false;
    } else if (gid == "GVFP08") {
        res.valid = true;
        res.region_label = "PAL (Europe)";
        res.sweet_mode_detected = false;
    } else {
        res.valid = false;
        res.error_message = "Unsupported GameID (expected GVFJ08, GVFE08, or GVFP08).";
    }

    return res;
}

WizardIsoValidation VjLauncherFirstRunWizard::select_and_validate_iso_file(
    const std::filesystem::path& iso_path) {
    std::array<uint8_t, 32> header{};
    bool read_ok = false;

    {
        std::ifstream ifs(iso_path, std::ios::binary);
        if (ifs.is_open()) {
            ifs.read(reinterpret_cast<char*>(header.data()),
                     static_cast<std::streamsize>(header.size()));
            read_ok = (ifs.gcount() == static_cast<std::streamsize>(header.size()));
        }
    } // stream strictly closed on scope exit

    if (!read_ok) {
        iso_ = WizardIsoValidation{};
        iso_.iso_path = iso_path.string();
        iso_.valid = false;
        iso_.error_message = "Unable to read 32-byte GameCube disc header from file.";
        step_ = WizardStep::Step1SelectLegalIso;
        return iso_;
    }

    iso_ = probe_iso_header_bytes(header, iso_path.string());
    if (!iso_.valid) {
        step_ = WizardStep::Step1SelectLegalIso;
    }
    return iso_;
}

void VjLauncherFirstRunWizard::clear_iso_selection() noexcept {
    iso_ = WizardIsoValidation{};
    step_ = WizardStep::Step1SelectLegalIso;
}

void VjLauncherFirstRunWizard::set_display_settings(const WizardDisplaySettings& settings) noexcept {
    display_.width = std::clamp<uint32_t>(settings.width, 640u, 7680u);
    display_.height = std::clamp<uint32_t>(settings.height, 480u, 4320u);
    display_.efb_scale = std::clamp<uint32_t>(settings.efb_scale, 1u, 6u);
    display_.backend = settings.backend;
    display_.widescreen_16x9 = settings.widescreen_16x9;
}

bool VjLauncherFirstRunWizard::is_supported_locale(std::string_view loc) noexcept {
    return (loc == "zh_CN" || loc == "en_US" || loc == "ja_JP");
}

void VjLauncherFirstRunWizard::set_controls_language(const WizardControlsLanguage& settings) {
    controls_.input_preset = settings.input_preset;
    controls_.ui_locale = is_supported_locale(settings.ui_locale) ? settings.ui_locale : "zh_CN";
}

bool VjLauncherFirstRunWizard::can_advance() const noexcept {
    if (step_ == WizardStep::Step1SelectLegalIso) {
        return iso_.valid;
    }
    if (step_ == WizardStep::Step2DisplayBackend) {
        return iso_.valid;
    }
    return false;
}

bool VjLauncherFirstRunWizard::can_go_back() const noexcept {
    return step_ != WizardStep::Step1SelectLegalIso;
}

bool VjLauncherFirstRunWizard::next_step() noexcept {
    if (!can_advance()) {
        return false;
    }
    if (step_ == WizardStep::Step1SelectLegalIso) {
        step_ = WizardStep::Step2DisplayBackend;
        return true;
    }
    if (step_ == WizardStep::Step2DisplayBackend) {
        step_ = WizardStep::Step3ControlsLanguage;
        return true;
    }
    return false;
}

bool VjLauncherFirstRunWizard::prev_step() noexcept {
    if (step_ == WizardStep::Step3ControlsLanguage) {
        step_ = WizardStep::Step2DisplayBackend;
        return true;
    }
    if (step_ == WizardStep::Step2DisplayBackend) {
        step_ = WizardStep::Step1SelectLegalIso;
        return true;
    }
    return false;
}

bool VjLauncherFirstRunWizard::jump_to_step(WizardStep target) noexcept {
    if (target != WizardStep::Step1SelectLegalIso && !iso_.valid) {
        return false;
    }
    step_ = target;
    return true;
}

bool VjLauncherFirstRunWizard::can_launch() const noexcept {
    return iso_.valid && (step_ == WizardStep::Step3ControlsLanguage);
}

std::string VjLauncherFirstRunWizard::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        switch (c) {
            case '\\': out.append("\\\\"); break;
            case '"':  out.append("\\\""); break;
            case '\n': out.append("\\n");  break;
            case '\r': out.append("\\r");  break;
            case '\t': out.append("\\t");  break;
            default:   out.push_back(c);   break;
        }
    }
    return out;
}

std::string VjLauncherFirstRunWizard::export_game_settings_template_json() const {
    const char* backend_str =
        (display_.backend == WizardBackendChoice::Vulkan13) ? "vulkan" : "d3d11";
    const char* input_str =
        (controls_.input_preset == WizardInputPreset::XInputController) ? "xinput" : "keyboard";

    // Template isolation rule: iso_path is ALWAYS empty "" so local paths never leak to repo templates.
    std::ostringstream oss;
    oss << "{\n"
        << "  \"iso_path\": \"\",\n"
        << "  \"display_width\": " << display_.width << ",\n"
        << "  \"display_height\": " << display_.height << ",\n"
        << "  \"efb_scale\": " << display_.efb_scale << ",\n"
        << "  \"backend\": \"" << backend_str << "\",\n"
        << "  \"widescreen_16x9\": " << (display_.widescreen_16x9 ? "true" : "false") << ",\n"
        << "  \"input_preset\": \"" << input_str << "\",\n"
        << "  \"ui_locale\": \"" << json_escape(controls_.ui_locale) << "\"\n"
        << "}\n";
    return oss.str();
}

std::string VjLauncherFirstRunWizard::export_user_settings_json() const {
    const char* backend_str =
        (display_.backend == WizardBackendChoice::Vulkan13) ? "vulkan" : "d3d11";
    const char* input_str =
        (controls_.input_preset == WizardInputPreset::XInputController) ? "xinput" : "keyboard";

    std::ostringstream oss;
    oss << "{\n"
        << "  \"iso_path\": \"" << json_escape(iso_.valid ? iso_.iso_path : "") << "\",\n"
        << "  \"game_id\": \"" << json_escape(iso_.valid ? iso_.game_id : "") << "\",\n"
        << "  \"display_width\": " << display_.width << ",\n"
        << "  \"display_height\": " << display_.height << ",\n"
        << "  \"efb_scale\": " << display_.efb_scale << ",\n"
        << "  \"backend\": \"" << backend_str << "\",\n"
        << "  \"widescreen_16x9\": " << (display_.widescreen_16x9 ? "true" : "false") << ",\n"
        << "  \"input_preset\": \"" << input_str << "\",\n"
        << "  \"ui_locale\": \"" << json_escape(controls_.ui_locale) << "\"\n"
        << "}\n";
    return oss.str();
}

bool VjLauncherFirstRunWizard::write_template_file(const std::filesystem::path& template_path,
                                                   std::string& out_err) const {
    out_err.clear();
    const std::string data = export_game_settings_template_json();
    {
        std::ofstream ofs(template_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            out_err = "Failed to open game_settings.template.json for writing.";
            return false;
        }
        ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!ofs) {
            out_err = "Failed while writing game_settings.template.json.";
            return false;
        }
        ofs.flush();
    } // stream closed strictly before returning
    return true;
}

} // namespace vj::launcher
