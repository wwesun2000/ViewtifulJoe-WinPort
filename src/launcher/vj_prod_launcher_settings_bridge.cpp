#include "launcher/vj_prod_launcher_settings_bridge.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace vj::launcher {

namespace {

std::string to_lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string format_float_fixed2(float v) {
    char buf[32]{};
    std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(v));
    return std::string(buf);
}

} // namespace

ProdLauncherDibSurface::ProdLauncherDibSurface(int32_t w, int32_t h, uint32_t clear_rgba) {
    resize_and_clear(w, h, clear_rgba);
}

void ProdLauncherDibSurface::resize_and_clear(int32_t w, int32_t h, uint32_t clear_rgba) {
    if (w <= 0 || h <= 0) {
        width  = 0;
        height = 0;
        rgba_pixels.clear();
        return;
    }
    width  = w;
    height = h;
    rgba_pixels.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    const uint8_t r = static_cast<uint8_t>((clear_rgba >> 24u) & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((clear_rgba >> 16u) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((clear_rgba >> 8u) & 0xFFu);
    const uint8_t a = static_cast<uint8_t>(clear_rgba & 0xFFu);
    for (size_t i = 0u; i < rgba_pixels.size(); i += 4u) {
        rgba_pixels[i + 0u] = r;
        rgba_pixels[i + 1u] = g;
        rgba_pixels[i + 2u] = b;
        rgba_pixels[i + 3u] = a;
    }
}

bool ProdLauncherDibSurface::is_valid() const noexcept {
    return width > 0 && height > 0 &&
           rgba_pixels.size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
}

uint32_t ProdLauncherDibSurface::get_pixel_rgba(int32_t x, int32_t y) const noexcept {
    if (!is_valid() || x < 0 || y < 0 || x >= width || y >= height) {
        return 0u;
    }
    const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
    return (static_cast<uint32_t>(rgba_pixels[idx + 0u]) << 24u) |
           (static_cast<uint32_t>(rgba_pixels[idx + 1u]) << 16u) |
           (static_cast<uint32_t>(rgba_pixels[idx + 2u]) << 8u) |
           static_cast<uint32_t>(rgba_pixels[idx + 3u]);
}

void ProdLauncherDibSurface::set_pixel_rgba(int32_t x, int32_t y, uint32_t rgba) noexcept {
    if (!is_valid() || x < 0 || y < 0 || x >= width || y >= height) {
        return;
    }
    const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
    rgba_pixels[idx + 0u] = static_cast<uint8_t>((rgba >> 24u) & 0xFFu);
    rgba_pixels[idx + 1u] = static_cast<uint8_t>((rgba >> 16u) & 0xFFu);
    rgba_pixels[idx + 2u] = static_cast<uint8_t>((rgba >> 8u) & 0xFFu);
    rgba_pixels[idx + 3u] = static_cast<uint8_t>(rgba & 0xFFu);
}

size_t ProdLauncherDibSurface::count_color_pixels(uint32_t rgba) const noexcept {
    if (!is_valid()) {
        return 0u;
    }
    size_t count = 0u;
    for (int32_t y = 0; y < height; ++y) {
        for (int32_t x = 0; x < width; ++x) {
            if (get_pixel_rgba(x, y) == rgba) {
                ++count;
            }
        }
    }
    return count;
}

std::vector<uint8_t> ProdLauncherDibSurface::export_dib_bgra32() const {
    if (!is_valid()) {
        return {};
    }
    std::vector<uint8_t> bgra(rgba_pixels.size());
    for (size_t i = 0u; i < rgba_pixels.size(); i += 4u) {
        bgra[i + 0u] = rgba_pixels[i + 2u]; // B
        bgra[i + 1u] = rgba_pixels[i + 1u]; // G
        bgra[i + 2u] = rgba_pixels[i + 0u]; // R
        bgra[i + 3u] = 0xFFu;               // Strictly opaque (DEC-004 zero alpha fade)
    }
    return bgra;
}

VjProdLauncherSettingsBridge::VjProdLauncherSettingsBridge() {
    reset_to_defaults();
}

void VjProdLauncherSettingsBridge::reset_to_defaults() {
    settings_   = ProdLauncherSettings{};
    last_probe_ = ProdLauncherIsoProbe{};
    active_tab_ = ProdLauncherTab::General;
    dpi_        = kProdLauncherBaseDpi;
}

void VjProdLauncherSettingsBridge::set_dpi(uint32_t dpi) noexcept {
    dpi_ = (std::max)(kProdLauncherMinDpi, (std::min)(kProdLauncherMaxDpi, dpi));
}

int32_t VjProdLauncherSettingsBridge::scale_px(int32_t logical_px) const noexcept {
    if (logical_px == 0) {
        return 0;
    }
    const bool neg = logical_px < 0;
    const int64_t mag = neg ? -static_cast<int64_t>(logical_px) : static_cast<int64_t>(logical_px);
    const int64_t scaled = (mag * static_cast<int64_t>(dpi_) + static_cast<int64_t>(kProdLauncherBaseDpi / 2u)) /
                           static_cast<int64_t>(kProdLauncherBaseDpi);
    const int32_t out = (scaled < 1) ? 1 : static_cast<int32_t>(scaled);
    return neg ? -out : out;
}

bool VjProdLauncherSettingsBridge::set_active_tab(ProdLauncherTab tab) noexcept {
    if (static_cast<uint8_t>(tab) >= static_cast<uint8_t>(ProdLauncherTab::Count)) {
        return false;
    }
    active_tab_ = tab;
    return true;
}

void VjProdLauncherSettingsBridge::set_locale(ProdLauncherLocale locale) noexcept {
    settings_.ui_locale = locale;
    if (locale == ProdLauncherLocale::ZhCn) {
        settings_.locale_overlay_path = "assets/locales/zh_CN.json";
    } else if (locale == ProdLauncherLocale::EnUs) {
        settings_.locale_overlay_path = "assets/locales/en_US.json";
    } else {
        settings_.locale_overlay_path = "assets/locales/ja_JP.json";
    }
}

bool VjProdLauncherSettingsBridge::set_locale_tag(std::string_view tag) noexcept {
    const std::string lower = to_lower_ascii(tag);
    if (lower == "zh_cn" || lower == "zh-cn" || lower == "zh") {
        set_locale(ProdLauncherLocale::ZhCn);
        return true;
    }
    if (lower == "en_us" || lower == "en-us" || lower == "en") {
        set_locale(ProdLauncherLocale::EnUs);
        return true;
    }
    if (lower == "ja_jp" || lower == "ja-jp" || lower == "ja") {
        set_locale(ProdLauncherLocale::JaJp);
        return true;
    }
    return false;
}

std::string VjProdLauncherSettingsBridge::locale_tag() const {
    switch (settings_.ui_locale) {
        case ProdLauncherLocale::ZhCn: return "zh_CN";
        case ProdLauncherLocale::EnUs: return "en_US";
        case ProdLauncherLocale::JaJp: return "ja_JP";
    }
    return "zh_CN";
}

std::string VjProdLauncherSettingsBridge::format_window_title() const {
    switch (settings_.ui_locale) {
        case ProdLauncherLocale::ZhCn: return "红侠乔伊 高清移植启动器";
        case ProdLauncherLocale::EnUs: return "Viewtiful Joe HD WinPort Launcher";
        case ProdLauncherLocale::JaJp: return "ビューティフル ジョー HD ランチャー";
    }
    return "Viewtiful Joe HD WinPort Launcher";
}

std::string VjProdLauncherSettingsBridge::format_tab_label(ProdLauncherTab tab) const {
    const int idx = static_cast<int>(settings_.ui_locale);
    static constexpr const char* kLabels[5][3] = {
        { "常规设置", "General",       "一般設定" },
        { "画面渲染", "Graphics",      "グラフィック" },
        { "音频输出", "Audio",         "オーディオ" },
        { "手柄按键", "Controls",      "コントローラー" },
        { "辅助功能", "Accessibility", "アクセシビリティ" }
    };
    const size_t t = static_cast<size_t>(tab);
    if (t >= 5u || idx < 0 || idx > 2) {
        return "General";
    }
    return kLabels[t][idx];
}

std::string VjProdLauncherSettingsBridge::format_launch_button() const {
    switch (settings_.ui_locale) {
        case ProdLauncherLocale::ZhCn: return "启动游戏";
        case ProdLauncherLocale::EnUs: return "Launch Game";
        case ProdLauncherLocale::JaJp: return "ゲーム起動";
    }
    return "Launch Game";
}

std::string VjProdLauncherSettingsBridge::format_region_badge() const {
    if (!last_probe_.valid) {
        switch (settings_.ui_locale) {
            case ProdLauncherLocale::ZhCn: return "未选择合法镜像";
            case ProdLauncherLocale::EnUs: return "NO ISO SELECTED";
            case ProdLauncherLocale::JaJp: return "ISO未選択";
        }
    }
    std::string badge = last_probe_.game_id + " [" + last_probe_.region_code + "]";
    if (last_probe_.sweet_mode_detected) {
        badge += " SWEET";
    }
    return badge;
}

bool VjProdLauncherSettingsBridge::is_supported_iso_extension(std::string_view path) noexcept {
    const size_t dot = path.find_last_of('.');
    if (dot == std::string_view::npos) {
        return false;
    }
    const std::string ext = to_lower_ascii(path.substr(dot));
    return ext == ".iso" || ext == ".gcm" || ext == ".ciso" || ext == ".rvz";
}

ProdLauncherIsoProbe VjProdLauncherSettingsBridge::probe_iso_header_bytes(
    std::span<const uint8_t> header_bytes,
    std::string_view display_path
) {
    ProdLauncherIsoProbe probe{};
    probe.iso_path = std::string(display_path);

    if (header_bytes.size() < 32u) {
        probe.diagnostic = "ISO header shorter than 32 bytes.";
        last_probe_ = probe;
        return probe;
    }

    // Check GameCube magic word at offset 0x1C (0xC2339F3D big-endian)
    const uint32_t magic =
        (static_cast<uint32_t>(header_bytes[0x1Cu]) << 24u) |
        (static_cast<uint32_t>(header_bytes[0x1Du]) << 16u) |
        (static_cast<uint32_t>(header_bytes[0x1Eu]) << 8u) |
        static_cast<uint32_t>(header_bytes[0x1Fu]);
    if (magic != 0xC2339F3Du) {
        probe.diagnostic = "Missing GameCube disc magic (0xC2339F3D) at offset 0x1C.";
        last_probe_ = probe;
        return probe;
    }

    std::string gid(6u, '\0');
    for (size_t i = 0u; i < 6u; ++i) {
        gid[i] = static_cast<char>(header_bytes[i]);
    }
    probe.game_id = gid;

    if (gid == "GVFJ08") {
        probe.valid               = true;
        probe.region_code         = "NTSC-J";
        probe.sweet_mode_detected = true;
        probe.diagnostic          = "Verified GVFJ08 Revival (NTSC-J) with Sweet Mode.";
    } else if (gid == "GVFE08") {
        probe.valid               = true;
        probe.region_code         = "NTSC-U";
        probe.sweet_mode_detected = false;
        probe.diagnostic          = "Verified GVFE08 (NTSC-U).";
    } else if (gid == "GVFP08") {
        probe.valid               = true;
        probe.region_code         = "PAL";
        probe.sweet_mode_detected = false;
        probe.diagnostic          = "Verified GVFP08 (PAL).";
    } else {
        probe.valid      = false;
        probe.diagnostic = "Unsupported GameCube GameID: " + gid;
    }

    last_probe_ = probe;
    if (probe.valid) {
        settings_.iso_path = probe.iso_path;
        last_probe_.badge_text = format_region_badge();
    } else {
        last_probe_.badge_text = format_region_badge();
    }
    return last_probe_;
}

ProdLauncherIsoProbe VjProdLauncherSettingsBridge::handle_dropped_iso_file(
    const std::filesystem::path& iso_path
) {
    ProdLauncherIsoProbe probe{};
    const std::string path_str = iso_path.string();
    probe.iso_path = path_str;
    if (!is_supported_iso_extension(path_str)) {
        probe.diagnostic = "Unsupported disc image extension.";
        last_probe_ = probe;
        return probe;
    }

    std::array<uint8_t, 64u> header{};
    {
        std::ifstream ifs(iso_path, std::ios::binary);
        if (!ifs.is_open()) {
            probe.diagnostic = "Failed to open dropped ISO file.";
            last_probe_ = probe;
            return probe;
        }
        ifs.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
        const auto bytes_read = static_cast<size_t>(ifs.gcount());
        ifs.close();
        if (bytes_read < 32u) {
            probe.diagnostic = "Dropped ISO file truncated (< 32 bytes).";
            last_probe_ = probe;
            return probe;
        }
        return probe_iso_header_bytes(std::span<const uint8_t>(header.data(), bytes_read), path_str);
    }
}

bool VjProdLauncherSettingsBridge::is_template_config_path(std::string_view path) noexcept {
    std::string norm = to_lower_ascii(path);
    for (char& c : norm) {
        if (c == '\\') {
            c = '/';
        }
    }
    const std::string_view suffix = ".template.json";
    return norm.size() >= suffix.size() &&
           norm.compare(norm.size() - suffix.size(), suffix.size(), suffix) == 0;
}

uint32_t VjProdLauncherSettingsBridge::detect_schema_version(std::string_view json_text) noexcept {
    uint32_t explicit_ver = 0u;
    if (extract_json_u32(json_text, "schema_version", explicit_ver) && explicit_ver > 0u) {
        return explicit_ver;
    }
    if (json_text.find("\"resolution_w\"") != std::string_view::npos ||
        json_text.find("\"iso\"") != std::string_view::npos) {
        return 1u;
    }
    return 2u;
}

std::string VjProdLauncherSettingsBridge::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (unsigned char c : raw) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:   out.push_back(static_cast<char>(c)); break;
        }
    }
    return out;
}

