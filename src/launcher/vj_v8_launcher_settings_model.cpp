#include "vj_v8_launcher_settings_model.hpp"

#include <cctype>
#include <fstream>
#include <sstream>

namespace vj {

VjV8LauncherSettings VjV8LauncherSettingsModel::make_clean_defaults() {
    VjV8LauncherSettings s{};
    s.iso_path.clear(); // Rule 1: clean default iso_path == ""
    return s;
}

VjV8SettingsValidationResult VjV8LauncherSettingsModel::validate(const VjV8LauncherSettings& s) {
    VjV8SettingsValidationResult res{};
    if (s.resolution_scale < 1u || s.resolution_scale > 4u) {
        res.valid = false;
        res.errors.emplace_back("resolution_scale must be within 1..4");
    }
    if (s.fps_lock != 60u) {
        res.valid = false;
        res.errors.emplace_back("fps_lock must be 60 for GVFJ08 deterministic timing");
    }
    return res;
}

const char* VjV8LauncherSettingsModel::backend_to_str(VjV8RenderBackend b) noexcept {
    return (b == VjV8RenderBackend::D3D11) ? "d3d11" : "vulkan";
}

const char* VjV8LauncherSettingsModel::aspect_to_str(VjV8AspectMode a) noexcept {
    switch (a) {
        case VjV8AspectMode::Aspect4x3: return "4:3";
        case VjV8AspectMode::Aspect21x9: return "21:9";
        case VjV8AspectMode::Aspect16x9:
        default: return "16:9";
    }
}

const char* VjV8LauncherSettingsModel::preset_to_str(VjV8InputPreset p) noexcept {
    switch (p) {
        case VjV8InputPreset::GameCubeClassicGamepad: return "GameCubeClassicGamepad";
        case VjV8InputPreset::ModernActionGamepad: return "ModernActionGamepad";
        case VjV8InputPreset::KeyboardArrowClassic: return "KeyboardArrowClassic";
        case VjV8InputPreset::KeyboardActionWASD:
        default: return "KeyboardActionWASD";
    }
}

const char* VjV8LauncherSettingsModel::locale_to_str(VjV8LocaleCode l) noexcept {
    switch (l) {
        case VjV8LocaleCode::EnUS: return "en-US";
        case VjV8LocaleCode::JaJP: return "ja-JP";
        case VjV8LocaleCode::ZhCN:
        default: return "zh-CN";
    }
}

std::string VjV8LauncherSettingsModel::escape_json(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        if (c == '\\') {
            out += "\\\\";
        } else if (c == '"') {
            out += "\\\"";
        } else if (c == '\n') {
            out += "\\n";
        } else {
            out.push_back(c);
        }
    }
    return out;
}

std::string VjV8LauncherSettingsModel::to_json(const VjV8LauncherSettings& s) {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"schema_version\": \"8.0\",\n"
        << "  \"backend\": \"" << backend_to_str(s.backend) << "\",\n"
        << "  \"aspect\": \"" << aspect_to_str(s.aspect) << "\",\n"
        << "  \"resolution_scale\": " << s.resolution_scale << ",\n"
        << "  \"fxaa_enabled\": " << (s.fxaa_enabled ? "true" : "false") << ",\n"
        << "  \"fps_lock\": " << s.fps_lock << ",\n"
        << "  \"input_preset\": \"" << preset_to_str(s.input_preset) << "\",\n"
        << "  \"playability_guard_opt_in\": " << (s.playability_guard_opt_in ? "true" : "false") << ",\n"
        << "  \"locale\": \"" << locale_to_str(s.locale) << "\",\n"
        << "  \"iso_path\": \"" << escape_json(s.iso_path) << "\"\n"
        << "}\n";
    return oss.str();
}

bool VjV8LauncherSettingsModel::extract_string_field(const std::string& json, const std::string& key, std::string& out_val) {
    const std::string token = "\"" + key + "\"";
    const size_t pos = json.find(token);
    if (pos == std::string::npos) {
        return false;
    }
    const size_t colon = json.find(':', pos + token.size());
    if (colon == std::string::npos) {
        return false;
    }
    const size_t q1 = json.find('"', colon + 1u);
    if (q1 == std::string::npos) {
        return false;
    }
    std::string val;
    bool escaped = false;
    for (size_t i = q1 + 1u; i < json.size(); ++i) {
        const char c = json[i];
        if (escaped) {
            val.push_back(c);
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (c == '"') {
            out_val = val;
            return true;
        }
        val.push_back(c);
    }
    return false;
}

bool VjV8LauncherSettingsModel::extract_uint_field(const std::string& json, const std::string& key, uint32_t& out_val) {
    const std::string token = "\"" + key + "\"";
    const size_t pos = json.find(token);
    if (pos == std::string::npos) {
        return false;
    }
    const size_t colon = json.find(':', pos + token.size());
    if (colon == std::string::npos) {
        return false;
    }
    size_t i = colon + 1u;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i])) != 0) {
        ++i;
    }
    if (i >= json.size() || std::isdigit(static_cast<unsigned char>(json[i])) == 0) {
        return false;
    }
    uint32_t v = 0u;
    while (i < json.size() && std::isdigit(static_cast<unsigned char>(json[i])) != 0) {
        v = v * 10u + static_cast<uint32_t>(json[i] - '0');
        ++i;
    }
    out_val = v;
    return true;
}

