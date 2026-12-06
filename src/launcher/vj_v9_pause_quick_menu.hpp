#pragma once

#include <cstdint>
#include <string>

namespace vj {

// Zero-Motion In-Game Pause Quick-Menu Model (DEC-004).
// Strictly zero animations, zero timers, zero <windows.h> in header.

enum class VjV9PauseMenuItem : uint8_t {
    ResumeGame = 0u,
    QuickSaveSlot = 1u,
    QuickLoadSlot = 2u,
    AspectRatio = 3u,
    Language = 4u,
    InputProfile = 5u,
    MasterVolume = 6u,
    QuitToDesktop = 7u,
    Count = 8u
};

enum class VjV9PauseActionKind : uint8_t {
    None = 0u,
    Resume = 1u,
    TriggerQuickSave = 2u,
    TriggerQuickLoad = 3u,
    SettingsChanged = 4u,
    Quit = 5u
};

struct VjV9PauseMenuState {
    bool open = false;
    VjV9PauseMenuItem cursor = VjV9PauseMenuItem::ResumeGame;
    uint8_t savestate_slot = 0u; // 0..9
    uint8_t aspect_index = 1u;   // 0=4:3, 1=16:9, 2=21:9
    uint8_t locale_index = 0u;   // 0=zh-CN, 1=en-US, 2=ja-JP
    uint8_t input_profile_index = 2u; // 0..3
    uint8_t volume_percent = 80u;     // 0..100 step 10
};

struct VjV9PauseActionResult {
    VjV9PauseActionKind action = VjV9PauseActionKind::None;
    uint8_t slot_index = 0u;
    std::string detail;
};

class VjV9PauseQuickMenu {
public:
    VjV9PauseQuickMenu() noexcept = default;

    void toggle_open() noexcept { state_.open = !state_.open; }
    void open() noexcept { state_.open = true; }
    void close() noexcept { state_.open = false; }

    void move_up() noexcept;
    void move_down() noexcept;
    [[nodiscard]] VjV9PauseActionResult adjust_left();
    [[nodiscard]] VjV9PauseActionResult adjust_right();
    [[nodiscard]] VjV9PauseActionResult confirm();

    [[nodiscard]] const VjV9PauseMenuState& state() const noexcept { return state_; }
    [[nodiscard]] const char* active_aspect_str() const noexcept;
    [[nodiscard]] const char* active_locale_str() const noexcept;
    [[nodiscard]] const char* active_input_profile_str() const noexcept;

private:
    VjV9PauseActionResult step_setting(int delta);
    VjV9PauseMenuState state_{};
};

} // namespace vj
