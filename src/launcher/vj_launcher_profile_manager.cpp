#include "vj_launcher_profile_manager.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <unordered_set>

namespace vj::launcher {

namespace {

std::string_view trim_ws(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front())) != 0) {
        sv.remove_prefix(1u);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back())) != 0) {
        sv.remove_suffix(1u);
    }
    return sv;
}

} // namespace

VjLauncherProfileManager::VjLauncherProfileManager() {
    reset_to_builtin_presets();
}

void VjLauncherProfileManager::reset_to_builtin_presets() {
    profiles_.clear();
    profiles_["GVFJ08"] = make_default_preset("GVFJ08");
    profiles_["GVFE08"] = make_default_preset("GVFE08");
    profiles_["GVFP08"] = make_default_preset("GVFP08");
}

bool VjLauncherProfileManager::is_supported_game_id(std::string_view game_id) noexcept {
    const std::string norm = normalize_game_id(game_id);
    return norm == "GVFJ08" || norm == "GVFE08" || norm == "GVFP08";
}

LauncherProfile VjLauncherProfileManager::make_default_preset(std::string_view game_id) {
    const std::string norm = normalize_game_id(game_id);
    LauncherProfile p{};
    p.game_id = is_supported_game_id(norm) ? norm : std::string("GVFJ08");
    p.preferred_tab = LauncherSubpanelTab::General;
    p.config = vj::RuntimeConfig{};
    p.config.iso_path.clear(); // Never embed local ISO paths in default presets

    if (p.game_id == "GVFJ08") {
        p.region_label               = "NTSC-J (Revival / Sweet Mode)";
        p.sweet_mode_default         = true;
        p.config.language            = vj::GameLanguage::SimplifiedChinese;
        p.config.locale_overlay_path = "assets/locales/zh_CN.json";
        p.config.enable_hd_chinese_font = true;
    } else if (p.game_id == "GVFE08") {
        p.region_label               = "NTSC-U (North America)";
        p.sweet_mode_default         = false;
        p.config.language            = vj::GameLanguage::English;
        p.config.locale_overlay_path = "assets/locales/en_US.json";
        p.config.enable_hd_chinese_font = false;
    } else {
        p.region_label               = "PAL (Europe 50/60Hz)";
        p.sweet_mode_default         = false;
        p.config.language            = vj::GameLanguage::English;
        p.config.locale_overlay_path = "assets/locales/en_US.json";
        p.config.enable_hd_chinese_font = false;
    }

    p.config.sanitize();
    return p;
}

bool VjLauncherProfileManager::has_profile(std::string_view game_id) const {
    return profiles_.find(normalize_game_id(game_id)) != profiles_.end();
}

const LauncherProfile* VjLauncherProfileManager::find_profile(std::string_view game_id) const noexcept {
    const auto it = profiles_.find(normalize_game_id(game_id));
    return (it != profiles_.end()) ? &it->second : nullptr;
}

LauncherProfile VjLauncherProfileManager::get_or_default_profile(std::string_view game_id) const {
    if (const LauncherProfile* existing = find_profile(game_id); existing != nullptr) {
        return *existing;
    }
    return make_default_preset(game_id);
}

ProfileValidationResult VjLauncherProfileManager::validate_profile(
    const LauncherProfile& profile,
    const VjLauncherSubpanelsBridge* subpanels
) {
    ProfileValidationResult res{};
    res.ok = true;

    if (!is_supported_game_id(profile.game_id)) {
        res.ok = false;
        res.errors.push_back("unsupported_game_id: " + profile.game_id);
    }

    // Check for duplicate non-zero GameCube button bindings on RuntimeConfig.
    const std::array<std::pair<const char*, int>, 8> binds = {{
        {"bind_gc_a",     profile.config.bind_gc_a},
        {"bind_gc_b",     profile.config.bind_gc_b},
        {"bind_gc_x",     profile.config.bind_gc_x},
        {"bind_gc_y",     profile.config.bind_gc_y},
        {"bind_gc_l",     profile.config.bind_gc_l},
        {"bind_gc_r",     profile.config.bind_gc_r},
        {"bind_gc_z",     profile.config.bind_gc_z},
        {"bind_gc_start", profile.config.bind_gc_start}
    }};

    std::unordered_set<int> used_sources{};
    for (const auto& [name, src] : binds) {
        if (src == static_cast<int>(vj::XboxInputSource::None)) {
            continue;
        }
        if (!used_sources.insert(src).second) {
            res.ok = false;
            res.errors.push_back(std::string("duplicate_input_binding: ") + name);
        }
    }

    if (subpanels != nullptr) {
        const SubpanelSyncResult sync = subpanels->validate_and_serialize_json();
        if (!sync.ok || sync.has_input_conflicts) {
            res.ok = false;
            res.errors.push_back(sync.error.empty() ? "subpanel_input_conflict" : sync.error);
        }
    }

    return res;
}