bool VjProdLauncherSettingsBridge::extract_json_string(
    std::string_view json,
    std::string_view key,
    std::string& out_val
) {
    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t kpos = json.find(needle);
    if (kpos == std::string_view::npos) {
        return false;
    }
    const size_t colon = json.find(':', kpos + needle.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    size_t p = colon + 1u;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) {
        ++p;
    }
    if (p >= json.size() || json[p] != '"') {
        return false;
    }
    ++p;
    std::string val;
    while (p < json.size() && json[p] != '"') {
        if (json[p] == '\\' && p + 1u < json.size()) {
            const char esc = json[p + 1u];
            if (esc == 'n') { val.push_back('\n'); }
            else if (esc == 'r') { val.push_back('\r'); }
            else if (esc == 't') { val.push_back('\t'); }
            else { val.push_back(esc); }
            p += 2u;
        } else {
            val.push_back(json[p]);
            ++p;
        }
    }
    if (p >= json.size()) {
        return false;
    }
    out_val = std::move(val);
    return true;
}

bool VjProdLauncherSettingsBridge::extract_json_u32(
    std::string_view json,
    std::string_view key,
    uint32_t& out_val
) {
    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t kpos = json.find(needle);
    if (kpos == std::string_view::npos) {
        return false;
    }
    const size_t colon = json.find(':', kpos + needle.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    size_t p = colon + 1u;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) {
        ++p;
    }
    uint32_t v = 0u;
    const auto res = std::from_chars(json.data() + p, json.data() + json.size(), v);
    if (res.ec != std::errc{}) {
        return false;
    }
    out_val = v;
    return true;
}

