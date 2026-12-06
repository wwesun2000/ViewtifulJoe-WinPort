#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher Localized Keycap / Controller
// Glyphs Hint Bar (DEC-004 Strictly Static Zero-Motion Model)
// Formats localized legend labels (zh_CN / en_US / ja_JP) mapping GameCube
// actions (SLOW, MACH SPEED, ZOOM IN, PUNCH, KICK, JUMP) to active XInput
// or Keyboard bindings with UTF-8 safe glyph truncation.
// Zero Win32 headers, zero timers, zero animations, standalone C++20.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::launcher {

enum class KeyHintLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class KeyHintDeviceMode : uint8_t {
    XInput   = 0u,
    Keyboard = 1u
};

enum class KeyHintAction : uint8_t {
    Slow      = 0u,
    MachSpeed = 1u,
    ZoomIn    = 2u,
    Punch     = 3u,
    Kick      = 4u,
    Jump      = 5u,
    Count     = 6u
};

struct KeyHintBinding {
    KeyHintAction action = KeyHintAction::Slow;
    std::string   gc_button_tag{};
    std::string   xinput_glyph{};
    std::string   keyboard_keycap{};
};

struct KeyHintItem {
    KeyHintAction action           = KeyHintAction::Slow;
    std::string   gc_button_tag{};
    std::string   active_glyph{};
    std::string   localized_label{};
    std::string   formatted_chip{};
    bool          glyph_truncated  = false;
};

struct KeyHintBarOutput {
    KeyHintLocale            locale             = KeyHintLocale::ZhCn;
    KeyHintDeviceMode        device_mode        = KeyHintDeviceMode::XInput;
    std::vector<KeyHintItem> items{};
    std::string              joined_bar_text{};
    std::size_t              total_display_cols = 0u;
    bool                     any_truncated      = false;
};

struct KeyHintStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_win32_headers      = false;
};

class VjLauncherKeyboardHints {
public:
    static constexpr std::size_t kActionCount = static_cast<std::size_t>(KeyHintAction::Count);

    VjLauncherKeyboardHints();

    void reset_default_bindings();

    void set_locale(KeyHintLocale locale) noexcept { locale_ = locale; }
    [[nodiscard]] KeyHintLocale locale() const noexcept { return locale_; }

    void set_device_mode(KeyHintDeviceMode mode) noexcept { device_mode_ = mode; }
    [[nodiscard]] KeyHintDeviceMode device_mode() const noexcept { return device_mode_; }

    // Updates XInput glyph and Keyboard keycap for a specific GameCube action.
    bool set_binding(KeyHintAction action,
                     std::string xinput_glyph,
                     std::string keyboard_keycap);

    [[nodiscard]] const KeyHintBinding& binding_for(KeyHintAction action) const noexcept;

    // Parses locale tags such as "zh_CN", "en_US", "ja_JP".
    [[nodiscard]] static KeyHintLocale parse_locale(std::string_view tag) noexcept;

    // Returns localized display label for a GameCube action.
    [[nodiscard]] static std::string localized_action_label(KeyHintAction action,
                                                            KeyHintLocale locale);

    // UTF-8 CJK/Latin display column measurement (ASCII=1, CJK/fullwidth=2).
    [[nodiscard]] static std::size_t measure_display_cols(std::string_view utf8_text) noexcept;

    // Validates that a string contains only complete, valid UTF-8 codepoint sequences.
    [[nodiscard]] static bool is_valid_utf8(std::string_view s) noexcept;

    // Truncates a UTF-8 glyph or bar string to <= max_cols without splitting multi-byte codepoints.
    [[nodiscard]] static std::string truncate_utf8_cols(std::string_view utf8_text,
                                                        std::size_t max_cols,
                                                        bool& out_truncated);

    // Builds the full static hint bar for the active locale and device mode.
    [[nodiscard]] KeyHintBarOutput build_hint_bar(std::size_t max_glyph_cols = 10u,
                                                  std::size_t max_bar_cols = 120u) const;

    // DEC-004 static-only compliance descriptor.
    [[nodiscard]] static constexpr KeyHintStaticCompliance static_compliance() noexcept {
        return KeyHintStaticCompliance{true, false, false, false};
    }

private:
    static uint32_t decode_utf8_step(std::string_view s, std::size_t& idx, std::size_t& out_len) noexcept;
    static std::size_t cp_cols(uint32_t cp) noexcept;

    KeyHintLocale                              locale_      = KeyHintLocale::ZhCn;
    KeyHintDeviceMode                          device_mode_ = KeyHintDeviceMode::XInput;
    std::array<KeyHintBinding, kActionCount>   bindings_{};
};

} // namespace vj::launcher
