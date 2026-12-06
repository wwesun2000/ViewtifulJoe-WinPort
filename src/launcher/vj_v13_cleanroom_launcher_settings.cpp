#include "vj_v13_cleanroom_launcher_settings.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <charconv>
#include <map>
#include <string_view>
#include <utility>
#include <variant>
#include <filesystem>
#include <fstream>
#include <locale>
#include <sstream>

namespace ngc {

NgcCleanroomLauncherSettings::NgcCleanroomLauncherSettings(std::vector<std::string> supported_game_ids)
    : supported_game_ids_(std::move(supported_game_ids)) {}

NgcLauncherSettingsData NgcCleanroomLauncherSettings::make_clean_defaults() {
    NgcLauncherSettingsData s{};
    s.backend = NgcRenderBackend::Vulkan13;
    s.aspect = NgcAspectMode::Aspect16x9;
    s.resolution_scale = 2u;
    s.fxaa_enabled = true;
    s.fps_lock = 60u;
    s.input_preset = NgcInputPreset::KeyboardWASD;
    s.playability_guard_opt_in = false;
    s.locale = NgcLocaleCode::EnUS;
    s.iso_path.clear();
    s.selected_game_id.clear();
    return s;
}

bool NgcCleanroomLauncherSettings::is_supported_game_id(const std::string& game_id) const noexcept {
    if (game_id.empty()) {
        return false;
    }
    return std::find(supported_game_ids_.begin(), supported_game_ids_.end(), game_id) != supported_game_ids_.end();
}

NgcSettingsValidationResult NgcCleanroomLauncherSettings::validate(const NgcLauncherSettingsData& s) const {
    NgcSettingsValidationResult res{};
    if (s.resolution_scale < 1u || s.resolution_scale > 4u) {
        res.valid = false;
        res.errors.push_back("resolution_scale must be between 1 and 4");
    }
    if (s.fps_lock != 30u && s.fps_lock != 60u) {
        res.valid = false;
        res.errors.push_back("fps_lock must be 30 or 60");
    }
    if (!s.selected_game_id.empty() && !supported_game_ids_.empty() && !is_supported_game_id(s.selected_game_id)) {
        res.valid = false;
        res.errors.push_back("selected_game_id is not in runtime-injected supported_game_ids");
    }
    return res;
}

const char* NgcCleanroomLauncherSettings::backend_to_str(NgcRenderBackend b) noexcept {
    switch (b) {
        case NgcRenderBackend::Vulkan13: return "vulkan";
        case NgcRenderBackend::Direct3D11Frozen: return "d3d11_frozen";
        default: return "vulkan";
    }
}

const char* NgcCleanroomLauncherSettings::aspect_to_str(NgcAspectMode a) noexcept {
    switch (a) {
        case NgcAspectMode::Aspect4x3: return "4:3";
        case NgcAspectMode::Aspect16x9: return "16:9";
        case NgcAspectMode::Aspect21x9: return "21:9";
        default: return "16:9";
    }
}

const char* NgcCleanroomLauncherSettings::preset_to_str(NgcInputPreset p) noexcept {
    switch (p) {
        case NgcInputPreset::ClassicGamepad: return "classic_gamepad";
        case NgcInputPreset::ModernGamepad: return "modern_gamepad";
        case NgcInputPreset::KeyboardWASD: return "keyboard_wasd";
        case NgcInputPreset::KeyboardArrows: return "keyboard_arrows";
        default: return "keyboard_wasd";
    }
}

const char* NgcCleanroomLauncherSettings::locale_to_str(NgcLocaleCode l) noexcept {
    switch (l) {
        case NgcLocaleCode::ZhCN: return "zh-CN";
        case NgcLocaleCode::EnUS: return "en-US";
        case NgcLocaleCode::JaJP: return "ja-JP";
        default: return "en-US";
    }
}

std::string NgcCleanroomLauncherSettings::escape_json(const std::string& raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (const char ch : raw) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                const auto byte = static_cast<unsigned char>(ch);
                if (byte < 0x20u) {
                    constexpr char hex[] = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(hex[byte >> 4u]);
                    out.push_back(hex[byte & 0x0Fu]);
                } else {
                    out.push_back(ch);
                }
                break;
        }
    }
    return out;
}

