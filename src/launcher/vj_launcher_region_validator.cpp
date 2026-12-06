#include "vj_launcher_region_validator.hpp"

#include <array>
#include <cctype>
#include <fstream>

namespace vj::launcher {

uint32_t VjLauncherRegionValidator::read_be32(const uint8_t* ptr) noexcept {
    return (static_cast<uint32_t>(ptr[0]) << 24u) |
           (static_cast<uint32_t>(ptr[1]) << 16u) |
           (static_cast<uint32_t>(ptr[2]) << 8u) |
           static_cast<uint32_t>(ptr[3]);
}

RegionValDiscProbe VjLauncherRegionValidator::probe_header_bytes(std::span<const uint8_t> header_bytes) {
    RegionValDiscProbe out{};
    if (header_bytes.size() < kRegionValMinHeaderBytes) {
        out.error_message = "Header buffer shorter than 64 bytes";
        return out;
    }

    const uint32_t magic = read_be32(header_bytes.data() + 0x1Cu);
    if (magic != kRegionValGcDvdMagic) {
        out.valid_gc_magic = false;
        out.error_message  = "Invalid GameCube DVD magic word at 0x1C";
        return out;
    }
    out.valid_gc_magic = true;

    // 6-byte GameID at offset 0x00..0x05
    std::string gid;
    gid.reserve(6u);
    for (std::size_t i = 0u; i < 6u; ++i) {
        const unsigned char c = header_bytes[i];
        if (std::isalnum(c) != 0) {
            gid.push_back(static_cast<char>(std::toupper(c)));
        } else {
            gid.push_back('?');
        }
    }
    out.game_id     = gid;
    out.disc_number = header_bytes[0x06u];
    out.revision    = header_bytes[0x07u];

    // Internal title string at 0x20..0x3F (null-terminated)
    std::string title;
    title.reserve(32u);
    for (std::size_t i = 0x20u; i < 0x40u; ++i) {
        const unsigned char c = header_bytes[i];
        if (c == 0u) {
            break;
        }
        if (c >= 0x20u && c <= 0x7Eu) {
            title.push_back(static_cast<char>(c));
        }
    }
    out.internal_title = std::move(title);

    if (out.game_id == "GVFJ08") {
        out.is_supported_vj      = true;
        out.region               = RegionValRegion::JapanRevival;
        out.sweet_mode_available = true;
        out.supports_pal50_60    = false;
    } else if (out.game_id == "GVFE08") {
        out.is_supported_vj      = true;
        out.region               = RegionValRegion::UsaNtsc;
        out.sweet_mode_available = false;
        out.supports_pal50_60    = false;
    } else if (out.game_id == "GVFP08") {
        out.is_supported_vj      = true;
        out.region               = RegionValRegion::EuropePal;
        out.sweet_mode_available = false;
        out.supports_pal50_60    = true;
    } else {
        out.is_supported_vj = false;
        out.region          = RegionValRegion::Unknown;
        out.error_message   = "Unsupported GameID (expected GVFJ08, GVFE08, or GVFP08)";
    }
    return out;
}

RegionValDiscProbe VjLauncherRegionValidator::probe_disc_file(const std::filesystem::path& file_path) {
    RegionValDiscProbe out{};
    std::error_code ec;
    if (!std::filesystem::exists(file_path, ec) || ec) {
        out.error_message = "Disc image file does not exist";
        return out;
    }

    std::array<uint8_t, kRegionValMinHeaderBytes> buf{};
    std::size_t read_bytes = 0u;
    {
        std::ifstream ifs(file_path, std::ios::binary);
        if (!ifs.is_open()) {
            out.error_message = "Unable to open disc image file";
            return out;
        }
        ifs.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        read_bytes = static_cast<std::size_t>(ifs.gcount());
        ifs.close();
    }

    return probe_header_bytes(std::span<const uint8_t>(buf.data(), read_bytes));
}

std::string VjLauncherRegionValidator::format_region_badge(const RegionValDiscProbe& probe,
                                                           RegionValBadgeLocale locale) {
    if (!probe.valid_gc_magic) {
        switch (locale) {
        case RegionValBadgeLocale::ZhCn: return "[无效镜像] 未检测到 NGC 魔数";
        case RegionValBadgeLocale::JaJp: return "[無効イメージ] NGCマジック未検出";
        case RegionValBadgeLocale::EnUs: return "[INVALID DISC] Missing GC Magic";
        }
    }
    if (!probe.is_supported_vj) {
        switch (locale) {
        case RegionValBadgeLocale::ZhCn: return "[非红侠乔镜像] " + probe.game_id;
        case RegionValBadgeLocale::JaJp: return "[対象外ID] " + probe.game_id;
        case RegionValBadgeLocale::EnUs: return "[UNSUPPORTED ID] " + probe.game_id;
        }
    }
    switch (probe.region) {
    case RegionValRegion::JapanRevival:
        switch (locale) {
        case RegionValBadgeLocale::ZhCn: return "[GVFJ08 日版 Revival] 60Hz · 含 Sweet 模式";
        case RegionValBadgeLocale::JaJp: return "[GVFJ08 日本版 Revival] 60Hz・Sweetモード対応";
        case RegionValBadgeLocale::EnUs: return "[GVFJ08 NTSC-J Revival] 60Hz · Sweet Mode";
        }
        break;
    case RegionValRegion::UsaNtsc:
        switch (locale) {
        case RegionValBadgeLocale::ZhCn: return "[GVFE08 美版 NTSC-U] 59.94Hz";
        case RegionValBadgeLocale::JaJp: return "[GVFE08 北米版 NTSC-U] 59.94Hz";
        case RegionValBadgeLocale::EnUs: return "[GVFE08 NTSC-U] 59.94Hz";
        }
        break;
    case RegionValRegion::EuropePal:
        switch (locale) {
        case RegionValBadgeLocale::ZhCn: return "[GVFP08 欧版 PAL] 支持 50Hz / 60Hz";
        case RegionValBadgeLocale::JaJp: return "[GVFP08 欧州版 PAL] 50Hz / 60Hz対応";
        case RegionValBadgeLocale::EnUs: return "[GVFP08 PAL] 50Hz / 60Hz Selectable";
        }
        break;
    case RegionValRegion::Unknown:
        break;
    }
    return "[UNKNOWN]";
}

bool VjLauncherRegionValidator::contains_local_absolute_path(std::string_view value) noexcept {
    if (value.empty()) {
        return false;
    }
    // Windows drive letter pattern e.g. X:\ or X:/ (ngc-audit: allow-drive-path)
    if (value.size() >= 2u && std::isalpha(static_cast<unsigned char>(value[0])) != 0 && value[1] == ':') {
        return true;
    }
    // UNC or POSIX root path
    if (value[0] == '/' || value[0] == '\\') {
        return true;
    }
    // Scan inside value for embedded drive paths
    for (std::size_t i = 0u; i + 2u < value.size(); ++i) {
        if (std::isalpha(static_cast<unsigned char>(value[i])) != 0 &&
            value[i + 1u] == ':' &&
            (value[i + 2u] == '\\' || value[i + 2u] == '/')) {
            return true;
        }
    }
    return false;
}

RegionValTemplateCheck VjLauncherRegionValidator::validate_clean_template(
    const RegionValUserSettingsView& settings) {
    RegionValTemplateCheck chk{};
    if (!settings.iso_path.empty()) {
        chk.violations.push_back("Tracked config template must keep iso_path empty (\"\")");
    }
    if (contains_local_absolute_path(settings.iso_path)) {
        chk.violations.push_back("iso_path contains local absolute or drive-letter path");
    }
    if (contains_local_absolute_path(settings.locale_overlay_path)) {
        chk.violations.push_back("locale_overlay_path must be a repo-relative path");
    }
    if (contains_local_absolute_path(settings.save_dir)) {
        chk.violations.push_back("save_dir must be a repo-relative path");
    }
    if (settings.internal_scale < 1u || settings.internal_scale > 6u) {
        chk.violations.push_back("internal_scale must be within 1..6");
    }
    if (settings.render_width < 320u || settings.render_width > 7680u ||
        settings.render_height < 240u || settings.render_height > 4320u) {
        chk.violations.push_back("render resolution out of hardware-safe bounds");
    }
    chk.safe_for_tracking = chk.violations.empty();
    return chk;
}

RegionValTemplateCheck VjLauncherRegionValidator::validate_template_json_text(std::string_view json_text) {
    RegionValTemplateCheck chk{};
    const std::string_view key = "\"iso_path\"";
    const std::size_t pos = json_text.find(key);
    if (pos == std::string_view::npos) {
        chk.violations.push_back("Missing iso_path field in template JSON");
    } else {
        const std::size_t colon = json_text.find(':', pos + key.size());
        const std::size_t q1    = (colon != std::string_view::npos) ? json_text.find('"', colon + 1u) : std::string_view::npos;
        const std::size_t q2    = (q1 != std::string_view::npos) ? json_text.find('"', q1 + 1u) : std::string_view::npos;
        if (q1 == std::string_view::npos || q2 == std::string_view::npos) {
            chk.violations.push_back("Malformed iso_path string value");
        } else {
            const std::string_view val = json_text.substr(q1 + 1u, q2 - q1 - 1u);
            if (!val.empty()) {
                chk.violations.push_back("Template JSON iso_path must be empty string \"\"");
            }
        }
    }
    if (contains_local_absolute_path(json_text)) {
        chk.violations.push_back("Template JSON contains local absolute drive path");
    }
    chk.safe_for_tracking = chk.violations.empty();
    return chk;
}

} // namespace vj::launcher
