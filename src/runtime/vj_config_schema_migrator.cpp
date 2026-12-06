#include "vj_config_schema_migrator.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace vj::runtime {

namespace {

struct JsonPair {
    std::string key{};
    std::string raw_value{};
};

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        out.push_back(static_cast<char>(std::tolower(uch)));
    }
    return out;
}

std::string normalize_slashes(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        if (ch == '\\') {
            ch = '/';
        }
    }
    return out;
}

bool is_whitespace_only(std::string_view sv) noexcept {
    for (char ch : sv) {
        if (ch != ' ' && ch != '\t' && ch != '\r' && ch != '\n') {
            return false;
        }
    }
    return true;
}

void skip_ws(std::string_view text, size_t& pos) noexcept {
    while (pos < text.size()) {
        const char ch = text[pos];
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            ++pos;
        } else {
            break;
        }
    }
}

bool parse_json_string_literal(std::string_view text, size_t& pos, std::string& out_decoded) {
    if (pos >= text.size() || text[pos] != '"') {
        return false;
    }
    ++pos;
    out_decoded.clear();
    while (pos < text.size()) {
        const char ch = text[pos++];
        if (ch == '"') {
            return true;
        }
        if (ch == '\\') {
            if (pos >= text.size()) {
                return false;
            }
            const char esc = text[pos++];
            switch (esc) {
                case '"':  out_decoded.push_back('"'); break;
                case '\\': out_decoded.push_back('\\'); break;
                case '/':  out_decoded.push_back('/'); break;
                case 'b':  out_decoded.push_back('\b'); break;
                case 'f':  out_decoded.push_back('\f'); break;
                case 'n':  out_decoded.push_back('\n'); break;
                case 'r':  out_decoded.push_back('\r'); break;
                case 't':  out_decoded.push_back('\t'); break;
                default:   out_decoded.push_back(esc); break;
            }
        } else {
            out_decoded.push_back(ch);
        }
    }
    return false;
}

bool skip_json_value(std::string_view text, size_t& pos) {
    skip_ws(text, pos);
    if (pos >= text.size()) {
        return false;
    }
    const char ch = text[pos];
    if (ch == '"') {
        std::string dummy;
        return parse_json_string_literal(text, pos, dummy);
    }
    if (ch == '{' || ch == '[') {
        const char open_ch  = ch;
        const char close_ch = (ch == '{') ? '}' : ']';
        int depth = 0;
        bool in_str = false;
        while (pos < text.size()) {
            const char cur = text[pos++];
            if (in_str) {
                if (cur == '\\') {
                    if (pos >= text.size()) {
                        return false;
                    }
                    ++pos;
                } else if (cur == '"') {
                    in_str = false;
                }
            } else {
                if (cur == '"') {
                    in_str = true;
                } else if (cur == open_ch) {
                    ++depth;
                } else if (cur == close_ch) {
                    --depth;
                    if (depth == 0) {
                        return true;
                    }
                }
            }
        }
        return false;
    }
    // Primitive token (number, true, false, null)
    const size_t start = pos;
    while (pos < text.size()) {
        const char cur = text[pos];
        if (cur == ',' || cur == '}' || cur == ']' ||
            cur == ' ' || cur == '\t' || cur == '\r' || cur == '\n') {
            break;
        }
        ++pos;
    }
    return pos > start;
}

bool parse_top_level_object(std::string_view text, std::vector<JsonPair>& out_pairs, std::string& out_err) {
    out_pairs.clear();
    out_err.clear();

    // Strip optional UTF-8 BOM
    if (text.size() >= 3u &&
        static_cast<unsigned char>(text[0]) == 0xEFu &&
        static_cast<unsigned char>(text[1]) == 0xBBu &&
        static_cast<unsigned char>(text[2]) == 0xBFu) {
        text.remove_prefix(3u);
    }

    size_t pos = 0u;
    skip_ws(text, pos);
    if (pos >= text.size() || text[pos] != '{') {
        out_err = "JSON root must be an object";
        return false;
    }
    ++pos;
    skip_ws(text, pos);
    if (pos < text.size() && text[pos] == '}') {
        ++pos;
        skip_ws(text, pos);
        if (pos != text.size()) {
            out_err = "Unexpected trailing content after JSON object";
            return false;
        }
        return true;
    }

    while (pos < text.size()) {
        skip_ws(text, pos);
        std::string key;
        if (!parse_json_string_literal(text, pos, key)) {
            out_err = "Expected string key in JSON object";
            return false;
        }
        skip_ws(text, pos);
        if (pos >= text.size() || text[pos] != ':') {
            out_err = "Expected ':' after JSON key '" + key + "'";
            return false;
        }
        ++pos;
        skip_ws(text, pos);
        const size_t val_start = pos;
        if (!skip_json_value(text, pos)) {
            out_err = "Malformed JSON value for key '" + key + "'";
            return false;
        }
        const size_t val_end = pos;
        out_pairs.push_back(JsonPair{
            std::move(key),
            std::string(text.substr(val_start, val_end - val_start))
        });

        skip_ws(text, pos);
        if (pos >= text.size()) {
            out_err = "Unterminated JSON object";
            return false;
        }
        if (text[pos] == ',') {
            ++pos;
            continue;
        }
        if (text[pos] == '}') {
            ++pos;
            skip_ws(text, pos);
            if (pos != text.size()) {
                out_err = "Unexpected trailing tokens after closing '}'";
                return false;
            }
            return true;
        }
        out_err = "Expected ',' or '}' in JSON object";
        return false;
    }

    out_err = "Unexpected end of JSON input";
    return false;
}

