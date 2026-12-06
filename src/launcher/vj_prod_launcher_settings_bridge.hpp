#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production Static Comic Launcher, Settings Schema
// Migrator, Offscreen DIB Region Badge Painter & Clean Template Guard
// Strictly DEC-004 Zero-Motion: ZERO timers, ZERO fades, ZERO <windows.h>.
// Standalone C++20, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::launcher {

inline constexpr uint32_t kProdLauncherBaseDpi          = 96u;
inline constexpr uint32_t kProdLauncherMinDpi           = 96u;
inline constexpr uint32_t kProdLauncherMaxDpi           = 384u;
inline constexpr uint32_t kProdLauncherCurrentSchemaVer = 3u;

// Comic cel-shaded static palette (RGBA8888, strictly opaque 0xFF alpha)
namespace prod_comic_palette {
inline constexpr uint32_t kDeepCelNavy     = 0x0F172AFFu;
inline constexpr uint32_t kComicPaperCream = 0xF8F4E6FFu;
inline constexpr uint32_t kComicInkBlack   = 0x111111FFu;
inline constexpr uint32_t kHeroCrimson     = 0xD92626FFu;
inline constexpr uint32_t kCelCyan         = 0x00B4D8FFu;
inline constexpr uint32_t kVfxGold         = 0xFFB703FFu;
inline constexpr uint32_t kEmeraldOk       = 0x2A9D8FFFu;
} // namespace prod_comic_palette

enum class ProdLauncherLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class ProdLauncherTab : uint8_t {
    General       = 0u,
    Graphics      = 1u,
    Audio         = 2u,
    Controls      = 3u,
    Accessibility = 4u,
    Count         = 5u
};

struct ProdLauncherStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_alpha_fades        = false;
    bool uses_win32_headers      = false;
};

struct ProdLauncherIsoProbe {
    bool        valid               = false;
    std::string iso_path{};
    std::string game_id{};
    std::string region_code         = "UNKNOWN";
    bool        sweet_mode_detected = false;
    std::string badge_text{};
    std::string diagnostic{};
};

struct ProdLauncherSettings {
    uint32_t           schema_version         = kProdLauncherCurrentSchemaVer;
    std::string        runtime_mode           = "live";
    std::string        iso_path{};
    std::string        locale_overlay_path    = "assets/locales/zh_CN.json";
    std::string        save_dir               = "saves";
    uint32_t           backend                = 2u;
    uint32_t           render_width           = 1920u;
    uint32_t           render_height          = 1080u;
    uint32_t           internal_scale_factor  = 2u;
    uint32_t           window_mode            = 1u;
    uint32_t           msaa_mode              = 0u;
    bool               enable_fxaa            = true;
    uint32_t           anisotropic_filtering  = 16u;
    uint32_t           aspect_ratio           = 1u;
    bool               remove_cinesco_bars    = true;
    bool               disable_copy_deflicker = true;
    bool               vsync                  = true;
    float              brightness             = 1.0f;
    bool               limit_fps_60           = true;
    float              audio_volume           = 1.0f;
    bool               audio_muted            = false;
    ProdLauncherLocale ui_locale              = ProdLauncherLocale::ZhCn;
    bool               enable_hd_chinese_font = true;
    bool               enable_xinput          = true;
    uint32_t           control_scheme_preset  = 0u;
    float              left_stick_deadzone    = 0.15f;
    float              right_stick_deadzone   = 0.15f;
    float              trigger_threshold      = 0.35f;
    bool               enable_vibration       = true;
    float              vibration_strength     = 1.0f;
    uint32_t           subtitle_scale_percent = 100u;
    bool               high_contrast_bubbles  = false;
};

struct ProdLauncherMigrationReport {
    bool                     ok                     = false;
    uint32_t                 source_schema_version  = 0u;
    uint32_t                 target_schema_version  = kProdLauncherCurrentSchemaVer;
    bool                     migrated               = false;
    bool                     iso_path_preserved     = false;
    bool                     template_guard_blocked = false;
    std::vector<std::string> migrated_keys{};
    std::vector<std::string> warnings{};
    std::string              error{};
};

struct ProdLauncherRect {
    int32_t x = 0;
    int32_t y = 0;
    int32_t w = 0;
    int32_t h = 0;
};

struct ProdLauncherDibSurface {
    int32_t              width  = 0;
    int32_t              height = 0;
    std::vector<uint8_t> rgba_pixels{};

    ProdLauncherDibSurface() = default;
    ProdLauncherDibSurface(int32_t w, int32_t h, uint32_t clear_rgba = prod_comic_palette::kDeepCelNavy);

    void resize_and_clear(int32_t w, int32_t h, uint32_t clear_rgba = prod_comic_palette::kDeepCelNavy);
    [[nodiscard]] bool is_valid() const noexcept;
    [[nodiscard]] uint32_t get_pixel_rgba(int32_t x, int32_t y) const noexcept;
    void set_pixel_rgba(int32_t x, int32_t y, uint32_t rgba) noexcept;
    [[nodiscard]] size_t count_color_pixels(uint32_t rgba) const noexcept;
    [[nodiscard]] std::vector<uint8_t> export_dib_bgra32() const;
};

