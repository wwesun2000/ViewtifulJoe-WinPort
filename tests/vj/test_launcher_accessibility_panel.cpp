#include "vj_launcher_accessibility_panel.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
    }
}

#define CHECK(x) check((x), #x, __LINE__)

bool approx_eq(float a, float b, float eps = 0.01f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::launcher;
    namespace fs = std::filesystem;

    // 1. DEC-004 static compliance verification
    constexpr auto comp = VjLauncherAccessibilityPanel::static_compliance();
    CHECK(comp.zero_motion_static_only);
    CHECK(!comp.uses_timers);
    CHECK(!comp.uses_animations);
    CHECK(!comp.uses_win32_headers);

    // 2. Subtitle scale clamping (100..150 percent)
    VjLauncherAccessibilityPanel panel;
    CHECK(panel.preferences().subtitle_scale_percent == 100u);
    CHECK(approx_eq(panel.subtitle_scale_factor(), 1.00f));

    panel.set_subtitle_scale_percent(50u);
    CHECK(panel.preferences().subtitle_scale_percent == 100u);

    panel.set_subtitle_scale_percent(125u);
    CHECK(panel.preferences().subtitle_scale_percent == 125u);
    CHECK(approx_eq(panel.subtitle_scale_factor(), 1.25f));

    panel.set_subtitle_scale_percent(220u);
    CHECK(panel.preferences().subtitle_scale_percent == 150u);
    CHECK(approx_eq(panel.subtitle_scale_factor(), 1.50f));

    // 3. Burnout / Zoom strobe flash dampening (FlashGuard)
    panel.set_flash_dampen_level(A11yFlashDampenLevel::Off);
    CHECK(approx_eq(panel.dampen_strobe_flash(1.0f), 1.00f));

    panel.set_flash_dampen_level(A11yFlashDampenLevel::Moderate);
    CHECK(approx_eq(panel.dampen_strobe_flash(1.0f), 0.50f));
    CHECK(approx_eq(panel.dampen_strobe_flash(0.6f), 0.30f));

    panel.set_flash_dampen_level(A11yFlashDampenLevel::StrictPhotosensitive);
    CHECK(approx_eq(panel.dampen_strobe_flash(1.0f), 0.20f));
    CHECK(approx_eq(panel.dampen_strobe_flash(2.0f), 0.20f)); // Input clamped to 1.0
    CHECK(approx_eq(panel.dampen_strobe_flash(-0.5f), 0.0f));

    // 4. High-contrast comic swatch overrides & WCAG AAA contrast (>= 7.0)
    panel.set_high_contrast_bubbles(false);
    const auto sw_std = panel.resolve_comic_swatch();
    CHECK(sw_std.bubble_bg_rgba == 0xFFFDF8FFu);
    CHECK(sw_std.bubble_text_rgba == 0x101014FFu);
    CHECK(sw_std.outline_px == 2);
    CHECK(sw_std.wcag_contrast >= 15.0f);

    panel.set_high_contrast_bubbles(true);
    panel.set_bold_comic_outline(true);
    const auto sw_dark = panel.resolve_comic_swatch();
    CHECK(sw_dark.bubble_bg_rgba == 0x0A0A0EFFu);
    CHECK(sw_dark.bubble_text_rgba == 0xFFFFFFFFu);
    CHECK(sw_dark.outline_px == 4);
    CHECK(sw_dark.wcag_contrast >= 18.0f);

    panel.set_contrast_preset(A11yContrastPreset::HighContrastYellowOnBlack);
    const auto sw_yel = panel.resolve_comic_swatch();
    CHECK(sw_yel.bubble_bg_rgba == 0x000000FFu);
    CHECK(sw_yel.bubble_text_rgba == 0xFFE94AFFu);
    CHECK(sw_yel.wcag_contrast >= 14.0f);

    // 5. Hold/Toggle VFX assist & JSON persistence roundtrip via temp_directory_path
    panel.set_subtitle_scale_percent(135u);
    panel.set_vfx_assist_mode(A11yVfxAssistMode::ToggleAllVfx);
    panel.set_flash_dampen_level(A11yFlashDampenLevel::StrictPhotosensitive);
    panel.set_bold_comic_outline(true);

    const auto stamp = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const fs::path tmp_file = fs::temp_directory_path() /
        ("vj_work62_a11y_" + std::to_string(stamp) + ".json");

    std::string err;
    CHECK(panel.save_to_file(tmp_file, err));
    CHECK(err.empty());

    VjLauncherAccessibilityPanel restored;
    CHECK(restored.load_from_file(tmp_file, err));
    CHECK(err.empty());
    CHECK(restored.preferences().subtitle_scale_percent == 135u);
    CHECK(restored.preferences().high_contrast_bubbles);
    CHECK(restored.preferences().contrast_preset == A11yContrastPreset::HighContrastYellowOnBlack);
    CHECK(restored.preferences().flash_dampen == A11yFlashDampenLevel::StrictPhotosensitive);
    CHECK(restored.preferences().vfx_assist_mode == A11yVfxAssistMode::ToggleAllVfx);
    CHECK(restored.preferences().bold_comic_outline);

    // Out-of-range scale inside JSON is safely clamped on load
    const std::string clamped_json =
        "{\"subtitle_scale_percent\":999,\"high_contrast_bubbles\":false,"
        "\"contrast_preset\":0,\"flash_dampen\":1,\"vfx_assist_mode\":2,\"bold_comic_outline\":false}";
    CHECK(restored.deserialize_json(clamped_json, err));
    CHECK(restored.preferences().subtitle_scale_percent == 150u);
    CHECK(restored.preferences().vfx_assist_mode == A11yVfxAssistMode::ToggleMachSpeed);

    // Malformed JSON rejected cleanly
    CHECK(!restored.deserialize_json("{\"subtitle_scale_percent\": \"bad\"}", err));
    CHECK(!err.empty());

    // Remove temp file after streams closed
    std::error_code ec;
    fs::remove(tmp_file, ec);
    CHECK(!fs::exists(tmp_file, ec));

    std::cout << "VjLauncherAccessibilityPanel tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 24) ? 0 : 1;
}