std::string NgcCleanroomLauncherSettings::to_json(const NgcLauncherSettingsData& s) {
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << "{\n"
        << "  \"backend\": \"" << backend_to_str(s.backend) << "\",\n"
        << "  \"aspect\": \"" << aspect_to_str(s.aspect) << "\",\n"
        << "  \"resolution_scale\": " << s.resolution_scale << ",\n"
        << "  \"fxaa_enabled\": " << (s.fxaa_enabled ? "true" : "false") << ",\n"
        << "  \"fps_lock\": " << s.fps_lock << ",\n"
        << "  \"input_preset\": \"" << preset_to_str(s.input_preset) << "\",\n"
        << "  \"playability_guard_opt_in\": " << (s.playability_guard_opt_in ? "true" : "false") << ",\n"
        << "  \"locale\": \"" << locale_to_str(s.locale) << "\",\n"
        << "  \"iso_path\": \"" << escape_json(s.iso_path) << "\",\n"
        << "  \"selected_game_id\": \"" << escape_json(s.selected_game_id) << "\"\n"
        << "}\n";
    return oss.str();
}

namespace {

using SettingValue = std::variant<std::string, uint32_t, bool>;
using SettingsObject = std::map<std::string, SettingValue>;

class SettingsReader {
public:
    explicit SettingsReader(std::string_view input) : input_(input) {}

    bool read(SettingsObject& fields) {
        if (!take('{')) {
            return false;
        }
        if (!take('}')) {
            do {
                std::string key;
                SettingValue value;
                if (!read_string(key) || !take(':') || !read_value(value) ||
                    !fields.emplace(std::move(key), std::move(value)).second) {
                    return false;
                }
            } while (take(','));
            if (!take('}')) {
                return false;
            }
        }
        whitespace();
        return input_.empty();
    }

private:
    void whitespace() {
        const auto next = input_.find_first_not_of(" \t\r\n");
        input_.remove_prefix(next == std::string_view::npos ? input_.size() : next);
    }

    bool take(char token) {
        whitespace();
        if (input_.empty() || input_.front() != token) {
            return false;
        }
        input_.remove_prefix(1);
        return true;
    }

    bool read_hex_quad(uint32_t& code) {
        if (input_.size() < 4u) {
            return false;
        }
        const char* end = input_.data() + 4u;
        const auto parsed = std::from_chars(input_.data(), end, code, 16);
        if (parsed.ec != std::errc{} || parsed.ptr != end) {
            return false;
        }
        input_.remove_prefix(4);
        return true;
    }

    bool read_unicode(std::string& out) {
        uint32_t code = 0;
        if (!read_hex_quad(code)) {
            return false;
        }
        if (code >= 0xD800u && code <= 0xDBFFu) {
            if (!input_.starts_with("\\u")) {
                return false;
            }
            input_.remove_prefix(2);
            uint32_t low = 0;
            if (!read_hex_quad(low) || low < 0xDC00u || low > 0xDFFFu) {
                return false;
            }
            code = 0x10000u + ((code - 0xD800u) << 10u) + (low - 0xDC00u);
        } else if (code >= 0xDC00u && code <= 0xDFFFu) {
            return false;
        }
        const auto append = [&out](uint32_t byte) { out.push_back(static_cast<char>(byte)); };
        if (code < 0x80u) {
            append(code);
        } else if (code < 0x800u) {
            append(0xC0u | (code >> 6u));
            append(0x80u | (code & 0x3Fu));
        } else {
            if (code < 0x10000u) {
                append(0xE0u | (code >> 12u));
            } else {
                append(0xF0u | (code >> 18u));
                append(0x80u | ((code >> 12u) & 0x3Fu));
            }
            append(0x80u | ((code >> 6u) & 0x3Fu));
            append(0x80u | (code & 0x3Fu));
        }
        return true;
    }

    bool read_string(std::string& out) {
        if (!take('"')) {
            return false;
        }
        while (!input_.empty()) {
            const char ch = input_.front();
            input_.remove_prefix(1);
            if (ch == '"') {
                return true;
            }
            if (static_cast<unsigned char>(ch) < 0x20u) {
                return false;
            }
            if (ch != '\\') {
                out.push_back(ch);
                continue;
            }
            if (input_.empty()) {
                return false;
            }
            const char escape = input_.front();
            input_.remove_prefix(1);
            switch (escape) {
                case '"': case '/': case '\\': out.push_back(escape); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': if (!read_unicode(out)) { return false; } break;
                default: return false;
            }
        }
        return false;
    }

    bool read_value(SettingValue& value) {
        whitespace();
        if (input_.empty()) {
            return false;
        }
        if (input_.front() == '"') {
            return read_string(value.emplace<std::string>());
        }
        if (input_.starts_with("true") || input_.starts_with("false")) {
            const bool flag = input_.front() == 't';
            value = flag;
            input_.remove_prefix(flag ? 4u : 5u);
            return true;
        }
        uint32_t number = 0;
        const auto parsed = std::from_chars(input_.data(), input_.data() + input_.size(), number);
        if (parsed.ec != std::errc{} || (input_.front() == '0' && parsed.ptr != input_.data() + 1)) {
            return false;
        }
        value = number;
        input_.remove_prefix(static_cast<std::size_t>(parsed.ptr - input_.data()));
        return true;
    }