bool VjProdLauncherSettingsBridge::extract_json_bool(
    std::string_view json,
    std::string_view key,
    bool& out_val
) {
    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t kpos = json.find(needle);
    if (kpos == std::string_view::npos) {
        return false;
    }
    const size_t colon = json.find(':', kpos + needle.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    size_t p = colon + 1u;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) {
        ++p;
    }
    if (json.substr(p, 4u) == "true") {
        out_val = true;
        return true;
    }
    if (json.substr(p, 5u) == "false") {
        out_val = false;
        return true;
    }
    return false;
}

bool VjProdLauncherSettingsBridge::extract_json_float(
    std::string_view json,
    std::string_view key,
    float& out_val
) {
    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t kpos = json.find(needle);
    if (kpos == std::string_view::npos) {
        return false;
    }
    const size_t colon = json.find(':', kpos + needle.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    size_t p = colon + 1u;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\t' || json[p] == '\r' || json[p] == '\n')) {
        ++p;
    }
    std::string num_str;
    while (p < json.size() && (std::isdigit(static_cast<unsigned char>(json[p])) ||
           json[p] == '.' || json[p] == '-' || json[p] == '+')) {
        num_str.push_back(json[p]);
        ++p;
    }
    if (num_str.empty()) {
        return false;
    }
    char* end_ptr = nullptr;
    const float val = std::strtof(num_str.c_str(), &end_ptr);
    if (end_ptr == num_str.c_str() || !std::isfinite(val)) {
        return false;
    }
    out_val = val;
    return true;
}