bool decode_raw_string(std::string_view raw, std::string& out_val) {
    size_t pos = 0u;
    if (!parse_json_string_literal(raw, pos, out_val)) {
        return false;
    }
    skip_ws(raw, pos);
    return pos == raw.size();
}

bool decode_raw_int(std::string_view raw, int& out_val) noexcept {
    int parsed = 0;
    const char* begin = raw.data();
    const char* end   = raw.data() + raw.size();
    const auto res = std::from_chars(begin, end, parsed, 10);
    if (res.ec != std::errc{} || res.ptr != end) {
        return false;
    }
    out_val = parsed;
    return true;
}

bool decode_raw_u32(std::string_view raw, uint32_t& out_val) noexcept {
    uint32_t parsed = 0u;
    const char* begin = raw.data();
    const char* end   = raw.data() + raw.size();
    const auto res = std::from_chars(begin, end, parsed, 10);
    if (res.ec != std::errc{} || res.ptr != end) {
        return false;
    }
    out_val = parsed;
    return true;
}

bool decode_raw_float(std::string_view raw, float& out_val) {
    std::string tmp(raw);
    char* endp = nullptr;
    const float v = std::strtof(tmp.c_str(), &endp);
    if (endp == tmp.c_str() || endp != tmp.c_str() + tmp.size() || !std::isfinite(v)) {
        return false;
    }
    out_val = v;
    return true;
}

bool decode_raw_bool(std::string_view raw, bool& out_val) noexcept {
    if (raw == "true" || raw == "1") {
        out_val = true;
        return true;
    }
    if (raw == "false" || raw == "0") {
        out_val = false;
        return true;
    }
    return false;
}

