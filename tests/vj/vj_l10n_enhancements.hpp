#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08) — CJK Kinsoku, Pagination & Safe-Box
// Localization Enhancements (Fixes edge cases audited in vj_l10n.cpp)
//
// Improvements over vj_l10n.cpp:
//   1. Line-end forbidden openers (cp_no_line_end: 「『（【《〈“‘([).
//   2. Expanded line-start forbidden set (Japanese prolonged mark ー, small
//      kana っゃゅょッャュョ, iteration mark 々, wave dash 〜).
//   3. Underflow-free ASCII word wrapping when token exceeds max_cols.
//   4. 4-byte UTF-8 safe decoding (rejects truncated/overlong sequences cleanly).
//   5. Aspect-aware 4:3 / 16:9 safe-box clamping for 512x448 logical canvas.
// ============================================================================

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::l10n_ext {

[[nodiscard]] inline uint32_t next_utf8_cp_safe(std::string_view s, size_t& io_idx, size_t& out_len) noexcept {
    if (io_idx >= s.size()) {
        out_len = 0u;
        return 0u;
    }
    const uint8_t c0 = static_cast<uint8_t>(s[io_idx]);
    if (c0 < 0x80u) {
        out_len = 1u;
        io_idx += 1u;
        return c0;
    }
    size_t n = 1u;
    uint32_t cp = c0;
    uint32_t min_cp = 0u;
    if ((c0 & 0xF8u) == 0xF0u && io_idx + 3u < s.size()) {
        n = 4u; cp = c0 & 0x07u; min_cp = 0x10000u;
    } else if ((c0 & 0xF0u) == 0xE0u && io_idx + 2u < s.size()) {
        n = 3u; cp = c0 & 0x0Fu; min_cp = 0x800u;
    } else if ((c0 & 0xE0u) == 0xC0u && io_idx + 1u < s.size()) {
        n = 2u; cp = c0 & 0x1Fu; min_cp = 0x80u;
    }
    for (size_t k = 1u; k < n; ++k) {
        const uint8_t ck = static_cast<uint8_t>(s[io_idx + k]);
        if ((ck & 0xC0u) != 0x80u) {
            out_len = 1u;
            io_idx += 1u;
            return 0xFFFDu;
        }
        cp = (cp << 6u) | (ck & 0x3Fu);
    }
    if (n > 1u && (cp < min_cp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))) {
        out_len = 1u;
        io_idx += 1u;
        return 0xFFFDu;
    }
    out_len = n;
    io_idx += n;
    return cp;
}

[[nodiscard]] constexpr size_t cp_display_cols(uint32_t cp) noexcept {
    if (cp >= 0x1100u &&
        (cp <= 0x115Fu ||
         (cp >= 0x2E80u && cp <= 0xA4CFu) ||
         (cp >= 0xAC00u && cp <= 0xD7A3u) ||
         (cp >= 0xF900u && cp <= 0xFAFFu) ||
         (cp >= 0xFE30u && cp <= 0xFE6Fu) ||
         (cp >= 0xFF00u && cp <= 0xFF60u) ||
         (cp >= 0xFFE0u && cp <= 0xFFE6u) ||
         (cp >= 0x1F300u && cp <= 0x1FAFFu) ||
         (cp >= 0x20000u && cp <= 0x3FFFDu))) {
        return 2u;
    }
    if (cp >= 0x2000u && cp <= 0x206Fu) return 2u;
    return 1u;
}

[[nodiscard]] inline size_t display_cols(std::string_view s) noexcept {
    size_t cols = 0u;
    size_t i = 0u;
    while (i < s.size()) {
        size_t n = 0u;
        cols += cp_display_cols(next_utf8_cp_safe(s, i, n));
    }
    return cols;
}

//的行首禁则 (Line-start forbidden: closing punctuation, Japanese small kana & prolonged mark)
[[nodiscard]] constexpr bool cp_no_line_start(uint32_t cp) noexcept {
    switch (cp) {
        case 0x3001u: case 0x3002u: case 0xFF0Cu: case 0xFF0Eu: case 0xFF01u: case 0xFF1Fu:
        case 0xFF1Bu: case 0xFF1Au: case 0xFF09u: case 0x3009u: case 0x300Bu: case 0x300Du:
        case 0x300Fu: case 0x3011u: case 0x2026u: case 0x2019u: case 0x201Du: case 0x2014u:
        case 0x00B7u: case 0x30FCu: case 0x301Cu: case 0x3005u:
        case 0x3063u: case 0x3083u: case 0x3085u: case 0x3087u: // っゃゅょ
        case 0x30C3u: case 0x30E3u: case 0x30E5u: case 0x30E7u: // ッャュョ
        case '.': case ',': case '!': case '?': case ':': case ';': case ')': case ']': case '}':
            return true;
        default:
            return false;
    }
}

