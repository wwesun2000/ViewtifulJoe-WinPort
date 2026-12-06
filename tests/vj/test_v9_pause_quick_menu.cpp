#include "../../src/launcher/vj_v9_pause_quick_menu.hpp"

#include <cassert>
#include <cstring>
#include <iostream>

int main() {
    using namespace vj;

    VjV9PauseQuickMenu menu{};
    assert(!menu.state().open);
    menu.open();
    assert(menu.state().open);

    // QuickSaveSlot -> step to slot 3 and confirm
    menu.move_down();
    assert(menu.state().cursor == VjV9PauseMenuItem::QuickSaveSlot);
    (void)menu.adjust_right();
    (void)menu.adjust_right();
    (void)menu.adjust_right();
    const auto save_act = menu.confirm();
    assert(save_act.action == VjV9PauseActionKind::TriggerQuickSave);
    assert(save_act.slot_index == 3u);

    // QuickLoadSlot -> confirm
    menu.move_down();
    const auto load_act = menu.confirm();
    assert(load_act.action == VjV9PauseActionKind::TriggerQuickLoad);
    assert(load_act.slot_index == 3u);

    // AspectRatio -> 21:9
    menu.move_down();
    (void)menu.adjust_right();
    assert(std::strcmp(menu.active_aspect_str(), "21:9") == 0);

    // Language -> en-US -> ja-JP
    menu.move_down();
    (void)menu.adjust_right();
    assert(std::strcmp(menu.active_locale_str(), "en-US") == 0);
    (void)menu.adjust_right();
    assert(std::strcmp(menu.active_locale_str(), "ja-JP") == 0);

    // InputProfile & Volume
    menu.move_down();
    (void)menu.adjust_left();
    assert(std::strcmp(menu.active_input_profile_str(), "ModernActionGamepad") == 0);
    menu.move_down();
    (void)menu.adjust_right();
    (void)menu.adjust_right();
    (void)menu.adjust_right();
    assert(menu.state().volume_percent == 100u);

    // QuitToDesktop
    menu.move_down();
    const auto quit_act = menu.confirm();
    assert(quit_act.action == VjV9PauseActionKind::Quit);
    assert(!menu.state().open);

    std::cout << "[PASS] test_v9_pause_quick_menu (all checks OK)\n";
    return 0;
}
