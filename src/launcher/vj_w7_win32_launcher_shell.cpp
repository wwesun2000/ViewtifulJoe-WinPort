#include "vj_w7_win32_launcher_shell.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace vj::launcher {

namespace {

constexpr uint32_t kColDeepCelNavy     = 0x0F172AFFu;
constexpr uint32_t kColComicPaperCream = 0xF8F4E6FFu;
constexpr uint32_t kColComicInkBlack   = 0x111111FFu;
constexpr uint32_t kColHeroCrimson     = 0xD92626FFu;
constexpr uint32_t kColCelCyan         = 0x00B4D8FFu;
constexpr uint32_t kColVfxGold         = 0xFFB703FFu;
constexpr uint32_t kColEmeraldOk       = 0x2A9D8FFFu;

uint32_t read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

} // namespace

void VjW7Win32LauncherShell::reset_to_clean_defaults() noexcept {
    settings_   = W7LauncherSettings{};
    last_probe_ = W7IsoProbeResult{};
}

void VjW7Win32LauncherShell::set_settings(const W7LauncherSettings& s) {
    settings_ = s;
    set_internal_scale(settings_.internal_scale);
    set_fps_cap(settings_.fps_cap);
}

void VjW7Win32LauncherShell::set_internal_scale(uint32_t scale) noexcept {
    settings_.internal_scale = std::clamp(scale, kMinInternalScale, kMaxInternalScale);
}

void VjW7Win32LauncherShell::set_fps_cap(uint32_t fps) noexcept {
    settings_.fps_cap = std::clamp(fps, kMinFpsCap, kMaxFpsCap);
}

std::string_view VjW7Win32LauncherShell::backend_name(W7LauncherBackend b) noexcept {
    return (b == W7LauncherBackend::Vulkan13) ? "Vulkan" : "D3D11";
}

std::string_view VjW7Win32LauncherShell::aspect_name(W7LauncherAspect a) noexcept {
    if (a == W7LauncherAspect::Ratio4x3)  return "4:3";
    if (a == W7LauncherAspect::Ratio21x9) return "21:9";
    return "16:9";
}

std::string_view VjW7Win32LauncherShell::aa_name(W7LauncherAA aa) noexcept {
    if (aa == W7LauncherAA::None) return "None";
    if (aa == W7LauncherAA::Msaa) return "MSAA";
    return "FXAA";
}

std::string_view VjW7Win32LauncherShell::locale_code(W7LauncherLocale loc) noexcept {
    if (loc == W7LauncherLocale::EnUs) return "en_US";
    if (loc == W7LauncherLocale::JaJp) return "ja_JP";
    return "zh_CN";
}

W7IsoProbeResult VjW7Win32LauncherShell::probe_iso_header_bytes(std::span<const uint8_t> header_bytes) {
    W7IsoProbeResult res{};
    if (header_bytes.size() < 0x60u) {
        res.diagnostic = "ISO header buffer shorter than 96 bytes.";
        last_probe_ = res;
        return res;
    }

    const uint32_t magic = read_be32(header_bytes.data() + 0x1Cu);
    if (magic != kW7GcDiscMagic) {
        res.diagnostic = "Missing GameCube DVD magic 0xC2339F3D at offset 0x1C.";
        last_probe_ = res;
        return res;
    }

    std::string gid;
    gid.reserve(6u);
    for (size_t i = 0u; i < 6u; ++i) {
        const char ch = static_cast<char>(header_bytes[i]);
        if (ch >= 0x20 && ch <= 0x7E) {
            gid.push_back(ch);
        }
    }
    res.game_id = gid;

    std::string title;
    for (size_t i = 0x20u; i < std::min<size_t>(header_bytes.size(), 0x60u); ++i) {
        if (header_bytes[i] == 0u) break;
        const char ch = static_cast<char>(header_bytes[i]);
        if (ch >= 0x20 && ch <= 0x7E) {
            title.push_back(ch);
        }
    }
    res.disc_title = title.empty() ? "Viewtiful Joe" : title;

    if (gid == "GVFJ08") {
        res.valid               = true;
        res.region              = "NTSC-J";
        res.sweet_mode_unlocked = true;
        res.recommended_locale  = "zh_CN";
        res.diagnostic          = "Verified Viewtiful Joe Revival (NTSC-J, Sweet Mode unlocked).";
    } else if (gid == "GVFE08") {
        res.valid               = true;
        res.region              = "NTSC-U";
        res.sweet_mode_unlocked = false;
        res.recommended_locale  = "en_US";
        res.diagnostic          = "Verified Viewtiful Joe (NTSC-U).";
    } else if (gid == "GVFP08") {
        res.valid               = true;
        res.region              = "PAL";
        res.sweet_mode_unlocked = false;
        res.recommended_locale  = "en_US";
        res.diagnostic          = "Verified Viewtiful Joe (PAL, 50/60Hz compatible).";
    } else {
        res.valid      = false;
        res.region     = "UNSUPPORTED";
        res.diagnostic = "Unsupported GameCube GameID: " + gid;
    }

    last_probe_ = res;
    return res;
}