    std::string_view input_;
};

template <typename T>
bool read_field(const SettingsObject& fields, const char* key, T& out) {
    const auto found = fields.find(key);
    if (found == fields.end()) {
        return true;
    }
    const auto* value = std::get_if<T>(&found->second);
    if (value == nullptr) {
        return false;
    }
    out = *value;
    return true;
}

template <typename Enum, std::size_t N>
bool read_enum(const SettingsObject& fields, const char* key, Enum& out,
               const std::pair<std::string_view, Enum> (&choices)[N]) {
    if (!fields.contains(key)) {
        return true;
    }
    std::string value;
    if (!read_field(fields, key, value)) {
        return false;
    }
    for (const auto& [label, choice] : choices) {
        if (value == label) {
            out = choice;
            return true;
        }
    }
    return false;
}

}  // namespace

bool NgcCleanroomLauncherSettings::from_json(const std::string& json_text, NgcLauncherSettingsData& out) {
    constexpr std::pair<std::string_view, NgcRenderBackend> backends[] = {
        {"vulkan", NgcRenderBackend::Vulkan13}, {"d3d11", NgcRenderBackend::Direct3D11Frozen},
        {"d3d11_frozen", NgcRenderBackend::Direct3D11Frozen},
    };
    constexpr std::pair<std::string_view, NgcAspectMode> aspects[] = {
        {"4:3", NgcAspectMode::Aspect4x3}, {"16:9", NgcAspectMode::Aspect16x9},
        {"21:9", NgcAspectMode::Aspect21x9},
    };
    constexpr std::pair<std::string_view, NgcInputPreset> presets[] = {
        {"classic_gamepad", NgcInputPreset::ClassicGamepad}, {"modern_gamepad", NgcInputPreset::ModernGamepad},
        {"keyboard_wasd", NgcInputPreset::KeyboardWASD}, {"keyboard_arrows", NgcInputPreset::KeyboardArrows},
    };
    constexpr std::pair<std::string_view, NgcLocaleCode> locales[] = {
        {"zh-CN", NgcLocaleCode::ZhCN}, {"en-US", NgcLocaleCode::EnUS}, {"ja-JP", NgcLocaleCode::JaJP},
    };

    SettingsObject fields;
    NgcLauncherSettingsData parsed = make_clean_defaults();
    if (!SettingsReader(json_text).read(fields) ||
        !read_enum(fields, "backend", parsed.backend, backends) ||
        !read_enum(fields, "aspect", parsed.aspect, aspects) ||
        !read_enum(fields, "input_preset", parsed.input_preset, presets) ||
        !read_enum(fields, "locale", parsed.locale, locales) ||
        !read_field(fields, "resolution_scale", parsed.resolution_scale) ||
        !read_field(fields, "fxaa_enabled", parsed.fxaa_enabled) ||
        !read_field(fields, "fps_lock", parsed.fps_lock) ||
        !read_field(fields, "playability_guard_opt_in", parsed.playability_guard_opt_in) ||
        !read_field(fields, "iso_path", parsed.iso_path) ||
        !read_field(fields, "selected_game_id", parsed.selected_game_id) ||
        !NgcCleanroomLauncherSettings{}.validate(parsed).valid) {
        return false;
    }
    out = std::move(parsed);
    return true;
}

bool NgcCleanroomLauncherSettings::save_to_file(const std::string& file_path, const NgcLauncherSettingsData& s) {
    if (!NgcCleanroomLauncherSettings{}.validate(s).valid) {
        return false;
    }
    const std::string payload = to_json(s);
    const std::filesystem::path destination(file_path);
    static std::atomic<uint64_t> sequence{0u};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path staging = destination;
    staging += ".tmp-" + std::to_string(tick) + "-" +
               std::to_string(sequence.fetch_add(1u, std::memory_order_relaxed));
    std::error_code ec;
    if (!std::filesystem::create_directory(staging, ec)) {
        return false;
    }
    const auto pending = staging / "settings";
    std::ofstream out(pending, std::ios::binary);
    out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    out.close();
    if (out) {
        std::filesystem::rename(pending, destination, ec);
    }
    const bool saved = out.good() && !ec;
    std::filesystem::remove(pending, ec);
    std::filesystem::remove(staging, ec);
    return saved;
}

bool NgcCleanroomLauncherSettings::load_from_file(const std::string& file_path, NgcLauncherSettingsData& out) {
    std::ifstream in(file_path, std::ios::binary);
    if (!in.is_open()) {
        return false;
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    return !in.bad() && oss.good() && from_json(oss.str(), out);
}

}  // namespace ngc
