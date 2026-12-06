#include "vj_launcher_keyboard_hints.hpp"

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

} // namespace

int main() {
    using namespace vj::launcher;

    // 1. DEC-004 zero-motion static compliance
    constexpr auto comp = VjLauncherKeyboardHints::static_compliance();
    CHECK(comp.zero_motion_static_only);
    CHECK(!comp.uses_timers);
    CHECK(!comp.uses_animations);
    CHECK(!comp.uses_win32_headers);

    // 2. Locale tag parsing
    CHECK(VjLauncherKeyboardHints::parse_locale("zh_CN") == KeyHintLocale::ZhCn);
    CHECK(VjLauncherKeyboardHints::parse_locale("en_US") == KeyHintLocale::EnUs);
    CHECK(VjLauncherKeyboardHints::parse_locale("ja_JP") == KeyHintLocale::JaJp);

    VjLauncherKeyboardHints hints;

    // 3. XInput mode across zh_CN, en_US, ja_JP
    hints.set_device_mode(KeyHintDeviceMode::XInput);
    hints.set_locale(KeyHintLocale::ZhCn);
    const auto bar_zh_xi = hints.build_hint_bar(10u, 140u);
    CHECK(bar_zh_xi.items.size() == 6u);
    CHECK(bar_zh_xi.device_mode == KeyHintDeviceMode::XInput);
    CHECK(bar_zh_xi.items[0u].formatted_chip == "[LT] 慢动作");
    CHECK(bar_zh_xi.items[1u].formatted_chip == "[RT] 极速");
    CHECK(bar_zh_xi.items[2u].formatted_chip == "[RB] 镜头拉近");
    CHECK(bar_zh_xi.items[3u].formatted_chip == "[X] 拳击");
    CHECK(bar_zh_xi.items[4u].formatted_chip == "[Y] 踢击");
    CHECK(bar_zh_xi.items[5u].formatted_chip == "[A] 跳跃");
    CHECK(VjLauncherKeyboardHints::is_valid_utf8(bar_zh_xi.joined_bar_text));

    hints.set_locale(KeyHintLocale::EnUs);
    const auto bar_en_xi = hints.build_hint_bar(10u, 140u);
    CHECK(bar_en_xi.items[0u].formatted_chip == "[LT] SLOW");
    CHECK(bar_en_xi.items[1u].formatted_chip == "[RT] MACH SPEED");
    CHECK(bar_en_xi.items[2u].formatted_chip == "[RB] ZOOM IN");
    CHECK(bar_en_xi.items[3u].formatted_chip == "[X] PUNCH");
    CHECK(bar_en_xi.items[4u].formatted_chip == "[Y] KICK");
    CHECK(bar_en_xi.items[5u].formatted_chip == "[A] JUMP");

    hints.set_locale(KeyHintLocale::JaJp);
    const auto bar_ja_xi = hints.build_hint_bar(10u, 160u);
    CHECK(bar_ja_xi.items[0u].formatted_chip == "[LT] スロー");
    CHECK(bar_ja_xi.items[1u].formatted_chip == "[RT] マックスピード");
    CHECK(bar_ja_xi.items[2u].formatted_chip == "[RB] ズームイン");
    CHECK(bar_ja_xi.items[3u].formatted_chip == "[X] パンチ");
    CHECK(bar_ja_xi.items[4u].formatted_chip == "[Y] キック");
    CHECK(bar_ja_xi.items[5u].formatted_chip == "[A] ジャンプ");
    CHECK(VjLauncherKeyboardHints::is_valid_utf8(bar_ja_xi.joined_bar_text));

    // 4. Switch to Keyboard mode
    hints.set_device_mode(KeyHintDeviceMode::Keyboard);
    hints.set_locale(KeyHintLocale::ZhCn);
    const auto bar_zh_kb = hints.build_hint_bar(10u, 140u);
    CHECK(bar_zh_kb.device_mode == KeyHintDeviceMode::Keyboard);
    CHECK(bar_zh_kb.items[0u].active_glyph == "Shift");
    CHECK(bar_zh_kb.items[1u].active_glyph == "Ctrl");
    CHECK(bar_zh_kb.items[5u].active_glyph == "Space");
    CHECK(bar_zh_kb.items[5u].formatted_chip == "[Space] 跳跃");

    // 5. Custom binding override & UTF-8 safe glyph truncation (never splits multi-byte chars)
    CHECK(hints.set_binding(KeyHintAction::Slow, "LEFT_TRIGGER_LONG", "左肩键超级长名称按键"));
    const auto bar_trunc = hints.build_hint_bar(8u, 40u);
    CHECK(bar_trunc.any_truncated);
    CHECK(bar_trunc.items[0u].glyph_truncated);
    CHECK(VjLauncherKeyboardHints::measure_display_cols(bar_trunc.items[0u].active_glyph) <= 8u);
    CHECK(VjLauncherKeyboardHints::is_valid_utf8(bar_trunc.items[0u].active_glyph));
    CHECK(bar_trunc.total_display_cols <= 40u);
    CHECK(VjLauncherKeyboardHints::is_valid_utf8(bar_trunc.joined_bar_text));

    // Switch back to XInput with long ASCII glyph -> also cleanly truncated to <= 8 cols
    hints.set_device_mode(KeyHintDeviceMode::XInput);
    const auto bar_xi_trunc = hints.build_hint_bar(8u, 120u);
    CHECK(bar_xi_trunc.items[0u].glyph_truncated);
    CHECK(bar_xi_trunc.items[0u].active_glyph.size() <= 8u);
    CHECK(bar_xi_trunc.items[0u].active_glyph.ends_with(".."));

    std::cout << "VjLauncherKeyboardHints tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 24) ? 0 : 1;
}
