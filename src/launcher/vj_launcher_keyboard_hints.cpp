#include "vj_launcher_keyboard_hints.hpp"

#include <cctype>

namespace vj::launcher {

VjLauncherKeyboardHints::VjLauncherKeyboardHints() {
    reset_default_bindings();
}

void VjLauncherKeyboardHints::reset_default_bindings() {
    bindings_[static_cast<std::size_t>(KeyHintAction::Slow)] =
        KeyHintBinding{KeyHintAction::Slow, "GC-L", "LT", "Shift"};
    bindings_[static_cast<std::size_t>(KeyHintAction::MachSpeed)] =
        KeyHintBinding{KeyHintAction::MachSpeed, "GC-R", "RT", "Ctrl"};
    bindings_[static_cast<std::size_t>(KeyHintAction::ZoomIn)] =
        KeyHintBinding{KeyHintAction::ZoomIn, "GC-C", "RB", "Z"};
    bindings_[static_cast<std::size_t>(KeyHintAction::Punch)] =
        KeyHintBinding{KeyHintAction::Punch, "GC-Y", "X", "J"};
    bindings_[static_cast<std::size_t>(KeyHintAction::Kick)] =
        KeyHintBinding{KeyHintAction::Kick, "GC-X", "Y", "K"};
    bindings_[static_cast<std::size_t>(KeyHintAction::Jump)] =
        KeyHintBinding{KeyHintAction::Jump, "GC-A", "A", "Space"};
}

bool VjLauncherKeyboardHints::set_binding(KeyHintAction action,
                                          std::string xinput_glyph,
                                          std::string keyboard_keycap) {
    const std::size_t idx = static_cast<std::size_t>(action);
    if (idx >= kActionCount) {
        return false;
    }
    if (!xinput_glyph.empty()) {
        bindings_[idx].xinput_glyph = std::move(xinput_glyph);
    }
    if (!keyboard_keycap.empty()) {
        bindings_[idx].keyboard_keycap = std::move(keyboard_keycap);
    }
    return true;
}

const KeyHintBinding& VjLauncherKeyboardHints::binding_for(KeyHintAction action) const noexcept {
    const std::size_t idx = static_cast<std::size_t>(action);
    return bindings_[(idx < kActionCount) ? idx : 0u];
}

KeyHintLocale VjLauncherKeyboardHints::parse_locale(std::string_view tag) noexcept {
    std::string up;
    up.reserve(tag.size());
    for (char ch : tag) {
        const unsigned char c = static_cast<unsigned char>(ch);
        up.push_back(static_cast<char>(std::toupper(c)));
    }
    if (up.find("JA") == 0u || up.find("JP") != std::string::npos) {
        return KeyHintLocale::JaJp;
    }
    if (up.find("EN") == 0u) {
        return KeyHintLocale::EnUs;
    }
    return KeyHintLocale::ZhCn;
}

std::string VjLauncherKeyboardHints::localized_action_label(KeyHintAction action,
                                                            KeyHintLocale locale) {
    switch (action) {
        case KeyHintAction::Slow:
            switch (locale) {
                case KeyHintLocale::ZhCn: return "慢动作";
                case KeyHintLocale::EnUs: return "SLOW";
                case KeyHintLocale::JaJp: return "スロー";
            }
            break;
        case KeyHintAction::MachSpeed:
            switch (locale) {
                case KeyHintLocale::ZhCn: return "极速";
                case KeyHintLocale::EnUs: return "MACH SPEED";
                case KeyHintLocale::JaJp: return "マックスピード";
            }
            break;
        case KeyHintAction::ZoomIn:
            switch (locale) {
                case KeyHintLocale::ZhCn: return "镜头拉近";
                case KeyHintLocale::EnUs: return "ZOOM IN";
                case KeyHintLocale::JaJp: return "ズームイン";
            }
            break;
        case KeyHintAction::Punch:
            switch (locale) {
                case KeyHintLocale::ZhCn: return "拳击";
                case KeyHintLocale::EnUs: return "PUNCH";
                case KeyHintLocale::JaJp: return "パンチ";
            }
            break;
        case KeyHintAction::Kick:
            switch (locale) {
                case KeyHintLocale::ZhCn: return "踢击";
                case KeyHintLocale::EnUs: return "KICK";
                case KeyHintLocale::JaJp: return "キック";
            }
            break;
        case KeyHintAction::Jump:
            switch (locale) {
                case KeyHintLocale::ZhCn: return "跳跃";
                case KeyHintLocale::EnUs: return "JUMP";
                case KeyHintLocale::JaJp: return "ジャンプ";
            }
            break;
        case KeyHintAction::Count:
            break;
    }
    return "ACTION";
}

uint32_t VjLauncherKeyboardHints::decode_utf8_step(std::string_view s,
                                                   std::size_t& idx,
                                                   std::size_t& out_len) noexcept {
    if (idx >= s.size()) {
        out_len = 0u;
        return 0u;
    }
    const unsigned char b0 = static_cast<unsigned char>(s[idx]);
    if (b0 < 0x80u) {
        out_len = 1u;
        idx += 1u;
        return static_cast<uint32_t>(b0);
    }
    if ((b0 & 0xE0u) == 0xC0u && idx + 1u < s.size()) {
        const unsigned char b1 = static_cast<unsigned char>(s[idx + 1u]);
        if ((b1 & 0xC0u) == 0x80u) {
            out_len = 2u;
            idx += 2u;
            return ((static_cast<uint32_t>(b0 & 0x1Fu)) << 6u) | static_cast<uint32_t>(b1 & 0x3Fu);
        }
    }
    if ((b0 & 0xF0u) == 0xE0u && idx + 2u < s.size()) {
        const unsigned char b1 = static_cast<unsigned char>(s[idx + 1u]);
        const unsigned char b2 = static_cast<unsigned char>(s[idx + 2u]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            out_len = 3u;
            idx += 3u;
            return ((static_cast<uint32_t>(b0 & 0x0Fu)) << 12u) |
                   ((static_cast<uint32_t>(b1 & 0x3Fu)) << 6u) |
                   static_cast<uint32_t>(b2 & 0x3Fu);
        }
    }
    if ((b0 & 0xF8u) == 0xF0u && idx + 3u < s.size()) {
        const unsigned char b1 = static_cast<unsigned char>(s[idx + 1u]);
        const unsigned char b2 = static_cast<unsigned char>(s[idx + 2u]);
        const unsigned char b3 = static_cast<unsigned char>(s[idx + 3u]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
            out_len = 4u;
            idx += 4u;
            return ((static_cast<uint32_t>(b0 & 0x07u)) << 18u) |
                   ((static_cast<uint32_t>(b1 & 0x3Fu)) << 12u) |
                   ((static_cast<uint32_t>(b2 & 0x3Fu)) << 6u) |
                   static_cast<uint32_t>(b3 & 0x3Fu);
        }
    }
    out_len = 1u;
    idx += 1u;
    return static_cast<uint32_t>(b0);
}

std::size_t VjLauncherKeyboardHints::cp_cols(uint32_t cp) noexcept {
    if (cp == 0u || cp == '\r' || cp == '\n') {
        return 0u;
    }
    if (cp < 0x80u) {
        return 1u;
    }
    if ((cp >= 0x2E80u && cp <= 0x9FFFu) ||
        (cp >= 0xAC00u && cp <= 0xD7AFu) ||
        (cp >= 0xF900u && cp <= 0xFAFFu) ||
        (cp >= 0xFE10u && cp <= 0xFE6Fu) ||
        (cp >= 0xFF01u && cp <= 0xFF60u) ||
        (cp >= 0xFFE0u && cp <= 0xFFE6u) ||
        (cp >= 0x20000u && cp <= 0x2FA1Fu)) {
        return 2u;
    }
    return 1u;
}

std::size_t VjLauncherKeyboardHints::measure_display_cols(std::string_view utf8_text) noexcept {
    std::size_t cols = 0u;
    std::size_t idx = 0u;
    while (idx < utf8_text.size()) {
        std::size_t len = 0u;
        const uint32_t cp = decode_utf8_step(utf8_text, idx, len);
        cols += cp_cols(cp);
    }
    return cols;
}

bool VjLauncherKeyboardHints::is_valid_utf8(std::string_view s) noexcept {
    std::size_t i = 0u;
    while (i < s.size()) {
        const unsigned char b0 = static_cast<unsigned char>(s[i]);
        if (b0 < 0x80u) {
            i += 1u;
        } else if ((b0 & 0xE0u) == 0xC0u) {
            if (i + 1u >= s.size() || (static_cast<unsigned char>(s[i + 1u]) & 0xC0u) != 0x80u) {
                return false;
            }
            i += 2u;
        } else if ((b0 & 0xF0u) == 0xE0u) {
            if (i + 2u >= s.size() ||
                (static_cast<unsigned char>(s[i + 1u]) & 0xC0u) != 0x80u ||
                (static_cast<unsigned char>(s[i + 2u]) & 0xC0u) != 0x80u) {
                return false;
            }
            i += 3u;
        } else if ((b0 & 0xF8u) == 0xF0u) {
            if (i + 3u >= s.size() ||
                (static_cast<unsigned char>(s[i + 1u]) & 0xC0u) != 0x80u ||
                (static_cast<unsigned char>(s[i + 2u]) & 0xC0u) != 0x80u ||
                (static_cast<unsigned char>(s[i + 3u]) & 0xC0u) != 0x80u) {
                return false;
            }
            i += 4u;
        } else {
            return false;
        }
    }
    return true;
}

std::string VjLauncherKeyboardHints::truncate_utf8_cols(std::string_view utf8_text,
                                                        std::size_t max_cols,
                                                        bool& out_truncated) {
    out_truncated = false;
    if (max_cols == 0u || utf8_text.empty()) {
        out_truncated = !utf8_text.empty();
        return {};
    }
    const std::size_t full_cols = measure_display_cols(utf8_text);
    if (full_cols <= max_cols) {
        return std::string(utf8_text);
    }

    out_truncated = true;
    const bool use_ellipsis = (max_cols >= 3u);
    const std::size_t budget = use_ellipsis ? (max_cols - 2u) : max_cols;

    std::string out;
    std::size_t used_cols = 0u;
    std::size_t idx = 0u;
    while (idx < utf8_text.size()) {
        const std::size_t start = idx;
        std::size_t len = 0u;
        const uint32_t cp = decode_utf8_step(utf8_text, idx, len);
        const std::size_t w = cp_cols(cp);
        if (used_cols + w > budget) {
            break;
        }
        out.append(utf8_text.substr(start, len));
        used_cols += w;
    }
    if (use_ellipsis) {
        out.append("..");
    }
    return out;
}

KeyHintBarOutput VjLauncherKeyboardHints::build_hint_bar(std::size_t max_glyph_cols,
                                                         std::size_t max_bar_cols) const {
    KeyHintBarOutput out{};
    out.locale = locale_;
    out.device_mode = device_mode_;
    out.items.reserve(kActionCount);

    const std::size_t safe_glyph_max = (max_glyph_cols < 2u) ? 2u : max_glyph_cols;
    std::string joined;

    for (std::size_t i = 0u; i < kActionCount; ++i) {
        const auto& b = bindings_[i];
        const std::string& raw_glyph =
            (device_mode_ == KeyHintDeviceMode::XInput) ? b.xinput_glyph : b.keyboard_keycap;

        bool glyph_trunc = false;
        std::string safe_glyph = truncate_utf8_cols(raw_glyph, safe_glyph_max, glyph_trunc);

        KeyHintItem item{};
        item.action = b.action;
        item.gc_button_tag = b.gc_button_tag;
        item.active_glyph = safe_glyph;
        item.localized_label = localized_action_label(b.action, locale_);
        item.glyph_truncated = glyph_trunc;
        item.formatted_chip = "[" + item.active_glyph + "] " + item.localized_label;

        if (glyph_trunc) {
            out.any_truncated = true;
        }

        if (i > 0u) {
            joined.append(" | ");
        }
        joined.append(item.formatted_chip);
        out.items.push_back(std::move(item));
    }

    bool bar_trunc = false;
    out.joined_bar_text = truncate_utf8_cols(joined, max_bar_cols, bar_trunc);
    if (bar_trunc) {
        out.any_truncated = true;
    }
    out.total_display_cols = measure_display_cols(out.joined_bar_text);
    return out;
}

} // namespace vj::launcher