struct ProdLauncherPaintResult {
    ProdLauncherRect physical_rect{};
    size_t           pixels_written     = 0u;
    size_t           ink_pixels_written = 0u;
    bool             ok                 = false;
};

class VjProdLauncherSettingsBridge {
public:
    VjProdLauncherSettingsBridge();

    void reset_to_defaults();

    // ---- Static DEC-004 Compliance ----
    [[nodiscard]] static constexpr ProdLauncherStaticCompliance static_compliance() noexcept {
        return ProdLauncherStaticCompliance{ true, false, false, false, false };
    }

    // ---- DPI & Static Tab State ----
    void set_dpi(uint32_t dpi) noexcept;
    [[nodiscard]] uint32_t dpi() const noexcept { return dpi_; }
    [[nodiscard]] int32_t scale_px(int32_t logical_px) const noexcept;

    bool set_active_tab(ProdLauncherTab tab) noexcept;
    [[nodiscard]] ProdLauncherTab active_tab() const noexcept { return active_tab_; }

    // ---- Trilingual UI Switching (zh_CN / en_US / ja_JP) ----
    void set_locale(ProdLauncherLocale locale) noexcept;
    bool set_locale_tag(std::string_view tag) noexcept;
    [[nodiscard]] ProdLauncherLocale locale() const noexcept { return settings_.ui_locale; }
    [[nodiscard]] std::string locale_tag() const;
    [[nodiscard]] std::string format_window_title() const;
    [[nodiscard]] std::string format_tab_label(ProdLauncherTab tab) const;
    [[nodiscard]] std::string format_launch_button() const;
    [[nodiscard]] std::string format_region_badge() const;

    // ---- ISO Drag-and-Drop & Header Probe ----
    [[nodiscard]] static bool is_supported_iso_extension(std::string_view path) noexcept;
    [[nodiscard]] ProdLauncherIsoProbe probe_iso_header_bytes(
        std::span<const uint8_t> header_bytes,
        std::string_view display_path = {}
    );
    [[nodiscard]] ProdLauncherIsoProbe handle_dropped_iso_file(const std::filesystem::path& iso_path);
    [[nodiscard]] const ProdLauncherIsoProbe& last_iso_probe() const noexcept { return last_probe_; }

    // ---- RuntimeConfig Migration & Clean Template Guard ----
    [[nodiscard]] const ProdLauncherSettings& settings() const noexcept { return settings_; }
    [[nodiscard]] ProdLauncherSettings& mutable_settings() noexcept { return settings_; }

    [[nodiscard]] static bool is_template_config_path(std::string_view path) noexcept;
    [[nodiscard]] static uint32_t detect_schema_version(std::string_view json_text) noexcept;

    [[nodiscard]] ProdLauncherMigrationReport load_and_migrate_json(
        std::string_view json_text,
        std::string_view fallback_iso_path = {}
    );
    [[nodiscard]] ProdLauncherMigrationReport load_and_migrate_file(
        const std::filesystem::path& path,
        std::string_view fallback_iso_path = {}
    );

    [[nodiscard]] std::string serialize_settings_json(bool force_empty_iso_path = false) const;
    [[nodiscard]] std::string export_clean_template_json() const;

    [[nodiscard]] bool save_settings_file(
        const std::filesystem::path& target_path,
        ProdLauncherMigrationReport& out_report,
        bool allow_template_if_empty_iso = false
    ) const;

    // ---- Pure Static Offscreen GDI/DIB Painters (DEC-004) ----
    [[nodiscard]] ProdLauncherPaintResult paint_region_badge(
        ProdLauncherDibSurface& dst,
        const ProdLauncherRect& logical_rect
    ) const;

    [[nodiscard]] ProdLauncherPaintResult paint_settings_panel_card(
        ProdLauncherDibSurface& dst,
        const ProdLauncherRect& logical_rect
    ) const;

private:
    static std::string json_escape(std::string_view raw);
    static bool extract_json_string(std::string_view json, std::string_view key, std::string& out_val);
    static bool extract_json_u32(std::string_view json, std::string_view key, uint32_t& out_val);
    static bool extract_json_bool(std::string_view json, std::string_view key, bool& out_val);
    static bool extract_json_float(std::string_view json, std::string_view key, float& out_val);
    static void fill_rect_clipped(
        ProdLauncherDibSurface& dst,
        const ProdLauncherRect& r,
        uint32_t rgba,
        size_t& pixels_written
    ) noexcept;
    static void stroke_rect_clipped(
        ProdLauncherDibSurface& dst,
        const ProdLauncherRect& r,
        int32_t thickness,
        uint32_t rgba,
        size_t& pixels_written,
        size_t& ink_pixels
    ) noexcept;

    ProdLauncherSettings settings_{};
    ProdLauncherIsoProbe last_probe_{};
    ProdLauncherTab      active_tab_ = ProdLauncherTab::General;
    uint32_t             dpi_        = kProdLauncherBaseDpi;
};

} // namespace vj::launcher