ProdLauncherMigrationReport VjProdLauncherSettingsBridge::load_and_migrate_json(
    std::string_view json_text,
    std::string_view fallback_iso_path
) {
    ProdLauncherMigrationReport rep{};
    if (json_text.find('{') == std::string_view::npos) {
        rep.error = "Invalid JSON payload.";
        return rep;
    }

    rep.source_schema_version = detect_schema_version(json_text);
    rep.target_schema_version = kProdLauncherCurrentSchemaVer;
    rep.migrated              = (rep.source_schema_version < kProdLauncherCurrentSchemaVer);

    ProdLauncherSettings next{};
    (void)extract_json_string(json_text, "runtime_mode", next.runtime_mode);
    (void)extract_json_string(json_text, "locale_overlay_path", next.locale_overlay_path);
    (void)extract_json_string(json_text, "save_dir", next.save_dir);
    (void)extract_json_u32(json_text, "backend", next.backend);
    (void)extract_json_u32(json_text, "render_width", next.render_width);
    (void)extract_json_u32(json_text, "render_height", next.render_height);
    (void)extract_json_u32(json_text, "internal_scale_factor", next.internal_scale_factor);
    (void)extract_json_u32(json_text, "window_mode", next.window_mode);
    (void)extract_json_u32(json_text, "msaa_mode", next.msaa_mode);
    (void)extract_json_bool(json_text, "enable_fxaa", next.enable_fxaa);
    (void)extract_json_u32(json_text, "anisotropic_filtering", next.anisotropic_filtering);
    (void)extract_json_u32(json_text, "aspect_ratio", next.aspect_ratio);
    (void)extract_json_bool(json_text, "vsync", next.vsync);
    (void)extract_json_float(json_text, "audio_volume", next.audio_volume);
    (void)extract_json_bool(json_text, "audio_muted", next.audio_muted);
    (void)extract_json_u32(json_text, "subtitle_scale_percent", next.subtitle_scale_percent);
    (void)extract_json_bool(json_text, "high_contrast_bubbles", next.high_contrast_bubbles);

    // Legacy v1 key migrations
    uint32_t legacy_w = 0u;
    if (extract_json_u32(json_text, "resolution_w", legacy_w) && legacy_w >= 640u) {
        next.render_width = legacy_w;
        rep.migrated_keys.push_back("resolution_w->render_width");
    }
    uint32_t legacy_h = 0u;
    if (extract_json_u32(json_text, "resolution_h", legacy_h) && legacy_h >= 480u) {
        next.render_height = legacy_h;
        rep.migrated_keys.push_back("resolution_h->render_height");
    }
    std::string iso_val;
    if (extract_json_string(json_text, "iso_path", iso_val)) {
        next.iso_path = iso_val;
    } else if (extract_json_string(json_text, "iso", iso_val)) {
        next.iso_path = iso_val;
        rep.migrated_keys.push_back("iso->iso_path");
    }

    if (next.iso_path.empty() && !fallback_iso_path.empty()) {
        next.iso_path = std::string(fallback_iso_path);
    }
    rep.iso_path_preserved = !next.iso_path.empty();

    std::string loc_str;
    if (extract_json_string(json_text, "ui_locale", loc_str)) {
        (void)set_locale_tag(loc_str);
        next.ui_locale = settings_.ui_locale;
    } else {
        uint32_t lang_id = 6u;
        if (extract_json_u32(json_text, "language", lang_id)) {
            if (lang_id == 0u) { next.ui_locale = ProdLauncherLocale::EnUs; }
            else if (lang_id == 1u) { next.ui_locale = ProdLauncherLocale::JaJp; }
            else { next.ui_locale = ProdLauncherLocale::ZhCn; }
        }
    }

    next.schema_version = kProdLauncherCurrentSchemaVer;
    settings_ = std::move(next);
    rep.ok    = true;
    return rep;
}