ProfileValidationResult VjLauncherProfileManager::upsert_profile(const LauncherProfile& profile) {
    LauncherProfile clean = profile;
    clean.game_id = normalize_game_id(profile.game_id);
    clean.config.sanitize();

    const ProfileValidationResult val = validate_profile(clean, nullptr);
    if (!val.ok) {
        return val;
    }

    profiles_[clean.game_id] = std::move(clean);
    return val;
}

ProfileExportResult VjLauncherProfileManager::export_profile_json(
    std::string_view game_id,
    bool as_template,
    const VjLauncherSubpanelsBridge* subpanels
) const {
    ProfileExportResult out{};
    LauncherProfile p = get_or_default_profile(game_id);
    p.config.sanitize();

    const ProfileValidationResult val = validate_profile(p, subpanels);
    if (!val.ok) {
        out.ok    = false;
        out.error = val.errors.empty() ? "validation_failed" : val.errors.front();
        return out;
    }

    // Template exports strictly clear iso_path to prevent local path leakage.
    const std::string exported_iso_path = as_template ? std::string{} : p.config.iso_path;

    std::string j;
    j.reserve(1024u);
    j += "{";
    j += "\"game_id\":\"" + json_escape(p.game_id) + "\"";
    j += ",\"region_label\":\"" + json_escape(p.region_label) + "\"";
    j += ",\"sweet_mode_default\":";
    j += p.sweet_mode_default ? "true" : "false";
    j += ",\"preferred_tab\":\"" + json_escape(VjLauncherSubpanelsBridge::tab_name(p.preferred_tab)) + "\"";
    j += ",\"iso_path\":\"" + json_escape(exported_iso_path) + "\"";
    j += ",\"locale_overlay_path\":\"" + json_escape(p.config.locale_overlay_path) + "\"";
    j += ",\"render_width\":" + std::to_string(p.config.render_width);
    j += ",\"render_height\":" + std::to_string(p.config.render_height);
    j += ",\"internal_scale_factor\":" + std::to_string(p.config.internal_scale_factor);
    j += ",\"backend\":" + std::to_string(static_cast<int>(p.config.backend));
    j += ",\"window_mode\":" + std::to_string(static_cast<int>(p.config.window_mode));
    j += ",\"language\":" + std::to_string(static_cast<int>(p.config.language));
    j += ",\"enable_hd_chinese_font\":";
    j += p.config.enable_hd_chinese_font ? "true" : "false";
    j += ",\"vsync\":";
    j += p.config.vsync ? "true" : "false";
    j += ",\"bind_gc_a\":" + std::to_string(p.config.bind_gc_a);
    j += ",\"bind_gc_b\":" + std::to_string(p.config.bind_gc_b);
    j += ",\"bind_gc_x\":" + std::to_string(p.config.bind_gc_x);
    j += ",\"bind_gc_y\":" + std::to_string(p.config.bind_gc_y);
    j += ",\"bind_gc_l\":" + std::to_string(p.config.bind_gc_l);
    j += ",\"bind_gc_r\":" + std::to_string(p.config.bind_gc_r);
    j += ",\"bind_gc_z\":" + std::to_string(p.config.bind_gc_z);
    j += ",\"bind_gc_start\":" + std::to_string(p.config.bind_gc_start);
    j += "}";

    out.ok   = true;
    out.json = std::move(j);
    return out;
}

