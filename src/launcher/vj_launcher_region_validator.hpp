#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher Multi-Region ISO Auto-Detector &
// Clean Template Config Validator (DEC-004 Strictly Zero-Motion)
// Standalone C++20, zero Win32 header dependency, zero timers, zero animations.
// Uses distinct RegionVal* identifiers to coexist cleanly with
// vj_launcher_window.hpp, vj_launcher_profile_manager.hpp, and vj_region_compat.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::launcher {

inline constexpr uint32_t kRegionValGcDvdMagic = 0xC2339F3Du;
inline constexpr std::size_t kRegionValMinHeaderBytes = 64u;

enum class RegionValRegion : uint8_t {
    Unknown       = 0u,
    JapanRevival  = 1u, // GVFJ08 (NTSC-J Revival / Sweet Mode)
    UsaNtsc       = 2u, // GVFE08 (NTSC-U 60Hz)
    EuropePal     = 3u  // GVFP08 (PAL 50/60Hz)
};

enum class RegionValBadgeLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

struct RegionValDiscProbe {
    bool            valid_gc_magic       = false;
    bool            is_supported_vj      = false;
    RegionValRegion region               = RegionValRegion::Unknown;
    std::string     game_id{};
    uint8_t         disc_number          = 0u;
    uint8_t         revision             = 0u;
    std::string     internal_title{};
    bool            sweet_mode_available = false;
    bool            supports_pal50_60    = false;
    std::string     error_message{};
};

struct RegionValTemplateCheck {
    bool                     safe_for_tracking = false;
    std::vector<std::string> violations{};
};

struct RegionValUserSettingsView {
    std::string iso_path{};
    std::string locale_overlay_path = "assets/locales/zh_CN.json";
    std::string save_dir            = "saves";
    uint32_t    internal_scale      = 3u; // 1..6
    uint32_t    render_width        = 1920u;
    uint32_t    render_height       = 1080u;
};

class VjLauncherRegionValidator {
public:
    VjLauncherRegionValidator() = default;

    // Parses a 64-byte (or larger) GameCube disc header buffer cleanly.
    [[nodiscard]] static RegionValDiscProbe probe_header_bytes(std::span<const uint8_t> header_bytes);

    // Reads the first 64 bytes of a disc image file on disk and closes the stream immediately.
    [[nodiscard]] static RegionValDiscProbe probe_disc_file(const std::filesystem::path& file_path);

    // Produces a crisp static localized region summary badge (zero animation).
    [[nodiscard]] static std::string format_region_badge(const RegionValDiscProbe& probe,
                                                         RegionValBadgeLocale locale = RegionValBadgeLocale::ZhCn);

    // Validates that a tracked config template has iso_path == "" and no local absolute/drive paths.
    [[nodiscard]] static RegionValTemplateCheck validate_clean_template(const RegionValUserSettingsView& settings);

    // Validates a raw JSON template text string for tracked-repo safety (iso_path must be "").
    [[nodiscard]] static RegionValTemplateCheck validate_template_json_text(std::string_view json_text);

    // Detects absolute POSIX, UNC, or Windows drive-letter paths.
    [[nodiscard]] static bool contains_local_absolute_path(std::string_view value) noexcept;

private:
    static uint32_t read_be32(const uint8_t* ptr) noexcept;
};

} // namespace vj::launcher
