#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher Accessibility Panel (DEC-004)
// Holds subtitle scale (100..150 percent), high-contrast speech bubbles,
// Burnout/Zoom strobe flash dampening, and hold/toggle VFX assist preferences.
// Strictly ZERO timers, ZERO animations, ZERO Win32 headers, standalone C++20.
// ============================================================================

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace vj::launcher {

enum class A11yContrastPreset : uint8_t {
    StandardComic             = 0u,
    HighContrastDarkInk       = 1u,
    HighContrastYellowOnBlack = 2u
};

enum class A11yFlashDampenLevel : uint8_t {
    Off                  = 0u,
    Moderate             = 1u,
    StrictPhotosensitive = 2u
};

enum class A11yVfxAssistMode : uint8_t {
    HoldStandard    = 0u,
    ToggleSlow      = 1u,
    ToggleMachSpeed = 2u,
    ToggleAllVfx    = 3u
};

struct A11yComicSwatchOverride {
    uint32_t bubble_bg_rgba     = 0xFFFDF8FFu;
    uint32_t bubble_text_rgba   = 0x101014FFu;
    uint32_t bubble_border_rgba = 0x101014FFu;
    uint32_t outline_rgba       = 0x101014FFu;
    int32_t  outline_px         = 2;
    float    wcag_contrast      = 18.0f;
};

struct A11yPreferences {
    uint32_t             subtitle_scale_percent = 100u; // Clamped to [100, 150]
    bool                 high_contrast_bubbles  = false;
    A11yContrastPreset   contrast_preset        = A11yContrastPreset::StandardComic;
    A11yFlashDampenLevel flash_dampen           = A11yFlashDampenLevel::Off;
    A11yVfxAssistMode    vfx_assist_mode        = A11yVfxAssistMode::HoldStandard;
    bool                 bold_comic_outline     = false;
};

struct A11yStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_win32_headers      = false;
};

class VjLauncherAccessibilityPanel {
public:
    static constexpr uint32_t kMinSubtitleScalePct = 100u;
    static constexpr uint32_t kMaxSubtitleScalePct = 150u;

    VjLauncherAccessibilityPanel() = default;

    void reset_defaults() noexcept;

    // Clamps subtitle scale to [100, 150] percent.
    [[nodiscard]] static uint32_t clamp_subtitle_scale(uint32_t scale_pct) noexcept;

    void set_subtitle_scale_percent(uint32_t scale_pct) noexcept;
    void set_high_contrast_bubbles(bool enabled) noexcept;
    void set_contrast_preset(A11yContrastPreset preset) noexcept;
    void set_flash_dampen_level(A11yFlashDampenLevel level) noexcept;
    void set_vfx_assist_mode(A11yVfxAssistMode mode) noexcept;
    void set_bold_comic_outline(bool enabled) noexcept;

    [[nodiscard]] const A11yPreferences& preferences() const noexcept { return prefs_; }
    [[nodiscard]] float subtitle_scale_factor() const noexcept {
        return static_cast<float>(prefs_.subtitle_scale_percent) / 100.0f;
    }

    // Dampens Burnout / Zoom-In strobe flash intensity [0.0..1.0] per active FlashGuard level.
    [[nodiscard]] float max_strobe_luma_gain() const noexcept;
    [[nodiscard]] float dampen_strobe_flash(float raw_flash_01) const noexcept;

    // Computes active comic speech-bubble swatch overrides & WCAG contrast ratio.
    [[nodiscard]] A11yComicSwatchOverride resolve_comic_swatch() const noexcept;
    [[nodiscard]] static float compute_wcag_contrast(uint32_t rgba_a, uint32_t rgba_b) noexcept;

    // Deterministic JSON serialization and file persistence roundtrip.
    [[nodiscard]] std::string serialize_json() const;
    [[nodiscard]] bool deserialize_json(std::string_view json_text, std::string& out_err);

    [[nodiscard]] bool save_to_file(const std::filesystem::path& path, std::string& out_err) const;
    [[nodiscard]] bool load_from_file(const std::filesystem::path& path, std::string& out_err);

    // DEC-004 static-only compliance descriptor.
    [[nodiscard]] static constexpr A11yStaticCompliance static_compliance() noexcept {
        return A11yStaticCompliance{true, false, false, false};
    }

private:
    static float srgb_channel_to_linear(uint8_t c) noexcept;
    static float relative_luminance(uint32_t rgba) noexcept;
    static bool extract_raw_value(std::string_view json, std::string_view key, std::string& out_raw);
    static bool parse_u32(std::string_view raw, uint32_t& out_val) noexcept;
    static bool parse_bool(std::string_view raw, bool& out_val) noexcept;

    A11yPreferences prefs_{};
};

} // namespace vj::launcher