bool VjLauncherProfileManager::parse_profile_json(
    std::string_view json_text,
    LauncherProfile& out_profile,
    std::string& out_err
) {
    std::string gid{};
    if (!extract_string_field(json_text, "game_id", gid) || !is_supported_game_id(gid)) {
        out_err = "missing_or_unsupported_game_id";
        return false;
    }

    LauncherProfile p = make_default_preset(gid);
    (void)extract_string_field(json_text, "region_label", p.region_label);
    (void)extract_bool_field(json_text, "sweet_mode_default", p.sweet_mode_default);

    std::string tab_str{};
    if (extract_string_field(json_text, "preferred_tab", tab_str)) {
        p.preferred_tab = VjLauncherSubpanelsBridge::parse_tab_name(tab_str);
    }

    (void)extract_string_field(json_text, "iso_path", p.config.iso_path);
    (void)extract_string_field(json_text, "locale_overlay_path", p.config.locale_overlay_path);

    uint32_t uval = 0u;
    int32_t ival = 0;
    bool bval = false;

    if (extract_u32_field(json_text, "render_width", uval))          p.config.render_width = uval;
    if (extract_u32_field(json_text, "render_height", uval))         p.config.render_height = uval;
    if (extract_u32_field(json_text, "internal_scale_factor", uval)) p.config.internal_scale_factor = uval;
    if (extract_i32_field(json_text, "backend", ival))               p.config.backend = vj::RuntimeConfig::sanitize_backend(ival);
    if (extract_i32_field(json_text, "window_mode", ival))           p.config.window_mode = vj::RuntimeConfig::sanitize_window_mode(ival);
    if (extract_i32_field(json_text, "language", ival))              p.config.language = vj::RuntimeConfig::sanitize_language(ival);
    if (extract_bool_field(json_text, "enable_hd_chinese_font", bval)) p.config.enable_hd_chinese_font = bval;
    if (extract_bool_field(json_text, "vsync", bval))                p.config.vsync = bval;

    if (extract_i32_field(json_text, "bind_gc_a", ival))     p.config.bind_gc_a = ival;
    if (extract_i32_field(json_text, "bind_gc_b", ival))     p.config.bind_gc_b = ival;
    if (extract_i32_field(json_text, "bind_gc_x", ival))     p.config.bind_gc_x = ival;
    if (extract_i32_field(json_text, "bind_gc_y", ival))     p.config.bind_gc_y = ival;
    if (extract_i32_field(json_text, "bind_gc_l", ival))     p.config.bind_gc_l = ival;
    if (extract_i32_field(json_text, "bind_gc_r", ival))     p.config.bind_gc_r = ival;
    if (extract_i32_field(json_text, "bind_gc_z", ival))     p.config.bind_gc_z = ival;
    if (extract_i32_field(json_text, "bind_gc_start", ival)) p.config.bind_gc_start = ival;

    p.config.sanitize();
    const ProfileValidationResult val = validate_profile(p, nullptr);
    if (!val.ok) {
        out_err = val.errors.empty() ? "invalid_profile" : val.errors.front();
        return false;
    }

    out_profile = std::move(p);
    out_err.clear();
    return true;
}

bool VjLauncherProfileManager::save_profile_file(
    std::string_view game_id,
    const std::filesystem::path& file_path,
    bool as_template,
    std::string& out_err,
    const VjLauncherSubpanelsBridge* subpanels
) const {
    const ProfileExportResult exp = export_profile_json(game_id, as_template, subpanels);
    if (!exp.ok) {
        out_err = exp.error;
        return false;
    }

    std::error_code ec{};
    if (file_path.has_parent_path()) {
        std::filesystem::create_directories(file_path.parent_path(), ec);
        if (ec) {
            out_err = "create_directories_failed";
            return false;
        }
    }

    {
        std::ofstream ofs(file_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            out_err = "open_for_write_failed";
            return false;
        }
        ofs.write(exp.json.data(), static_cast<std::streamsize>(exp.json.size()));
        ofs.flush();
        if (!ofs.good()) {
            out_err = "write_failed";
            return false;
        }
    }

    out_err.clear();
    return true;
}

