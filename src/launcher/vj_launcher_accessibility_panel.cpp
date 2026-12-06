#include "vj_launcher_accessibility_panel.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <sstream>

namespace vj::launcher {

void VjLauncherAccessibilityPanel::reset_defaults() noexcept {
    prefs_ = A11yPreferences{};
}

uint32_t VjLauncherAccessibilityPanel::clamp_subtitle_scale(uint32_t scale_pct) noexcept {
    if (scale_pct < kMinSubtitleScalePct) {
        return kMinSubtitleScalePct;
    }
    if (scale_pct > kMaxSubtitleScalePct) {
        return kMaxSubtitleScalePct;
    }
    return scale_pct;
}

void VjLauncherAccessibilityPanel::set_subtitle_scale_percent(uint32_t scale_pct) noexcept {
    prefs_.subtitle_scale_percent = clamp_subtitle_scale(scale_pct);
}

void VjLauncherAccessibilityPanel::set_high_contrast_bubbles(bool enabled) noexcept {
    prefs_.high_contrast_bubbles = enabled;
    if (enabled && prefs_.contrast_preset == A11yContrastPreset::StandardComic) {
        prefs_.contrast_preset = A11yContrastPreset::HighContrastDarkInk;
    } else if (!enabled) {
        prefs_.contrast_preset = A11yContrastPreset::StandardComic;
    }
}

void VjLauncherAccessibilityPanel::set_contrast_preset(A11yContrastPreset preset) noexcept {
    prefs_.contrast_preset = preset;
    prefs_.high_contrast_bubbles = (preset != A11yContrastPreset::StandardComic);
}

void VjLauncherAccessibilityPanel::set_flash_dampen_level(A11yFlashDampenLevel level) noexcept {
    prefs_.flash_dampen = level;
}

void VjLauncherAccessibilityPanel::set_vfx_assist_mode(A11yVfxAssistMode mode) noexcept {
    prefs_.vfx_assist_mode = mode;
}

void VjLauncherAccessibilityPanel::set_bold_comic_outline(bool enabled) noexcept {
    prefs_.bold_comic_outline = enabled;
}

float VjLauncherAccessibilityPanel::max_strobe_luma_gain() const noexcept {
    switch (prefs_.flash_dampen) {
        case A11yFlashDampenLevel::Off:                  return 1.00f;
        case A11yFlashDampenLevel::Moderate:             return 0.50f;
        case A11yFlashDampenLevel::StrictPhotosensitive: return 0.20f;
    }
    return 1.00f;
}

float VjLauncherAccessibilityPanel::dampen_strobe_flash(float raw_flash_01) const noexcept {
    const float clamped = std::clamp<float>(raw_flash_01, 0.0f, 1.0f);
    return clamped * max_strobe_luma_gain();
}

float VjLauncherAccessibilityPanel::srgb_channel_to_linear(uint8_t c) noexcept {
    const float v = static_cast<float>(c) / 255.0f;
    if (v <= 0.04045f) {
        return v / 12.92f;
    }
    return std::pow((v + 0.055f) / 1.055f, 2.4f);
}

float VjLauncherAccessibilityPanel::relative_luminance(uint32_t rgba) noexcept {
    const uint8_t r = static_cast<uint8_t>((rgba >> 24u) & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((rgba >> 16u) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>((rgba >> 8u) & 0xFFu);
    return 0.2126f * srgb_channel_to_linear(r) +
           0.7152f * srgb_channel_to_linear(g) +
           0.0722f * srgb_channel_to_linear(b);
}

float VjLauncherAccessibilityPanel::compute_wcag_contrast(uint32_t rgba_a, uint32_t rgba_b) noexcept {
    const float la = relative_luminance(rgba_a);
    const float lb = relative_luminance(rgba_b);
    const float hi = std::max<float>(la, lb);
    const float lo = std::min<float>(la, lb);
    return (hi + 0.05f) / (lo + 0.05f);
}

A11yComicSwatchOverride VjLauncherAccessibilityPanel::resolve_comic_swatch() const noexcept {
    A11yComicSwatchOverride sw{};
    const A11yContrastPreset effective = prefs_.high_contrast_bubbles
        ? (prefs_.contrast_preset == A11yContrastPreset::StandardComic
               ? A11yContrastPreset::HighContrastDarkInk
               : prefs_.contrast_preset)
        : A11yContrastPreset::StandardComic;

    switch (effective) {
        case A11yContrastPreset::StandardComic:
            sw.bubble_bg_rgba = 0xFFFDF8FFu;     // Warm comic paper
            sw.bubble_text_rgba = 0x101014FFu;   // Deep ink black
            sw.bubble_border_rgba = 0x101014FFu;
            sw.outline_rgba = 0x101014FFu;
            sw.outline_px = prefs_.bold_comic_outline ? 3 : 2;
            break;
        case A11yContrastPreset::HighContrastDarkInk:
            sw.bubble_bg_rgba = 0x0A0A0EFFu;     // Solid matte ink black
            sw.bubble_text_rgba = 0xFFFFFFFFu;   // Pure white
            sw.bubble_border_rgba = 0xFFFFFFFFu;
            sw.outline_rgba = 0x000000FFu;
            sw.outline_px = prefs_.bold_comic_outline ? 4 : 3;
            break;
        case A11yContrastPreset::HighContrastYellowOnBlack:
            sw.bubble_bg_rgba = 0x000000FFu;     // Pure black
            sw.bubble_text_rgba = 0xFFE94AFFu;   // High-visibility VFX yellow
            sw.bubble_border_rgba = 0xFFE94AFFu;
            sw.outline_rgba = 0x000000FFu;
            sw.outline_px = prefs_.bold_comic_outline ? 4 : 3;
            break;
    }

    sw.wcag_contrast = compute_wcag_contrast(sw.bubble_bg_rgba, sw.bubble_text_rgba);
    return sw;
}

std::string VjLauncherAccessibilityPanel::serialize_json() const {
    std::ostringstream oss;
    oss << "{\n"
        << "  \"subtitle_scale_percent\": " << prefs_.subtitle_scale_percent << ",\n"
        << "  \"high_contrast_bubbles\": " << (prefs_.high_contrast_bubbles ? "true" : "false") << ",\n"
        << "  \"contrast_preset\": " << static_cast<uint32_t>(prefs_.contrast_preset) << ",\n"
        << "  \"flash_dampen\": " << static_cast<uint32_t>(prefs_.flash_dampen) << ",\n"
        << "  \"vfx_assist_mode\": " << static_cast<uint32_t>(prefs_.vfx_assist_mode) << ",\n"
        << "  \"bold_comic_outline\": " << (prefs_.bold_comic_outline ? "true" : "false") << "\n"
        << "}\n";
    return oss.str();
}

bool VjLauncherAccessibilityPanel::extract_raw_value(std::string_view json,
                                                     std::string_view key,
                                                     std::string& out_raw) {
    out_raw.clear();
    const std::string quoted = "\"" + std::string(key) + "\"";
    const std::size_t kpos = json.find(quoted);
    if (kpos == std::string_view::npos) {
        return false;
    }
    std::size_t pos = json.find(':', kpos + quoted.size());
    if (pos == std::string_view::npos) {
        return false;
    }
    ++pos;
    while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
        ++pos;
    }
    const std::size_t start = pos;
    while (pos < json.size() && json[pos] != ',' && json[pos] != '}' && json[pos] != '\r' && json[pos] != '\n') {
        ++pos;
    }
    while (pos > start && (json[pos - 1u] == ' ' || json[pos - 1u] == '\t')) {
        --pos;
    }
    if (pos <= start) {
        return false;
    }
    out_raw.assign(json.substr(start, pos - start));
    return true;
}

bool VjLauncherAccessibilityPanel::parse_u32(std::string_view raw, uint32_t& out_val) noexcept {
    uint32_t v = 0u;
    const auto res = std::from_chars(raw.data(), raw.data() + raw.size(), v);
    if (res.ec != std::errc{} || res.ptr != raw.data() + raw.size()) {
        return false;
    }
    out_val = v;
    return true;
}

bool VjLauncherAccessibilityPanel::parse_bool(std::string_view raw, bool& out_val) noexcept {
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

bool VjLauncherAccessibilityPanel::deserialize_json(std::string_view json_text, std::string& out_err) {
    out_err.clear();
    A11yPreferences parsed{};
    std::string raw;

    if (!extract_raw_value(json_text, "subtitle_scale_percent", raw)) {
        out_err = "Missing subtitle_scale_percent field.";
        return false;
    }
    uint32_t scale_val = 100u;
    if (!parse_u32(raw, scale_val)) {
        out_err = "Invalid subtitle_scale_percent value.";
        return false;
    }
    parsed.subtitle_scale_percent = clamp_subtitle_scale(scale_val);

    if (!extract_raw_value(json_text, "high_contrast_bubbles", raw) ||
        !parse_bool(raw, parsed.high_contrast_bubbles)) {
        out_err = "Invalid or missing high_contrast_bubbles field.";
        return false;
    }

    uint32_t preset_u32 = 0u;
    if (!extract_raw_value(json_text, "contrast_preset", raw) ||
        !parse_u32(raw, preset_u32) || preset_u32 > 2u) {
        out_err = "Invalid or missing contrast_preset field.";
        return false;
    }
    parsed.contrast_preset = static_cast<A11yContrastPreset>(preset_u32);

    uint32_t flash_u32 = 0u;
    if (!extract_raw_value(json_text, "flash_dampen", raw) ||
        !parse_u32(raw, flash_u32) || flash_u32 > 2u) {
        out_err = "Invalid or missing flash_dampen field.";
        return false;
    }
    parsed.flash_dampen = static_cast<A11yFlashDampenLevel>(flash_u32);

    uint32_t assist_u32 = 0u;
    if (!extract_raw_value(json_text, "vfx_assist_mode", raw) ||
        !parse_u32(raw, assist_u32) || assist_u32 > 3u) {
        out_err = "Invalid or missing vfx_assist_mode field.";
        return false;
    }
    parsed.vfx_assist_mode = static_cast<A11yVfxAssistMode>(assist_u32);

    if (!extract_raw_value(json_text, "bold_comic_outline", raw) ||
        !parse_bool(raw, parsed.bold_comic_outline)) {
        out_err = "Invalid or missing bold_comic_outline field.";
        return false;
    }

    prefs_ = parsed;
    return true;
}

bool VjLauncherAccessibilityPanel::save_to_file(const std::filesystem::path& path,
                                                std::string& out_err) const {
    out_err.clear();
    const std::string data = serialize_json();
    {
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            out_err = "Failed to open accessibility config file for writing.";
            return false;
        }
        ofs.write(data.data(), static_cast<std::streamsize>(data.size()));
        if (!ofs) {
            out_err = "Failed while writing accessibility config file.";
            return false;
        }
        ofs.flush();
    } // stream closed strictly before returning
    return true;
}

bool VjLauncherAccessibilityPanel::load_from_file(const std::filesystem::path& path,
                                                  std::string& out_err) {
    out_err.clear();
    std::string content;
    {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs.is_open()) {
            out_err = "Failed to open accessibility config file for reading.";
            return false;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        content = oss.str();
    } // stream closed strictly before returning
    return deserialize_json(content, out_err);
}

} // namespace vj::launcher