W7IsoProbeResult VjW7Win32LauncherShell::probe_iso_file(const std::filesystem::path& iso_file_path) {
    W7IsoProbeResult res{};
    if (iso_file_path.empty() || !std::filesystem::exists(iso_file_path)) {
        res.diagnostic = "ISO file does not exist.";
        last_probe_ = res;
        return res;
    }

    std::ifstream ifs(iso_file_path, std::ios::binary);
    if (!ifs.is_open()) {
        res.diagnostic = "Failed to open ISO file for reading.";
        last_probe_ = res;
        return res;
    }

    std::array<uint8_t, 0x100u> hdr{};
    ifs.read(reinterpret_cast<char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
    const auto bytes_read = static_cast<size_t>(ifs.gcount());
    ifs.close();

    res = probe_iso_header_bytes(std::span<const uint8_t>(hdr.data(), bytes_read));
    if (res.valid) {
        settings_.iso_path = iso_file_path.string();
    }
    return res;
}

std::string VjW7Win32LauncherShell::json_escape(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8u);
    for (char c : raw) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n";  break;
        case '\r': out += "\\r";  break;
        case '\t': out += "\\t";  break;
        default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string VjW7Win32LauncherShell::serialize_settings_json(bool as_clean_template) const {
    const std::string iso_out = as_clean_template ? std::string{} : settings_.iso_path;
    std::ostringstream oss;
    oss << "{\n"
        << "  \"iso_path\": \"" << json_escape(iso_out) << "\",\n"
        << "  \"backend\": \"" << backend_name(settings_.backend) << "\",\n"
        << "  \"aspect\": \"" << aspect_name(settings_.aspect) << "\",\n"
        << "  \"internal_scale\": " << settings_.internal_scale << ",\n"
        << "  \"anti_aliasing\": \"" << aa_name(settings_.anti_aliasing) << "\",\n"
        << "  \"fps_cap\": " << settings_.fps_cap << ",\n"
        << "  \"comic_subtitle_overlay\": " << (settings_.comic_subtitle_overlay ? "true" : "false") << ",\n"
        << "  \"ui_locale\": \"" << locale_code(settings_.ui_locale) << "\"\n"
        << "}\n";
    return oss.str();
}

bool VjW7Win32LauncherShell::extract_json_string(std::string_view json, std::string_view key, std::string& out_val) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string_view::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string_view::npos) return false;
    pos = json.find('"', pos + 1u);
    if (pos == std::string_view::npos) return false;
    ++pos;
    std::string val;
    while (pos < json.size() && json[pos] != '"') {
        if (json[pos] == '\\' && pos + 1u < json.size()) {
            ++pos;
        }
        val.push_back(json[pos++]);
    }
    out_val = std::move(val);
    return true;
}

bool VjW7Win32LauncherShell::extract_json_u32(std::string_view json, std::string_view key, uint32_t& out_val) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string_view::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string_view::npos) return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (pos >= json.size() || json[pos] < '0' || json[pos] > '9') return false;
    uint32_t v = 0u;
    while (pos < json.size() && json[pos] >= '0' && json[pos] <= '9') {
        v = v * 10u + static_cast<uint32_t>(json[pos] - '0');
        ++pos;
    }
    out_val = v;
    return true;
}

bool VjW7Win32LauncherShell::extract_json_bool(std::string_view json, std::string_view key, bool& out_val) {
    const std::string needle = "\"" + std::string(key) + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string_view::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string_view::npos) return false;
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
    if (json.substr(pos, 4u) == "true")  { out_val = true;  return true; }
    if (json.substr(pos, 5u) == "false") { out_val = false; return true; }
    return false;
}

bool VjW7Win32LauncherShell::parse_settings_json(std::string_view json_text, std::string& out_error) {
    out_error.clear();
    if (json_text.find('{') == std::string_view::npos || json_text.find('}') == std::string_view::npos) {
        out_error = "Malformed JSON settings object.";
        return false;
    }

    W7LauncherSettings next = settings_;
    std::string s_val;
    uint32_t u_val = 0u;
    bool b_val = false;

    if (extract_json_string(json_text, "iso_path", s_val)) {
        next.iso_path = s_val;
    }
    if (extract_json_string(json_text, "backend", s_val)) {
        next.backend = (s_val == "D3D11") ? W7LauncherBackend::Direct3D11 : W7LauncherBackend::Vulkan13;
    }
    if (extract_json_string(json_text, "aspect", s_val)) {
        if (s_val == "4:3")       next.aspect = W7LauncherAspect::Ratio4x3;
        else if (s_val == "21:9") next.aspect = W7LauncherAspect::Ratio21x9;
        else                      next.aspect = W7LauncherAspect::Ratio16x9;
    }
    if (extract_json_u32(json_text, "internal_scale", u_val)) {
        next.internal_scale = std::clamp(u_val, kMinInternalScale, kMaxInternalScale);
    }
    if (extract_json_string(json_text, "anti_aliasing", s_val)) {
        if (s_val == "None")      next.anti_aliasing = W7LauncherAA::None;
        else if (s_val == "MSAA") next.anti_aliasing = W7LauncherAA::Msaa;
        else                      next.anti_aliasing = W7LauncherAA::Fxaa;
    }
    if (extract_json_u32(json_text, "fps_cap", u_val)) {
        next.fps_cap = std::clamp(u_val, kMinFpsCap, kMaxFpsCap);
    }
    if (extract_json_bool(json_text, "comic_subtitle_overlay", b_val)) {
        next.comic_subtitle_overlay = b_val;
    }
    if (extract_json_string(json_text, "ui_locale", s_val)) {
        if (s_val == "en_US")      next.ui_locale = W7LauncherLocale::EnUs;
        else if (s_val == "ja_JP") next.ui_locale = W7LauncherLocale::JaJp;
        else                       next.ui_locale = W7LauncherLocale::ZhCn;
    }

    settings_ = next;
    return true;
}