bool VjLauncherProfileManager::load_profile_file(
    const std::filesystem::path& file_path,
    LauncherProfile& out_profile,
    std::string& out_err
) {
    std::string content{};
    {
        std::ifstream ifs(file_path, std::ios::binary);
        if (!ifs.is_open()) {
            out_err = "open_for_read_failed";
            return false;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        content = oss.str();
    }

    if (!parse_profile_json(content, out_profile, out_err)) {
        return false;
    }

    profiles_[out_profile.game_id] = out_profile;
    return true;
}

std::vector<std::string> VjLauncherProfileManager::list_profile_game_ids() const {
    std::vector<std::string> ids{};
    ids.reserve(profiles_.size());
    for (const auto& kv : profiles_) {
        ids.push_back(kv.first);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::string VjLauncherProfileManager::normalize_game_id(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (const char ch : raw) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ch))));
    }
    return out;
}

std::string VjLauncherProfileManager::json_escape(std::string_view raw) {
    std::string escaped;
    escaped.reserve(raw.size() + 8u);
    for (const char ch : raw) {
        switch (ch) {
            case '\"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default:   escaped.push_back(ch); break;
        }
    }
    return escaped;
}

bool VjLauncherProfileManager::extract_raw_field(
    std::string_view json,
    std::string_view key,
    std::string& out_raw
) {
    const std::string pat = "\"" + std::string(key) + "\"";
    const size_t kpos = json.find(pat);
    if (kpos == std::string_view::npos) {
        return false;
    }
    size_t pos = json.find(':', kpos + pat.size());
    if (pos == std::string_view::npos) {
        return false;
    }
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos])) != 0) {
        ++pos;
    }
    if (pos >= json.size()) {
        return false;
    }

    const size_t start = pos;
    if (json[pos] == '"') {
        ++pos;
        while (pos < json.size()) {
            if (json[pos] == '\\' && pos + 1u < json.size()) {
                pos += 2u;
                continue;
            }
            if (json[pos] == '"') {
                ++pos;
                break;
            }
            ++pos;
        }
    } else {
        while (pos < json.size() && json[pos] != ',' && json[pos] != '}') {
            ++pos;
        }
    }
    out_raw = std::string(trim_ws(json.substr(start, pos - start)));
    return !out_raw.empty();
}

bool VjLauncherProfileManager::extract_string_field(
    std::string_view json,
    std::string_view key,
    std::string& out_str
) {
    std::string raw{};
    if (!extract_raw_field(json, key, raw) || raw.size() < 2u || raw.front() != '"' || raw.back() != '"') {
        return false;
    }
    std::string unescaped;
    unescaped.reserve(raw.size() - 2u);
    for (size_t i = 1u; i + 1u < raw.size(); ++i) {
        if (raw[i] == '\\' && i + 2u < raw.size()) {
            ++i;
            unescaped.push_back(raw[i]);
        } else {
            unescaped.push_back(raw[i]);
        }
    }
    out_str = std::move(unescaped);
    return true;
}

bool VjLauncherProfileManager::extract_i32_field(
    std::string_view json,
    std::string_view key,
    int32_t& out_val
) {
    std::string raw{};
    if (!extract_raw_field(json, key, raw)) {
        return false;
    }
    char* end_ptr = nullptr;
    const long v = std::strtol(raw.c_str(), &end_ptr, 10);
    if (end_ptr == nullptr || end_ptr == raw.c_str() || *end_ptr != '\0') {
        return false;
    }
    out_val = static_cast<int32_t>(v);
    return true;
}

bool VjLauncherProfileManager::extract_u32_field(
    std::string_view json,
    std::string_view key,
    uint32_t& out_val
) {
    std::string raw{};
    if (!extract_raw_field(json, key, raw) || raw.front() == '-') {
        return false;
    }
    char* end_ptr = nullptr;
    const unsigned long v = std::strtoul(raw.c_str(), &end_ptr, 10);
    if (end_ptr == nullptr || end_ptr == raw.c_str() || *end_ptr != '\0') {
        return false;
    }
    out_val = static_cast<uint32_t>(v);
    return true;
}

bool VjLauncherProfileManager::extract_bool_field(
    std::string_view json,
    std::string_view key,
    bool& out_val
) {
    std::string raw{};
    if (!extract_raw_field(json, key, raw)) {
        return false;
    }
    if (raw == "true") {
        out_val = true;
        return true;
    }
    if (raw == "false") {
        out_val = false;
        return true;
    }
    return false;
}

} // namespace vj::launcher
