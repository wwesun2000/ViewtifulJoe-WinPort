#include "vj_v9_pause_quick_menu.hpp"

#include <algorithm>

namespace vj {

void VjV9PauseQuickMenu::move_up() noexcept {
    if (!state_.open) {
        return;
    }
    const uint8_t cur = static_cast<uint8_t>(state_.cursor);
    const uint8_t total = static_cast<uint8_t>(VjV9PauseMenuItem::Count);
    state_.cursor = static_cast<VjV9PauseMenuItem>((cur + total - 1u) % total);
}

void VjV9PauseQuickMenu::move_down() noexcept {
    if (!state_.open) {
        return;
    }
    const uint8_t cur = static_cast<uint8_t>(state_.cursor);
    const uint8_t total = static_cast<uint8_t>(VjV9PauseMenuItem::Count);
    state_.cursor = static_cast<VjV9PauseMenuItem>((cur + 1u) % total);
}

VjV9PauseActionResult VjV9PauseQuickMenu::step_setting(int delta) {
    VjV9PauseActionResult res{};
    if (!state_.open) {
        return res;
    }
    switch (state_.cursor) {
        case VjV9PauseMenuItem::QuickSaveSlot:
        case VjV9PauseMenuItem::QuickLoadSlot: {
            const int next = (static_cast<int>(state_.savestate_slot) + delta + 10) % 10;
            state_.savestate_slot = static_cast<uint8_t>(next);
            res.action = VjV9PauseActionKind::SettingsChanged;
            res.slot_index = state_.savestate_slot;
            res.detail = "savestate_slot";
            break;
        }
        case VjV9PauseMenuItem::AspectRatio: {
            const int next = (static_cast<int>(state_.aspect_index) + delta + 3) % 3;
            state_.aspect_index = static_cast<uint8_t>(next);
            res.action = VjV9PauseActionKind::SettingsChanged;
            res.detail = active_aspect_str();
            break;
        }
        case VjV9PauseMenuItem::Language: {
            const int next = (static_cast<int>(state_.locale_index) + delta + 3) % 3;
            state_.locale_index = static_cast<uint8_t>(next);
            res.action = VjV9PauseActionKind::SettingsChanged;
            res.detail = active_locale_str();
            break;
        }
        case VjV9PauseMenuItem::InputProfile: {
            const int next = (static_cast<int>(state_.input_profile_index) + delta + 4) % 4;
            state_.input_profile_index = static_cast<uint8_t>(next);
            res.action = VjV9PauseActionKind::SettingsChanged;
            res.detail = active_input_profile_str();
            break;
        }
        case VjV9PauseMenuItem::MasterVolume: {
            const int next = std::clamp(static_cast<int>(state_.volume_percent) + delta * 10, 0, 100);
            state_.volume_percent = static_cast<uint8_t>(next);
            res.action = VjV9PauseActionKind::SettingsChanged;
            res.detail = "volume";
            break;
        }
        default:
            break;
    }
    return res;
}

VjV9PauseActionResult VjV9PauseQuickMenu::adjust_left() {
    return step_setting(-1);
}

VjV9PauseActionResult VjV9PauseQuickMenu::adjust_right() {
    return step_setting(1);
}

VjV9PauseActionResult VjV9PauseQuickMenu::confirm() {
    VjV9PauseActionResult res{};
    if (!state_.open) {
        return res;
    }
    switch (state_.cursor) {
        case VjV9PauseMenuItem::ResumeGame:
            state_.open = false;
            res.action = VjV9PauseActionKind::Resume;
            res.detail = "resume";
            break;
        case VjV9PauseMenuItem::QuickSaveSlot:
            res.action = VjV9PauseActionKind::TriggerQuickSave;
            res.slot_index = state_.savestate_slot;
            res.detail = "quick_save";
            break;
        case VjV9PauseMenuItem::QuickLoadSlot:
            res.action = VjV9PauseActionKind::TriggerQuickLoad;
            res.slot_index = state_.savestate_slot;
            res.detail = "quick_load";
            break;
        case VjV9PauseMenuItem::QuitToDesktop:
            state_.open = false;
            res.action = VjV9PauseActionKind::Quit;
            res.detail = "quit";
            break;
        default:
            res = step_setting(1);
            break;
    }
    return res;
}

const char* VjV9PauseQuickMenu::active_aspect_str() const noexcept {
    static constexpr const char* kAspects[3] = {"4:3", "16:9", "21:9"};
    return kAspects[state_.aspect_index % 3u];
}

const char* VjV9PauseQuickMenu::active_locale_str() const noexcept {
    static constexpr const char* kLocales[3] = {"zh-CN", "en-US", "ja-JP"};
    return kLocales[state_.locale_index % 3u];
}

const char* VjV9PauseQuickMenu::active_input_profile_str() const noexcept {
    static constexpr const char* kProfiles[4] = {
        "GameCubeClassicGamepad",
        "ModernActionGamepad",
        "KeyboardActionWASD",
        "KeyboardArrowClassic"
    };
    return kProfiles[state_.input_profile_index % 4u];
}

} // namespace vj