ProdLauncherMigrationReport VjProdLauncherSettingsBridge::load_and_migrate_file(
    const std::filesystem::path& path,
    std::string_view fallback_iso_path
) {
    std::string content;
    {
        std::ifstream ifs(path);
        if (!ifs.is_open()) {
            ProdLauncherMigrationReport rep{};
            rep.error = "Unable to open config file: " + path.string();
            return rep;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        content = oss.str();
        ifs.close();
    }
    return load_and_migrate_json(content, fallback_iso_path);
}

std::string VjProdLauncherSettingsBridge::serialize_settings_json(bool force_empty_iso_path) const {
    const std::string iso = force_empty_iso_path ? std::string{} : settings_.iso_path;
    std::string out = "{\n";
    out += "  \"schema_version\": " + std::to_string(kProdLauncherCurrentSchemaVer) + ",\n";
    out += "  \"runtime_mode\": \"" + json_escape(settings_.runtime_mode) + "\",\n";
    out += "  \"iso_path\": \"" + json_escape(iso) + "\",\n";
    out += "  \"locale_overlay_path\": \"" + json_escape(settings_.locale_overlay_path) + "\",\n";
    out += "  \"ui_locale\": \"" + locale_tag() + "\",\n";
    out += "  \"save_dir\": \"" + json_escape(settings_.save_dir) + "\",\n";
    out += "  \"backend\": " + std::to_string(settings_.backend) + ",\n";
    out += "  \"render_width\": " + std::to_string(settings_.render_width) + ",\n";
    out += "  \"render_height\": " + std::to_string(settings_.render_height) + ",\n";
    out += "  \"internal_scale_factor\": " + std::to_string(settings_.internal_scale_factor) + ",\n";
    out += "  \"window_mode\": " + std::to_string(settings_.window_mode) + ",\n";
    out += "  \"msaa_mode\": " + std::to_string(settings_.msaa_mode) + ",\n";
    out += "  \"enable_fxaa\": " + std::string(settings_.enable_fxaa ? "true" : "false") + ",\n";
    out += "  \"anisotropic_filtering\": " + std::to_string(settings_.anisotropic_filtering) + ",\n";
    out += "  \"aspect_ratio\": " + std::to_string(settings_.aspect_ratio) + ",\n";
    out += "  \"vsync\": " + std::string(settings_.vsync ? "true" : "false") + ",\n";
    out += "  \"audio_volume\": " + format_float_fixed2(settings_.audio_volume) + ",\n";
    out += "  \"audio_muted\": " + std::string(settings_.audio_muted ? "true" : "false") + ",\n";
    out += "  \"subtitle_scale_percent\": " + std::to_string(settings_.subtitle_scale_percent) + ",\n";
    out += "  \"high_contrast_bubbles\": " + std::string(settings_.high_contrast_bubbles ? "true" : "false") + "\n";
    out += "}\n";
    return out;
}

std::string VjProdLauncherSettingsBridge::export_clean_template_json() const {
    return serialize_settings_json(true);
}

bool VjProdLauncherSettingsBridge::save_settings_file(
    const std::filesystem::path& target_path,
    ProdLauncherMigrationReport& out_report,
    bool allow_template_if_empty_iso
) const {
    out_report = ProdLauncherMigrationReport{};
    out_report.source_schema_version = settings_.schema_version;
    out_report.target_schema_version = kProdLauncherCurrentSchemaVer;

    const std::string path_str = target_path.string();
    if (is_template_config_path(path_str)) {
        if (!settings_.iso_path.empty() || !allow_template_if_empty_iso) {
            out_report.ok                     = false;
            out_report.template_guard_blocked = true;
            out_report.error                  = "Template guard blocked writing non-empty iso_path to template file.";
            return false;
        }
    }

    const std::string payload = serialize_settings_json(is_template_config_path(path_str));
    {
        std::ofstream ofs(target_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            out_report.ok    = false;
            out_report.error = "Failed to open target config path for writing.";
            return false;
        }
        ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        ofs.close();
    }
    out_report.ok = true;
    return true;
}

void VjProdLauncherSettingsBridge::fill_rect_clipped(
    ProdLauncherDibSurface& dst,
    const ProdLauncherRect& r,
    uint32_t rgba,
    size_t& pixels_written
) noexcept {
    if (!dst.is_valid() || r.w <= 0 || r.h <= 0) {
        return;
    }
    const int32_t x0 = (std::max)(0, r.x);
    const int32_t y0 = (std::max)(0, r.y);
    const int32_t x1 = (std::min)(dst.width, r.x + r.w);
    const int32_t y1 = (std::min)(dst.height, r.y + r.h);
    for (int32_t y = y0; y < y1; ++y) {
        for (int32_t x = x0; x < x1; ++x) {
            dst.set_pixel_rgba(x, y, rgba);
            ++pixels_written;
        }
    }
}

void VjProdLauncherSettingsBridge::stroke_rect_clipped(
    ProdLauncherDibSurface& dst,
    const ProdLauncherRect& r,
    int32_t thickness,
    uint32_t rgba,
    size_t& pixels_written,
    size_t& ink_pixels
) noexcept {
    const int32_t t = (std::max)(1, thickness);
    size_t before = pixels_written;
    fill_rect_clipped(dst, { r.x, r.y, r.w, t }, rgba, pixels_written);
    fill_rect_clipped(dst, { r.x, r.y + r.h - t, r.w, t }, rgba, pixels_written);
    fill_rect_clipped(dst, { r.x, r.y, t, r.h }, rgba, pixels_written);
    fill_rect_clipped(dst, { r.x + r.w - t, r.y, t, r.h }, rgba, pixels_written);
    ink_pixels += (pixels_written - before);
}

ProdLauncherPaintResult VjProdLauncherSettingsBridge::paint_region_badge(
    ProdLauncherDibSurface& dst,
    const ProdLauncherRect& logical_rect
) const {
    ProdLauncherPaintResult res{};
    if (!dst.is_valid() || logical_rect.w <= 0 || logical_rect.h <= 0) {
        return res;
    }
    const ProdLauncherRect phys{
        scale_px(logical_rect.x),
        scale_px(logical_rect.y),
        scale_px(logical_rect.w),
        scale_px(logical_rect.h)
    };
    res.physical_rect = phys;

    const uint32_t accent = last_probe_.valid
        ? (last_probe_.sweet_mode_detected ? prod_comic_palette::kVfxGold : prod_comic_palette::kCelCyan)
        : prod_comic_palette::kHeroCrimson;
    const int32_t border = scale_px(2);
    const int32_t strip_w = (std::max)(border * 2, phys.w / 6);

    fill_rect_clipped(dst, phys, prod_comic_palette::kComicPaperCream, res.pixels_written);
    fill_rect_clipped(dst, { phys.x, phys.y, strip_w, phys.h }, accent, res.pixels_written);
    stroke_rect_clipped(dst, phys, border, prod_comic_palette::kComicInkBlack, res.pixels_written, res.ink_pixels_written);
    res.ok = (res.pixels_written > 0u);
    return res;
}

ProdLauncherPaintResult VjProdLauncherSettingsBridge::paint_settings_panel_card(
    ProdLauncherDibSurface& dst,
    const ProdLauncherRect& logical_rect
) const {
    ProdLauncherPaintResult res{};
    if (!dst.is_valid() || logical_rect.w <= 0 || logical_rect.h <= 0) {
        return res;
    }
    const ProdLauncherRect phys{
        scale_px(logical_rect.x),
        scale_px(logical_rect.y),
        scale_px(logical_rect.w),
        scale_px(logical_rect.h)
    };
    res.physical_rect = phys;

    const int32_t border = scale_px(2);
    const int32_t header_h = (std::max)(border * 4, phys.h / 5);

    fill_rect_clipped(dst, phys, prod_comic_palette::kComicPaperCream, res.pixels_written);
    fill_rect_clipped(dst, { phys.x, phys.y, phys.w, header_h }, prod_comic_palette::kHeroCrimson, res.pixels_written);
    stroke_rect_clipped(dst, phys, border, prod_comic_palette::kComicInkBlack, res.pixels_written, res.ink_pixels_written);
    res.ok = (res.pixels_written > 0u);
    return res;
}

} // namespace vj::launcher