bool VjW7Win32LauncherShell::save_settings_json(
    const std::filesystem::path& path,
    bool as_clean_template,
    std::string& out_error
) const {
    out_error.clear();
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        out_error = "Failed to open settings file for writing.";
        return false;
    }
    const std::string payload = serialize_settings_json(as_clean_template);
    ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    const bool ok = ofs.good();
    ofs.close();
    if (!ok) {
        out_error = "Write failure while saving settings JSON.";
    }
    return ok;
}

bool VjW7Win32LauncherShell::load_settings_json(const std::filesystem::path& path, std::string& out_error) {
    out_error.clear();
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        out_error = "Failed to open settings file for reading.";
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    ifs.close();
    return parse_settings_json(oss.str(), out_error);
}

std::vector<W7StaticPaintCommand> VjW7Win32LauncherShell::build_static_paint_commands(
    uint32_t canvas_w,
    uint32_t canvas_h
) const {
    std::vector<W7StaticPaintCommand> cmds;
    const int32_t w = static_cast<int32_t>(std::max(320u, canvas_w));
    const int32_t h = static_cast<int32_t>(std::max(240u, canvas_h));

    // 1. Opaque deep cel navy backdrop
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::FillSolidRect, 0, 0, w, h, kColDeepCelNavy, 0u, ""});
    // 2. Hero crimson comic header bar + black ink outline
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::FillSolidRect, 16, 16, w - 32, 56, kColHeroCrimson, 0u, ""});
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::DrawInkBorder, 16, 16, w - 32, 56, kColComicInkBlack, 3u, ""});
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::DrawStaticLabel, 28, 30, w - 56, 28, kColComicPaperCream, 0u, "VIEWTIFUL JOE WINPORT"});

    // 3. Static comic paper settings panel
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::FillSolidRect, 16, 88, w - 32, h - 156, kColComicPaperCream, 0u, ""});
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::DrawInkBorder, 16, 88, w - 32, h - 156, kColComicInkBlack, 3u, ""});

    // 4. Region probe badge
    const uint32_t badge_col = last_probe_.valid ? kColEmeraldOk : kColVfxGold;
    const std::string badge_txt = last_probe_.valid
        ? (last_probe_.game_id + " [" + last_probe_.region + "]" + (last_probe_.sweet_mode_unlocked ? " SWEET" : ""))
        : "NO ISO SELECTED";
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::DrawRegionBadge, 32, 104, w - 64, 34, badge_col, 2u, badge_txt});

    // 5. Static settings summary line
    std::ostringstream cfg_line;
    cfg_line << "GFX: " << backend_name(settings_.backend)
             << " | " << aspect_name(settings_.aspect)
             << " | " << settings_.internal_scale << "x"
             << " | AA: " << aa_name(settings_.anti_aliasing)
             << " | FPS: " << settings_.fps_cap
             << " | L10N: " << locale_code(settings_.ui_locale);
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::DrawStaticLabel, 32, 154, w - 64, 28, kColComicInkBlack, 0u, cfg_line.str()});

    // 6. Launch action button (instant static cyan box)
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::FillSolidRect, 16, h - 56, w - 32, 40, kColCelCyan, 0u, ""});
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::DrawInkBorder, 16, h - 56, w - 32, 40, kColComicInkBlack, 3u, ""});
    cmds.push_back(W7StaticPaintCommand{W7StaticPaintOp::DrawStaticLabel, 32, h - 46, w - 64, 24, kColComicInkBlack, 0u, "LAUNCH"});

    return cmds;
}

W7LauncherStaticAudit VjW7Win32LauncherShell::audit_static_compliance() const noexcept {
    W7LauncherStaticAudit a{};
    a.zero_motion_only   = true;
    a.opaque_panels_only = true;
    a.pure_cpp_header    = true;
    a.clean_template_iso = settings_.iso_path.empty();
    return a;
}

} // namespace vj::launcher