bool VjV8LauncherSettingsModel::extract_bool_field(const std::string& json, const std::string& key, bool& out_val) {
    const std::string token = "\"" + key + "\"";
    const size_t pos = json.find(token);
    if (pos == std::string::npos) {
        return false;
    }
    const size_t colon = json.find(':', pos + token.size());
    if (colon == std::string::npos) {
        return false;
    }
    size_t i = colon + 1u;
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i])) != 0) {
        ++i;
    }
    if (json.compare(i, 4u, "true") == 0) {
        out_val = true;
        return true;
    }
    if (json.compare(i, 5u, "false") == 0) {
        out_val = false;
        return true;
    }
    return false;
}

bool VjV8LauncherSettingsModel::from_json(const std::string& json_text, VjV8LauncherSettings& out) {
    VjV8LauncherSettings parsed = make_clean_defaults();
    std::string s_val;
    if (extract_string_field(json_text, "backend", s_val)) {
        if (s_val == "d3d11") {
            parsed.backend = VjV8RenderBackend::D3D11;
        } else if (s_val == "vulkan") {
            parsed.backend = VjV8RenderBackend::Vulkan13;
        } else {
            return false;
        }
    }
    if (extract_string_field(json_text, "aspect", s_val)) {
        if (s_val == "4:3") {
            parsed.aspect = VjV8AspectMode::Aspect4x3;
        } else if (s_val == "16:9") {
            parsed.aspect = VjV8AspectMode::Aspect16x9;
        } else if (s_val == "21:9") {
            parsed.aspect = VjV8AspectMode::Aspect21x9;
        } else {
            return false;
        }
    }
    if (extract_string_field(json_text, "input_preset", s_val)) {
        if (s_val == "GameCubeClassicGamepad") {
            parsed.input_preset = VjV8InputPreset::GameCubeClassicGamepad;
        } else if (s_val == "ModernActionGamepad") {
            parsed.input_preset = VjV8InputPreset::ModernActionGamepad;
        } else if (s_val == "KeyboardArrowClassic") {
            parsed.input_preset = VjV8InputPreset::KeyboardArrowClassic;
        } else if (s_val == "KeyboardActionWASD") {
            parsed.input_preset = VjV8InputPreset::KeyboardActionWASD;
        } else {
            return false;
        }
    }
    if (extract_string_field(json_text, "locale", s_val)) {
        if (s_val == "zh-CN") {
            parsed.locale = VjV8LocaleCode::ZhCN;
        } else if (s_val == "en-US") {
            parsed.locale = VjV8LocaleCode::EnUS;
        } else if (s_val == "ja-JP") {
            parsed.locale = VjV8LocaleCode::JaJP;
        } else {
            return false;
        }
    }
    (void)extract_uint_field(json_text, "resolution_scale", parsed.resolution_scale);
    (void)extract_bool_field(json_text, "fxaa_enabled", parsed.fxaa_enabled);
    (void)extract_uint_field(json_text, "fps_lock", parsed.fps_lock);
    (void)extract_bool_field(json_text, "playability_guard_opt_in", parsed.playability_guard_opt_in);
    (void)extract_string_field(json_text, "iso_path", parsed.iso_path);

    if (!validate(parsed).valid) {
        return false;
    }
    out = parsed;
    return true;
}

bool VjV8LauncherSettingsModel::save_to_file(const std::string& file_path, const VjV8LauncherSettings& s) {
    if (!validate(s).valid) {
        return false;
    }
    const std::string content = to_json(s);
    std::ofstream ofs(file_path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    return ofs.good();
}

bool VjV8LauncherSettingsModel::load_from_file(const std::string& file_path, VjV8LauncherSettings& out) {
    std::string content;
    {
        std::ifstream ifs(file_path, std::ios::binary);
        if (!ifs.is_open()) {
            return false;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        content = oss.str();
    }
    return from_json(content, out);
}

} // namespace vj