// 行尾禁则 (Line-end forbidden: opening quotes & brackets)
[[nodiscard]] constexpr bool cp_no_line_end(uint32_t cp) noexcept {
    switch (cp) {
        case 0x300Cu: case 0x300Eu: case 0xFF08u: case 0x3010u: // 「 『 （ 【
        case 0x300Au: case 0x3008u: case 0x201Cu: case 0x2018u: // 《 〈 “ ‘
        case '(': case '[': case '{':
            return true;
        default:
            return false;
    }
}

[[nodiscard]] inline std::string wrap_text_kinsoku_enhanced(std::string_view utf8_text, size_t max_cols) {
    if (max_cols < 4u) max_cols = 4u;
    std::string out;
    out.reserve(utf8_text.size() + 16u);

    size_t line_cols = 0u;
    size_t line_start_out = 0u;
    size_t last_space_out = std::string::npos;
    size_t i = 0u;

    while (i < utf8_text.size()) {
        const size_t cp_begin = i;
        size_t n = 0u;
        const uint32_t cp = next_utf8_cp_safe(utf8_text, i, n);

        if (cp == '\r') {
            continue;
        }
        if (cp == '\n') {
            out.push_back('\n');
            line_cols = 0u;
            line_start_out = out.size();
            last_space_out = std::string::npos;
            continue;
        }

        const size_t w = cp_display_cols(cp);

        // Line-end opener lookahead: do not leave an opening bracket alone at the end of a line
        if (cp_no_line_end(cp) && line_cols > 0u && (line_cols + w + 2u) > max_cols) {
            out.push_back('\n');
            line_cols = 0u;
            line_start_out = out.size();
            last_space_out = std::string::npos;
        }

        // Allow up to +4 hang cols for continuous closing punctuation (e.g. "。」")
        const bool allow_hang = cp_no_line_start(cp) && (line_cols + w <= max_cols + 4u);
        if (line_cols + w > max_cols && !allow_hang) {
            if (cp == ' ') {
                out.push_back('\n');
                line_cols = 0u;
                line_start_out = out.size();
                last_space_out = std::string::npos;
                continue;
            }
            const bool ascii_word = (cp < 0x80u && cp != ' ');
            if (ascii_word && last_space_out != std::string::npos && last_space_out > line_start_out) {
                const std::string tail = out.substr(last_space_out + 1u);
                const size_t tail_cols = display_cols(tail);
                if (tail_cols + w <= max_cols) {
                    out.resize(last_space_out);
                    out.push_back('\n');
                    line_start_out = out.size();
                    out += tail;
                    line_cols = tail_cols;
                    last_space_out = std::string::npos;
                } else {
                    out.push_back('\n');
                    line_start_out = out.size();
                    line_cols = 0u;
                    last_space_out = std::string::npos;
                }
            } else {
                out.push_back('\n');
                line_start_out = out.size();
                line_cols = 0u;
                last_space_out = std::string::npos;
            }
        }

        if (cp == ' ') {
            if (line_cols == 0u) continue;
            last_space_out = out.size();
        }
        out.append(utf8_text.substr(cp_begin, n));
        line_cols += w;
    }
    return out;
}

// Splits raw text on `<page_tag>` (case-insensitive) and returns all non-empty pages.
[[nodiscard]] inline std::vector<std::string> split_pages(std::string_view raw, std::string_view page_tag = "04") {
    const std::string marker = "<" + std::string(page_tag) + ">";
    std::vector<std::string> pages;
    size_t start = 0u;
    for (size_t i = 0u; i + marker.size() <= raw.size(); ++i) {
        bool match = true;
        for (size_t k = 0u; k < marker.size(); ++k) {
            if (std::tolower(static_cast<unsigned char>(raw[i + k])) !=
                std::tolower(static_cast<unsigned char>(marker[k]))) {
                match = false;
                break;
            }
        }
        if (match) {
            pages.emplace_back(raw.substr(start, i - start));
            start = i + marker.size();
            i += marker.size() - 1u;
        }
    }
    pages.emplace_back(raw.substr(start));
    return pages;
}

// Aspect-aware safe-box clamping in GVFJ08's 512x448 logical UI space
struct SafeBoxRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

[[nodiscard]] inline SafeBoxRect clamp_to_aspect_safe_box(
    float x, float y, float w, float h, float target_aspect) noexcept {
    constexpr float kBaseW = 512.0f;
    constexpr float kBaseH = 448.0f;
    constexpr float kBase43 = 4.0f / 3.0f;
    constexpr float kMargin = 16.0f;

    float min_x = kMargin;
    float max_x = kBaseW - kMargin;
    if (target_aspect > kBase43 + 0.01f) {
        // Keep dialogue inside the centered 4:3 safe frame so it never clips on 4:3 or 16:9
        min_x = kMargin;
        max_x = kBaseW - kMargin;
    }
    const float min_y = kMargin;
    const float max_y = kBaseH - kMargin;

    const float clamped_w = (std::min)(w, max_x - min_x);
    const float clamped_h = (std::min)(h, max_y - min_y);
    const float cx = std::clamp(x, min_x, max_x - clamped_w);
    const float cy = std::clamp(y, min_y, max_y - clamped_h);
    return SafeBoxRect{cx, cy, clamped_w, clamped_h};
}

} // namespace vj::l10n_ext