std::string escape_json_string(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8u);
    for (char c : s) {
        switch (c) {
            case '\\': out += "/"; break;
            case '"':  out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

int parse_backend_token(std::string_view raw, int def_val) {
    int iv = def_val;
    if (decode_raw_int(raw, iv)) {
        return iv;
    }
    std::string s;
    if (decode_raw_string(raw, s)) {
        const std::string low = to_lower_ascii(s);
        if (low == "d3d11" || low == "direct3d11" || low == "dx11") {
            return static_cast<int>(vj::GraphicsBackend::Direct3D11);
        }
        if (low == "opengl" || low == "opengl46" || low == "gl") {
            return static_cast<int>(vj::GraphicsBackend::OpenGL46);
        }
        if (low == "vulkan" || low == "vulkan13" || low == "vk") {
            return static_cast<int>(vj::GraphicsBackend::Vulkan13);
        }
    }
    return def_val;
}

int parse_language_token(std::string_view raw, int def_val) {
    int iv = def_val;
    if (decode_raw_int(raw, iv)) {
        return iv;
    }
    std::string s;
    if (decode_raw_string(raw, s)) {
        const std::string low = to_lower_ascii(s);
        if (low == "ja" || low == "ja_jp" || low == "japanese") return static_cast<int>(vj::GameLanguage::Japanese);
        if (low == "en" || low == "en_us" || low == "english")  return static_cast<int>(vj::GameLanguage::English);
        if (low == "de" || low == "de_de" || low == "german")   return static_cast<int>(vj::GameLanguage::German);
        if (low == "fr" || low == "fr_fr" || low == "french")   return static_cast<int>(vj::GameLanguage::French);
        if (low == "es" || low == "es_es" || low == "spanish")  return static_cast<int>(vj::GameLanguage::Spanish);
        if (low == "it" || low == "it_it" || low == "italian")  return static_cast<int>(vj::GameLanguage::Italian);
        if (low == "zh" || low == "zh_cn" || low == "chinese")  return static_cast<int>(vj::GameLanguage::SimplifiedChinese);
    }
    return def_val;
}

const std::unordered_set<std::string>& canonical_key_set() {
    static const std::unordered_set<std::string> kCanonical = {
        "schema_version",
        "runtime_mode", "iso_path", "locale_overlay_path", "save_dir",
        "backend", "render_width", "render_height", "internal_scale_factor",
        "window_mode", "msaa_mode", "enable_fxaa", "anisotropic_filtering",
        "aspect_ratio", "remove_cinesco_bars", "disable_copy_deflicker",
        "vsync", "brightness", "limit_fps_60",
        "audio_volume", "audio_muted", "language", "enable_hd_chinese_font",
        "enable_xinput", "controller_index", "control_scheme_preset",
        "left_stick_deadzone", "right_stick_deadzone", "trigger_threshold",
        "enable_vibration", "vibration_strength",
        "bind_gc_a", "bind_gc_b", "bind_gc_x", "bind_gc_y",
        "bind_gc_l", "bind_gc_r", "bind_gc_z", "bind_gc_start", "bind_guide_target",
        "skip_launcher_gui", "cheat_god_mode", "cheat_infinite_energy",
        "cheat_infinite_credits", "cheat_unlock_all",
        "log_dir", "log_level", "log_max_file_mb", "log_max_total_mb", "log_max_files"
    };
    return kCanonical;
}

const std::unordered_set<std::string>& legacy_v1_key_set() {
    static const std::unordered_set<std::string> kV1 = {
        "iso", "disc_path", "efb_scale", "widescreen", "aa_mode", "aniso",
        "gfx_backend", "lang", "fps_limit", "volume", "muted",
        "xinput_enabled", "rumble", "deadzone_l", "deadzone_r",
        "god_mode", "inf_energy", "inf_credits", "unlock_all", "skip_launcher"
    };
    return kV1;
}

const std::unordered_set<std::string>& legacy_v2_key_set() {
    static const std::unordered_set<std::string> kV2 = {
        "resolution_w", "resolution_h", "scale_factor", "fxaa",
        "cinesco_crop", "copy_deflicker_off", "hd_font", "log_max_mb"
    };
    return kV2;
}

} // namespace

bool VjConfigSchemaMigrator::is_template_config_path(std::string_view path) noexcept {
    if (path.empty()) {
        return false;
    }
    const std::string norm = to_lower_ascii(normalize_slashes(path));
    static constexpr std::string_view kSuffix = ".template.json";
    if (norm.size() < kSuffix.size()) {
        return false;
    }
    return norm.compare(norm.size() - kSuffix.size(), kSuffix.size(), kSuffix) == 0;
}

bool VjConfigSchemaMigrator::validate_template_safety(
    const vj::RuntimeConfig& config,
    std::string_view         target_path,
    bool                     allow_template_with_empty_iso,
    std::string*             out_reason
) {
    if (!is_template_config_path(target_path)) {
        return true;
    }
    if (!config.iso_path.empty()) {
        if (out_reason != nullptr) {
            *out_reason = "Template safety guard refused writing non-empty iso_path into *.template.json";
        }
        return false;
    }
    if (!allow_template_with_empty_iso) {
        if (out_reason != nullptr) {
            *out_reason = "Template safety guard refused overwriting tracked *.template.json without explicit opt-in";
        }
        return false;
    }
    return true;
}

uint32_t VjConfigSchemaMigrator::detect_schema_version(std::string_view json_text) noexcept {
    std::vector<JsonPair> pairs;
    std::string err;
    if (!parse_top_level_object(json_text, pairs, err)) {
        return 0u;
    }
    bool saw_v1 = false;
    bool saw_v2 = false;
    for (const auto& kv : pairs) {
        if (kv.key == "schema_version") {
            uint32_t explicit_ver = 0u;
            if (decode_raw_u32(kv.raw_value, explicit_ver) && explicit_ver > 0u) {
                return explicit_ver;
            }
        }
        if (legacy_v1_key_set().count(kv.key) > 0u) {
            saw_v1 = true;
        }
        if (legacy_v2_key_set().count(kv.key) > 0u) {
            saw_v2 = true;
        }
    }
    if (saw_v1) {
        return 1u;
    }
    if (saw_v2) {
        return 2u;
    }
    return kCurrentSchemaVersion;
}

ConfigMigrationResult VjConfigSchemaMigrator::migrate_json_string(
    std::string_view json_text,
    std::string_view fallback_local_iso_path
) {
    ConfigMigrationResult res{};
    res.report.target_schema_version = kCurrentSchemaVersion;

    std::vector<JsonPair> pairs;
    std::string parse_err;
    if (!parse_top_level_object(json_text, pairs, parse_err)) {
        res.report.ok = false;
        res.report.error = parse_err;
        res.config.sanitize();
        return res;
    }

    std::unordered_map<std::string, std::string> raw_map;
    raw_map.reserve(pairs.size());
    for (const auto& kv : pairs) {
        raw_map[kv.key] = kv.raw_value;
    }

    const auto has_key = [&raw_map](const std::string& k) -> bool {
        return raw_map.find(k) != raw_map.end();
    };

    res.report.source_schema_version = detect_schema_version(json_text);
    if (res.report.source_schema_version == 0u) {
        res.report.source_schema_version = 1u;
    }
    if (res.report.source_schema_version > kCurrentSchemaVersion) {
        res.report.warnings.push_back(
            "Input schema_version (" + std::to_string(res.report.source_schema_version) +
            ") is newer than supported version (" + std::to_string(kCurrentSchemaVersion) +
            "); applying best-effort forward-compatible parse"
        );
    }

    vj::RuntimeConfig& cfg = res.config;
    const auto record_migration = [&res](std::string legacy, std::string canonical, std::string detail) {
        res.report.migrated = true;
        res.report.migrated_fields.push_back(MigratedFieldRecord{
            std::move(legacy),
            std::move(canonical),
            std::move(detail)
        });
    };

    // 1) Apply canonical v3 keys first
    if (has_key("runtime_mode"))           { (void)decode_raw_string(raw_map["runtime_mode"], cfg.runtime_mode); }
    if (has_key("iso_path"))               { (void)decode_raw_string(raw_map["iso_path"], cfg.iso_path); }
    if (has_key("locale_overlay_path"))    { (void)decode_raw_string(raw_map["locale_overlay_path"], cfg.locale_overlay_path); }
    if (has_key("save_dir"))               { (void)decode_raw_string(raw_map["save_dir"], cfg.save_dir); }
    if (has_key("backend"))                { cfg.backend = vj::RuntimeConfig::sanitize_backend(parse_backend_token(raw_map["backend"], static_cast<int>(cfg.backend))); }
    if (has_key("render_width"))           { int v = 0; if (decode_raw_int(raw_map["render_width"], v) && v > 0) cfg.render_width = static_cast<uint32_t>(v); }
    if (has_key("render_height"))          { int v = 0; if (decode_raw_int(raw_map["render_height"], v) && v > 0) cfg.render_height = static_cast<uint32_t>(v); }
    if (has_key("internal_scale_factor"))  { int v = 0; if (decode_raw_int(raw_map["internal_scale_factor"], v)) cfg.internal_scale_factor = vj::RuntimeConfig::sanitize_internal_scale(v); }
    if (has_key("window_mode"))            { int v = 0; if (decode_raw_int(raw_map["window_mode"], v)) cfg.window_mode = vj::RuntimeConfig::sanitize_window_mode(v); }
    if (has_key("msaa_mode"))              { int v = 0; if (decode_raw_int(raw_map["msaa_mode"], v)) cfg.msaa_mode = vj::RuntimeConfig::sanitize_msaa_mode(v); }
    if (has_key("enable_fxaa"))            { (void)decode_raw_bool(raw_map["enable_fxaa"], cfg.enable_fxaa); }
    if (has_key("anisotropic_filtering"))  { int v = 0; if (decode_raw_int(raw_map["anisotropic_filtering"], v)) cfg.anisotropic_filtering = vj::RuntimeConfig::sanitize_anisotropic_filtering(v); }
    if (has_key("aspect_ratio"))           { int v = 0; if (decode_raw_int(raw_map["aspect_ratio"], v)) cfg.aspect_ratio = vj::RuntimeConfig::sanitize_aspect_ratio(v); }
    if (has_key("remove_cinesco_bars"))    { (void)decode_raw_bool(raw_map["remove_cinesco_bars"], cfg.remove_cinesco_bars); }
    if (has_key("disable_copy_deflicker")) { (void)decode_raw_bool(raw_map["disable_copy_deflicker"], cfg.disable_copy_deflicker); }
    if (has_key("vsync"))                  { (void)decode_raw_bool(raw_map["vsync"], cfg.vsync); }
    if (has_key("brightness"))             { (void)decode_raw_float(raw_map["brightness"], cfg.brightness); }
    if (has_key("limit_fps_60"))           { (void)decode_raw_bool(raw_map["limit_fps_60"], cfg.limit_fps_60); }
    if (has_key("audio_volume"))           { (void)decode_raw_float(raw_map["audio_volume"], cfg.audio_volume); }
    if (has_key("audio_muted"))            { (void)decode_raw_bool(raw_map["audio_muted"], cfg.audio_muted); }
    if (has_key("language"))               { cfg.language = vj::RuntimeConfig::sanitize_language(parse_language_token(raw_map["language"], static_cast<int>(cfg.language))); }
    if (has_key("enable_hd_chinese_font")) { (void)decode_raw_bool(raw_map["enable_hd_chinese_font"], cfg.enable_hd_chinese_font); }
    if (has_key("enable_xinput"))          { (void)decode_raw_bool(raw_map["enable_xinput"], cfg.enable_xinput); }
    if (has_key("controller_index"))       { (void)decode_raw_int(raw_map["controller_index"], cfg.controller_index); }
    if (has_key("control_scheme_preset"))  { (void)decode_raw_int(raw_map["control_scheme_preset"], cfg.control_scheme_preset); }
    if (has_key("left_stick_deadzone"))    { (void)decode_raw_float(raw_map["left_stick_deadzone"], cfg.left_stick_deadzone); }
    if (has_key("right_stick_deadzone"))   { (void)decode_raw_float(raw_map["right_stick_deadzone"], cfg.right_stick_deadzone); }
    if (has_key("trigger_threshold"))      { (void)decode_raw_float(raw_map["trigger_threshold"], cfg.trigger_threshold); }
    if (has_key("enable_vibration"))       { (void)decode_raw_bool(raw_map["enable_vibration"], cfg.enable_vibration); }
    if (has_key("vibration_strength"))     { (void)decode_raw_float(raw_map["vibration_strength"], cfg.vibration_strength); }
    if (has_key("bind_gc_a"))              { (void)decode_raw_int(raw_map["bind_gc_a"], cfg.bind_gc_a); }
    if (has_key("bind_gc_b"))              { (void)decode_raw_int(raw_map["bind_gc_b"], cfg.bind_gc_b); }
    if (has_key("bind_gc_x"))              { (void)decode_raw_int(raw_map["bind_gc_x"], cfg.bind_gc_x); }
    if (has_key("bind_gc_y"))              { (void)decode_raw_int(raw_map["bind_gc_y"], cfg.bind_gc_y); }
    if (has_key("bind_gc_l"))              { (void)decode_raw_int(raw_map["bind_gc_l"], cfg.bind_gc_l); }
    if (has_key("bind_gc_r"))              { (void)decode_raw_int(raw_map["bind_gc_r"], cfg.bind_gc_r); }
    if (has_key("bind_gc_z"))              { (void)decode_raw_int(raw_map["bind_gc_z"], cfg.bind_gc_z); }
    if (has_key("bind_gc_start"))          { (void)decode_raw_int(raw_map["bind_gc_start"], cfg.bind_gc_start); }
    if (has_key("bind_guide_target"))      { (void)decode_raw_int(raw_map["bind_guide_target"], cfg.bind_guide_target); }
    if (has_key("skip_launcher_gui"))      { (void)decode_raw_bool(raw_map["skip_launcher_gui"], cfg.skip_launcher_gui); }
    if (has_key("cheat_god_mode"))         { (void)decode_raw_bool(raw_map["cheat_god_mode"], cfg.cheat_god_mode); }
    if (has_key("cheat_infinite_energy"))  { (void)decode_raw_bool(raw_map["cheat_infinite_energy"], cfg.cheat_infinite_energy); }
    if (has_key("cheat_infinite_credits")) { (void)decode_raw_bool(raw_map["cheat_infinite_credits"], cfg.cheat_infinite_credits); }
    if (has_key("cheat_unlock_all"))       { (void)decode_raw_bool(raw_map["cheat_unlock_all"], cfg.cheat_unlock_all); }
    if (has_key("log_dir"))                { (void)decode_raw_string(raw_map["log_dir"], cfg.log_dir); }
    if (has_key("log_level"))              { (void)decode_raw_string(raw_map["log_level"], cfg.log_level); }
    if (has_key("log_max_file_mb"))        { uint32_t v = 0u; if (decode_raw_u32(raw_map["log_max_file_mb"], v)) cfg.log_max_file_mb = v; }
    if (has_key("log_max_total_mb"))       { uint32_t v = 0u; if (decode_raw_u32(raw_map["log_max_total_mb"], v)) cfg.log_max_total_mb = v; }
    if (has_key("log_max_files"))          { uint32_t v = 0u; if (decode_raw_u32(raw_map["log_max_files"], v)) cfg.log_max_files = v; }

    // 2) Apply v1/v2 legacy migrations only when canonical key is absent
    if (!has_key("iso_path") || is_whitespace_only(cfg.iso_path)) {
        if (has_key("iso")) {
            std::string val;
            if (decode_raw_string(raw_map["iso"], val) && !val.empty()) {
                cfg.iso_path = val;
                record_migration("iso", "iso_path", "Migrated v1 iso path");
            }
        } else if (has_key("disc_path")) {
            std::string val;
            if (decode_raw_string(raw_map["disc_path"], val) && !val.empty()) {
                cfg.iso_path = val;
                record_migration("disc_path", "iso_path", "Migrated v1 disc_path");
            }
        }
    }

    if (!has_key("internal_scale_factor")) {
        if (has_key("efb_scale")) {
            int v = 0;
            if (decode_raw_int(raw_map["efb_scale"], v)) {
                cfg.internal_scale_factor = vj::RuntimeConfig::sanitize_internal_scale(v);
                record_migration("efb_scale", "internal_scale_factor", "Migrated v1 efb_scale");
            }
        } else if (has_key("scale_factor")) {
            int v = 0;
            if (decode_raw_int(raw_map["scale_factor"], v)) {
                cfg.internal_scale_factor = vj::RuntimeConfig::sanitize_internal_scale(v);
                record_migration("scale_factor", "internal_scale_factor", "Migrated v2 scale_factor");
            }
        }
    }

    if (!has_key("render_width") && has_key("resolution_w")) {
        int v = 0;
        if (decode_raw_int(raw_map["resolution_w"], v) && v > 0) {
            cfg.render_width = static_cast<uint32_t>(v);
            record_migration("resolution_w", "render_width", "Migrated v2 resolution_w");
        }
    }
    if (!has_key("render_height") && has_key("resolution_h")) {
        int v = 0;
        if (decode_raw_int(raw_map["resolution_h"], v) && v > 0) {
            cfg.render_height = static_cast<uint32_t>(v);
            record_migration("resolution_h", "render_height", "Migrated v2 resolution_h");
        }
    }

    if (!has_key("aspect_ratio") && has_key("widescreen")) {
        bool ws = true;
        if (decode_raw_bool(raw_map["widescreen"], ws)) {
            cfg.aspect_ratio = ws ? vj::AspectRatioMode::Widescreen_16_9 : vj::AspectRatioMode::Original_4_3;
            record_migration("widescreen", "aspect_ratio", ws ? "true -> 16:9" : "false -> 4:3");
        }
    }
    if (!has_key("msaa_mode") && has_key("aa_mode")) {
        int v = 0;
        if (decode_raw_int(raw_map["aa_mode"], v)) {
            cfg.msaa_mode = vj::RuntimeConfig::sanitize_msaa_mode(v);
            record_migration("aa_mode", "msaa_mode", "Migrated v1 aa_mode");
        }
    }
    if (!has_key("enable_fxaa") && has_key("fxaa")) {
        bool v = true;
        if (decode_raw_bool(raw_map["fxaa"], v)) {
            cfg.enable_fxaa = v;
            record_migration("fxaa", "enable_fxaa", "Migrated v2 fxaa");
        }
    }
    if (!has_key("anisotropic_filtering") && has_key("aniso")) {
        int v = 0;
        if (decode_raw_int(raw_map["aniso"], v)) {
            cfg.anisotropic_filtering = vj::RuntimeConfig::sanitize_anisotropic_filtering(v);
            record_migration("aniso", "anisotropic_filtering", "Migrated v1 aniso");
        }
    }
    if (!has_key("backend") && has_key("gfx_backend")) {
        cfg.backend = vj::RuntimeConfig::sanitize_backend(
            parse_backend_token(raw_map["gfx_backend"], static_cast<int>(cfg.backend))
        );
        record_migration("gfx_backend", "backend", "Migrated v1 gfx_backend");
    }
    if (!has_key("language") && has_key("lang")) {
        cfg.language = vj::RuntimeConfig::sanitize_language(
            parse_language_token(raw_map["lang"], static_cast<int>(cfg.language))
        );
        record_migration("lang", "language", "Migrated v1 lang");
    }
    if (!has_key("limit_fps_60") && has_key("fps_limit")) {
        bool v = true;
        if (decode_raw_bool(raw_map["fps_limit"], v)) {
            cfg.limit_fps_60 = v;
            record_migration("fps_limit", "limit_fps_60", "Migrated v1 fps_limit");
        }
    }
    if (!has_key("audio_volume") && has_key("volume")) {
        float v = 1.0f;
        if (decode_raw_float(raw_map["volume"], v)) {
            cfg.audio_volume = v;
            record_migration("volume", "audio_volume", "Migrated v1 volume");
        }
    }
    if (!has_key("audio_muted") && has_key("muted")) {
        bool v = false;
        if (decode_raw_bool(raw_map["muted"], v)) {
            cfg.audio_muted = v;
            record_migration("muted", "audio_muted", "Migrated v1 muted");
        }
    }
    if (!has_key("enable_xinput") && has_key("xinput_enabled")) {
        bool v = true;
        if (decode_raw_bool(raw_map["xinput_enabled"], v)) {
            cfg.enable_xinput = v;
            record_migration("xinput_enabled", "enable_xinput", "Migrated v1 xinput_enabled");
        }
    }
    if (!has_key("enable_vibration") && has_key("rumble")) {
        bool v = true;
        if (decode_raw_bool(raw_map["rumble"], v)) {
            cfg.enable_vibration = v;
            record_migration("rumble", "enable_vibration", "Migrated v1 rumble");
        }
    }
    if (!has_key("left_stick_deadzone") && has_key("deadzone_l")) {
        float v = 0.15f;
        if (decode_raw_float(raw_map["deadzone_l"], v)) {
            cfg.left_stick_deadzone = v;
            record_migration("deadzone_l", "left_stick_deadzone", "Migrated v1 deadzone_l");
        }
    }
    if (!has_key("right_stick_deadzone") && has_key("deadzone_r")) {
        float v = 0.15f;
        if (decode_raw_float(raw_map["deadzone_r"], v)) {
            cfg.right_stick_deadzone = v;
            record_migration("deadzone_r", "right_stick_deadzone", "Migrated v1 deadzone_r");
        }
    }
    if (!has_key("cheat_god_mode") && has_key("god_mode")) {
        bool v = false;
        if (decode_raw_bool(raw_map["god_mode"], v)) {
            cfg.cheat_god_mode = v;
            record_migration("god_mode", "cheat_god_mode", "Migrated v1 god_mode");
        }
    }
    if (!has_key("cheat_infinite_energy") && has_key("inf_energy")) {
        bool v = false;
        if (decode_raw_bool(raw_map["inf_energy"], v)) {
            cfg.cheat_infinite_energy = v;
            record_migration("inf_energy", "cheat_infinite_energy", "Migrated v1 inf_energy");
        }
    }
    if (!has_key("cheat_infinite_credits") && has_key("inf_credits")) {
        bool v = false;
        if (decode_raw_bool(raw_map["inf_credits"], v)) {
            cfg.cheat_infinite_credits = v;
            record_migration("inf_credits", "cheat_infinite_credits", "Migrated v1 inf_credits");
        }
    }
    if (!has_key("cheat_unlock_all") && has_key("unlock_all")) {
        bool v = false;
        if (decode_raw_bool(raw_map["unlock_all"], v)) {
            cfg.cheat_unlock_all = v;
            record_migration("unlock_all", "cheat_unlock_all", "Migrated v1 unlock_all");
        }
    }
    if (!has_key("skip_launcher_gui") && has_key("skip_launcher")) {
        bool v = false;
        if (decode_raw_bool(raw_map["skip_launcher"], v)) {
            cfg.skip_launcher_gui = v;
            record_migration("skip_launcher", "skip_launcher_gui", "Migrated v1 skip_launcher");
        }
    }
    if (!has_key("remove_cinesco_bars") && has_key("cinesco_crop")) {
        bool v = true;
        if (decode_raw_bool(raw_map["cinesco_crop"], v)) {
            cfg.remove_cinesco_bars = v;
            record_migration("cinesco_crop", "remove_cinesco_bars", "Migrated v2 cinesco_crop");
        }
    }
    if (!has_key("disable_copy_deflicker") && has_key("copy_deflicker_off")) {
        bool v = true;
        if (decode_raw_bool(raw_map["copy_deflicker_off"], v)) {
            cfg.disable_copy_deflicker = v;
            record_migration("copy_deflicker_off", "disable_copy_deflicker", "Migrated v2 copy_deflicker_off");
        }
    }
    if (!has_key("enable_hd_chinese_font") && has_key("hd_font")) {
        bool v = true;
        if (decode_raw_bool(raw_map["hd_font"], v)) {
            cfg.enable_hd_chinese_font = v;
            record_migration("hd_font", "enable_hd_chinese_font", "Migrated v2 hd_font");
        }
    }
    if (!has_key("log_max_file_mb") && has_key("log_max_mb")) {
        uint32_t v = 4u;
        if (decode_raw_u32(raw_map["log_max_mb"], v)) {
            cfg.log_max_file_mb = v;
            record_migration("log_max_mb", "log_max_file_mb", "Migrated v2 log_max_mb");
        }
    }

    // 3) Preserve local iso_path when provided by JSON or fallback
    if (cfg.iso_path.empty() && !fallback_local_iso_path.empty()) {
        cfg.iso_path = std::string(fallback_local_iso_path);
    }
    res.report.iso_path_preserved = !cfg.iso_path.empty();

    // 4) Collect unknown top-level keys for retention telemetry (preserving order)
    const auto& canonical_keys = canonical_key_set();
    const auto& v1_keys = legacy_v1_key_set();
    const auto& v2_keys = legacy_v2_key_set();
    std::unordered_set<std::string> seen_unknown;
    for (const auto& kv : pairs) {
        if (canonical_keys.count(kv.key) == 0u &&
            v1_keys.count(kv.key) == 0u &&
            v2_keys.count(kv.key) == 0u) {
            if (seen_unknown.insert(kv.key).second) {
                res.report.unknown_keys.push_back(UnknownConfigKey{kv.key, kv.raw_value});
            }
        }
    }

    if (res.report.source_schema_version < kCurrentSchemaVersion) {
        res.report.migrated = true;
    }

    cfg.sanitize();
    res.report.ok = true;
    return res;
}

ConfigMigrationResult VjConfigSchemaMigrator::load_and_migrate_file(
    const std::string& path,
    std::string_view   fallback_local_iso_path
) {
    ConfigMigrationResult res{};
    res.report.target_schema_version = kCurrentSchemaVersion;

    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        res.report.ok = false;
        res.report.error = "Unable to open config file: " + path;
        res.config.sanitize();
        return res;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    in.close();

    return migrate_json_string(ss.str(), fallback_local_iso_path);
}

std::string VjConfigSchemaMigrator::serialize_config_json(
    const vj::RuntimeConfig&             config,
    uint32_t                             schema_version,
    const std::vector<UnknownConfigKey>& retained_unknown_keys
) {
    vj::RuntimeConfig clean = config;
    clean.sanitize();

    std::ostringstream out;
    out << "{\n"
        << "  \"schema_version\": " << schema_version << ",\n"
        << "  \"runtime_mode\": \"" << escape_json_string(clean.runtime_mode) << "\",\n"
        << "  \"iso_path\": \"" << escape_json_string(clean.iso_path) << "\",\n"
        << "  \"locale_overlay_path\": \"" << escape_json_string(clean.locale_overlay_path) << "\",\n"
        << "  \"save_dir\": \"" << escape_json_string(clean.save_dir) << "\",\n"
        << "  \"backend\": " << static_cast<int>(clean.backend) << ",\n"
        << "  \"render_width\": " << clean.render_width << ",\n"
        << "  \"render_height\": " << clean.render_height << ",\n"
        << "  \"internal_scale_factor\": " << clean.internal_scale_factor << ",\n"
        << "  \"window_mode\": " << static_cast<int>(clean.window_mode) << ",\n"
        << "  \"msaa_mode\": " << static_cast<int>(clean.msaa_mode) << ",\n"
        << "  \"enable_fxaa\": " << (clean.enable_fxaa ? "true" : "false") << ",\n"
        << "  \"anisotropic_filtering\": " << clean.anisotropic_filtering << ",\n"
        << "  \"aspect_ratio\": " << static_cast<int>(clean.aspect_ratio) << ",\n"
        << "  \"remove_cinesco_bars\": " << (clean.remove_cinesco_bars ? "true" : "false") << ",\n"
        << "  \"disable_copy_deflicker\": " << (clean.disable_copy_deflicker ? "true" : "false") << ",\n"
        << "  \"vsync\": " << (clean.vsync ? "true" : "false") << ",\n"
        << "  \"brightness\": " << clean.brightness << ",\n"
        << "  \"limit_fps_60\": " << (clean.limit_fps_60 ? "true" : "false") << ",\n"
        << "  \"audio_volume\": " << clean.audio_volume << ",\n"
        << "  \"audio_muted\": " << (clean.audio_muted ? "true" : "false") << ",\n"
        << "  \"language\": " << static_cast<int>(clean.language) << ",\n"
        << "  \"enable_hd_chinese_font\": " << (clean.enable_hd_chinese_font ? "true" : "false") << ",\n"
        << "  \"enable_xinput\": " << (clean.enable_xinput ? "true" : "false") << ",\n"
        << "  \"controller_index\": " << clean.controller_index << ",\n"
        << "  \"control_scheme_preset\": " << clean.control_scheme_preset << ",\n"
        << "  \"left_stick_deadzone\": " << clean.left_stick_deadzone << ",\n"
        << "  \"right_stick_deadzone\": " << clean.right_stick_deadzone << ",\n"
        << "  \"trigger_threshold\": " << clean.trigger_threshold << ",\n"
        << "  \"enable_vibration\": " << (clean.enable_vibration ? "true" : "false") << ",\n"
        << "  \"vibration_strength\": " << clean.vibration_strength << ",\n"
        << "  \"bind_gc_a\": " << clean.bind_gc_a << ",\n"
        << "  \"bind_gc_b\": " << clean.bind_gc_b << ",\n"
        << "  \"bind_gc_x\": " << clean.bind_gc_x << ",\n"
        << "  \"bind_gc_y\": " << clean.bind_gc_y << ",\n"
        << "  \"bind_gc_l\": " << clean.bind_gc_l << ",\n"
        << "  \"bind_gc_r\": " << clean.bind_gc_r << ",\n"
        << "  \"bind_gc_z\": " << clean.bind_gc_z << ",\n"
        << "  \"bind_gc_start\": " << clean.bind_gc_start << ",\n"
        << "  \"bind_guide_target\": " << clean.bind_guide_target << ",\n"
        << "  \"skip_launcher_gui\": " << (clean.skip_launcher_gui ? "true" : "false") << ",\n"
        << "  \"cheat_god_mode\": " << (clean.cheat_god_mode ? "true" : "false") << ",\n"
        << "  \"cheat_infinite_energy\": " << (clean.cheat_infinite_energy ? "true" : "false") << ",\n"
        << "  \"cheat_infinite_credits\": " << (clean.cheat_infinite_credits ? "true" : "false") << ",\n"
        << "  \"cheat_unlock_all\": " << (clean.cheat_unlock_all ? "true" : "false") << ",\n"
        << "  \"log_dir\": \"" << escape_json_string(clean.log_dir) << "\",\n"
        << "  \"log_level\": \"" << escape_json_string(clean.log_level) << "\",\n"
        << "  \"log_max_file_mb\": " << clean.log_max_file_mb << ",\n"
        << "  \"log_max_total_mb\": " << clean.log_max_total_mb << ",\n"
        << "  \"log_max_files\": " << clean.log_max_files;

    const auto& canonical_keys = canonical_key_set();
    for (const auto& unk : retained_unknown_keys) {
        if (unk.key.empty() || unk.raw_value.empty() || canonical_keys.count(unk.key) > 0u) {
            continue;
        }
        out << ",\n  \"" << escape_json_string(unk.key) << "\": " << unk.raw_value;
    }

    out << "\n}\n";
    return out.str();
}

bool VjConfigSchemaMigrator::save_migrated_file(
    const std::string&                   target_path,
    const vj::RuntimeConfig&             config,
    ConfigMigrationReport*               out_report,
    const std::vector<UnknownConfigKey>& retained_unknown_keys,
    bool                                 allow_template_with_empty_iso
) {
    std::string guard_reason;
    if (!validate_template_safety(config, target_path, allow_template_with_empty_iso, &guard_reason)) {
        if (out_report != nullptr) {
            out_report->ok = false;
            out_report->template_guard_blocked = true;
            out_report->error = guard_reason;
        }
        return false;
    }

    std::error_code ec;
    const std::filesystem::path fs_path(target_path);
    if (fs_path.has_parent_path()) {
        std::filesystem::create_directories(fs_path.parent_path(), ec);
    }

    const std::string payload = serialize_config_json(
        config, kCurrentSchemaVersion, retained_unknown_keys
    );

    std::ofstream out(target_path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        if (out_report != nullptr) {
            out_report->ok = false;
            out_report->error = "Unable to open target config file for writing: " + target_path;
        }
        return false;
    }
    out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    const bool good = static_cast<bool>(out);
    out.close();

    if (out_report != nullptr) {
        out_report->ok = good;
        if (!good) {
            out_report->error = "Failed writing migrated config JSON to: " + target_path;
        }
    }
    return good;
}

bool VjConfigSchemaMigrator::migrate_file(
    const std::string&     source_path,
    const std::string&     target_path,
    ConfigMigrationReport& out_report,
    bool                   retain_unknown_keys,
    bool                   allow_template_with_empty_iso
) {
    ConfigMigrationResult res = load_and_migrate_file(source_path);
    out_report = res.report;
    if (!res.report.ok) {
        return false;
    }
    const std::vector<UnknownConfigKey> empty_unknown{};
    return save_migrated_file(
        target_path,
        res.config,
        &out_report,
        retain_unknown_keys ? res.report.unknown_keys : empty_unknown,
        allow_template_with_empty_iso
    );
}

} // namespace vj::runtime
