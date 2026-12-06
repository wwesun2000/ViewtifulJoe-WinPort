#include "vj_comic_bubble_fitter.hpp"

#include <algorithm>
#include <cmath>

namespace vj::l10n {

uint32_t VjComicBubbleFitter::decode_utf8_cp(std::string_view s,
                                             std::size_t& idx,
                                             std::size_t& out_len) noexcept {
    if (idx >= s.size()) {
        out_len = 0u;
        return 0u;
    }
    const auto b0 = static_cast<uint8_t>(s[idx]);
    if (b0 < 0x80u) {
        out_len = 1u;
        idx += 1u;
        return b0;
    }
    if ((b0 & 0xE0u) == 0xC0u && idx + 1u < s.size()) {
        const auto b1 = static_cast<uint8_t>(s[idx + 1u]);
        out_len = 2u;
        idx += 2u;
        return (static_cast<uint32_t>(b0 & 0x1Fu) << 6u) | static_cast<uint32_t>(b1 & 0x3Fu);
    }
    if ((b0 & 0xF0u) == 0xE0u && idx + 2u < s.size()) {
        const auto b1 = static_cast<uint8_t>(s[idx + 1u]);
        const auto b2 = static_cast<uint8_t>(s[idx + 2u]);
        out_len = 3u;
        idx += 3u;
        return (static_cast<uint32_t>(b0 & 0x0Fu) << 12u) |
               (static_cast<uint32_t>(b1 & 0x3Fu) << 6u) |
               static_cast<uint32_t>(b2 & 0x3Fu);
    }
    if ((b0 & 0xF8u) == 0xF0u && idx + 3u < s.size()) {
        const auto b1 = static_cast<uint8_t>(s[idx + 1u]);
        const auto b2 = static_cast<uint8_t>(s[idx + 2u]);
        const auto b3 = static_cast<uint8_t>(s[idx + 3u]);
        out_len = 4u;
        idx += 4u;
        return (static_cast<uint32_t>(b0 & 0x07u) << 18u) |
               (static_cast<uint32_t>(b1 & 0x3Fu) << 12u) |
               (static_cast<uint32_t>(b2 & 0x3Fu) << 6u) |
               static_cast<uint32_t>(b3 & 0x3Fu);
    }
    out_len = 1u;
    idx += 1u;
    return 0xFFFDu;
}

std::size_t VjComicBubbleFitter::cp_cols(uint32_t cp) noexcept {
    if (cp < 0x80u) {
        return 1u;
    }
    if (cp >= 0xFF61u && cp <= 0xFF9Fu) {
        return 1u; // halfwidth Katakana
    }
    // CJK Unified Ideographs, Hiragana, Katakana, Fullwidth Forms, CJK Symbols
    if ((cp >= 0x3000u && cp <= 0x30FFu) ||
        (cp >= 0x3400u && cp <= 0x9FFFu) ||
        (cp >= 0xF900u && cp <= 0xFAFFu) ||
        (cp >= 0xFF00u && cp <= 0xFF60u) ||
        (cp >= 0xFFE0u && cp <= 0xFFE6u)) {
        return 2u;
    }
    return 1u;
}

bool VjComicBubbleFitter::is_no_line_start(uint32_t cp) noexcept {
    switch (cp) {
    case 0x3001u: // 、
    case 0x3002u: // 。
    case 0xFF0Cu: // ，
    case 0xFF0Eu: // ．
    case 0xFF01u: // ！
    case 0xFF1Fu: // ？
    case 0xFF1Au: // ：
    case 0xFF1Bu: // ；
    case 0xFF09u: // ）
    case 0x300Du: // 」
    case 0x300Fu: // 』
    case 0x3011u: // 】
    case ',':
    case '.':
    case '!':
    case '?':
    case ')':
    case ']':
        return true;
    default:
        return false;
    }
}

bool VjComicBubbleFitter::is_no_line_end(uint32_t cp) noexcept {
    switch (cp) {
    case 0xFF08u: // （
    case 0x300Cu: // 「
    case 0x300Eu: // 『
    case 0x3010u: // 【
    case '(':
    case '[':
        return true;
    default:
        return false;
    }
}

std::size_t VjComicBubbleFitter::measure_display_cols(std::string_view utf8_line) noexcept {
    std::size_t cols = 0u;
    std::size_t idx  = 0u;
    while (idx < utf8_line.size()) {
        std::size_t len = 0u;
        const uint32_t cp = decode_utf8_cp(utf8_line, idx, len);
        if (cp != '\n' && cp != '\r') {
            cols += cp_cols(cp);
        }
    }
    return cols;
}

std::string VjComicBubbleFitter::wrap_text_kinsoku(std::string_view utf8_text,
                                                   std::size_t max_cols) {
    if (utf8_text.empty()) {
        return {};
    }
    const std::size_t limit = (max_cols < 4u) ? 4u : max_cols;

    struct Token {
        std::size_t byte_pos = 0u;
        std::size_t byte_len = 0u;
        uint32_t    cp       = 0u;
        std::size_t cols     = 0u;
    };

    std::vector<Token> tokens;
    tokens.reserve(utf8_text.size());
    std::size_t idx = 0u;
    while (idx < utf8_text.size()) {
        const std::size_t start = idx;
        std::size_t len = 0u;
        const uint32_t cp = decode_utf8_cp(utf8_text, idx, len);
        tokens.push_back(Token{start, len, cp, (cp == '\n' || cp == '\r') ? 0u : cp_cols(cp)});
    }

    std::string out;
    out.reserve(utf8_text.size() + 16u);
    std::size_t line_cols = 0u;

    for (std::size_t i = 0u; i < tokens.size(); ++i) {
        const Token& t = tokens[i];
        if (t.cp == '\r') {
            continue;
        }
        if (t.cp == '\n') {
            out.push_back('\n');
            line_cols = 0u;
            continue;
        }

        const bool next_would_overflow = (line_cols + t.cols > limit);
        if (next_would_overflow && line_cols > 0u) {
            if (is_no_line_start(t.cp)) {
                // Allow hanging closing punctuation on the current line, then break
                out.append(utf8_text.substr(t.byte_pos, t.byte_len));
                if (i + 1u < tokens.size() && tokens[i + 1u].cp != '\n') {
                    out.push_back('\n');
                    line_cols = 0u;
                } else {
                    line_cols += t.cols;
                }
                continue;
            }
            out.push_back('\n');
            line_cols = 0u;
            if (t.cp == ' ') {
                continue; // trim leading space on wrapped line
            }
        }

        // Prevent opening bracket from sitting stranded at end of line if next token won't fit
        if (is_no_line_end(t.cp) && i + 1u < tokens.size() && line_cols > 0u) {
            const std::size_t next_cols = tokens[i + 1u].cols;
            if (line_cols + t.cols + next_cols > limit) {
                out.push_back('\n');
                line_cols = 0u;
            }
        }

        out.append(utf8_text.substr(t.byte_pos, t.byte_len));
        line_cols += t.cols;
    }

    return out;
}

BubbleSafeBounds VjComicBubbleFitter::compute_safe_bounds(BubbleAspectMode aspect,
                                                          BubbleKind kind) noexcept {
    BubbleSafeBounds b{};
    b.canvas_h = 480.0f;
    switch (aspect) {
    case BubbleAspectMode::Ratio4x3:
        b.canvas_w     = 640.0f;
        b.margin_left  = 24.0f;
        b.margin_right = 24.0f;
        break;
    case BubbleAspectMode::Ratio16x9:
        b.canvas_w     = 854.0f;
        b.margin_left  = 64.0f;
        b.margin_right = 64.0f;
        break;
    case BubbleAspectMode::Ratio21x9:
        b.canvas_w     = 1120.0f;
        b.margin_left  = 160.0f; // Keep comic bubbles within central 16:9 action safe area
        b.margin_right = 160.0f;
        break;
    }

    b.margin_top    = (kind == BubbleKind::BossIntroBanner) ? 20.0f : 24.0f;
    b.margin_bottom = (kind == BubbleKind::BossIntroBanner) ? 28.0f : 44.0f; // clears Slow film sprockets

    b.x      = b.margin_left;
    b.y      = b.margin_top;
    b.width  = b.canvas_w - b.margin_left - b.margin_right;
    b.height = b.canvas_h - b.margin_top - b.margin_bottom;
    return b;
}

bool VjComicBubbleFitter::rects_overlap(const BubbleRect& a, const BubbleRect& b) noexcept {
    if (a.width <= 0.0f || a.height <= 0.0f || b.width <= 0.0f || b.height <= 0.0f) {
        return false;
    }
    return (a.x < b.right()) && (a.right() > b.x) && (a.y < b.bottom()) && (a.bottom() > b.y);
}

BubbleFitResult VjComicBubbleFitter::fit_bubble(const BubbleFitRequest& req) const {
    BubbleFitResult res{};
    res.safe_bounds = compute_safe_bounds(req.aspect, req.kind);

    const float safe_left   = res.safe_bounds.x;
    const float safe_right  = res.safe_bounds.x + res.safe_bounds.width;
    const float safe_top    = res.safe_bounds.y;
    const float safe_bottom = res.safe_bounds.y + res.safe_bounds.height;

    // Determine effective horizontal corridor after reserving portrait exclusion zone
    float avail_left  = safe_left;
    float avail_right = safe_right;

    BubbleRect padded_portrait{};
    const bool has_portrait = (req.portrait.side != BubblePortraitSide::None &&
                               req.portrait.rect.width > 0.0f &&
                               req.portrait.rect.height > 0.0f);
    if (has_portrait) {
        padded_portrait.x      = req.portrait.rect.x - req.portrait.padding_px;
        padded_portrait.y      = req.portrait.rect.y - req.portrait.padding_px;
        padded_portrait.width  = req.portrait.rect.width + 2.0f * req.portrait.padding_px;
        padded_portrait.height = req.portrait.rect.height + 2.0f * req.portrait.padding_px;

        if (req.portrait.side == BubblePortraitSide::Left) {
            avail_left = std::max<float>(avail_left, padded_portrait.right());
        } else if (req.portrait.side == BubblePortraitSide::Right) {
            avail_right = std::min<float>(avail_right, padded_portrait.x);
        }
    }

    const float corridor_w = std::max<float>(120.0f, avail_right - avail_left);
    const float target_w   = std::clamp<float>(req.preferred_width_px, 140.0f, corridor_w);
    const float inner_w    = std::max<float>(64.0f, target_w - 2.0f * req.pad_x_px);

    const float min_scale = std::clamp<float>(req.min_font_scale, 0.45f, 1.0f);
    const float max_scale = std::clamp<float>(req.max_font_scale, min_scale, 1.5f);
    const std::size_t line_cap = (req.max_lines == 0u) ? 4u : req.max_lines;

    float chosen_scale = max_scale;
    std::string best_wrapped;
    std::size_t best_lines = 1u;
    std::size_t best_max_cols = 0u;

    auto count_lines_and_cols = [](std::string_view wrapped, std::size_t& out_lines, std::size_t& out_max_cols) {
        out_lines = 1u;
        out_max_cols = 0u;
        std::size_t start = 0u;
        while (start <= wrapped.size()) {
            const std::size_t nl = wrapped.find('\n', start);
            const std::string_view line = (nl == std::string_view::npos)
                                              ? wrapped.substr(start)
                                              : wrapped.substr(start, nl - start);
            const std::size_t c = measure_display_cols(line);
            if (c > out_max_cols) {
                out_max_cols = c;
            }
            if (nl == std::string_view::npos) {
                break;
            }
            ++out_lines;
            start = nl + 1u;
        }
    };

    // Iteratively shrink font scale if wrapped text exceeds max_lines or safe height
    for (int step = 0; step < 12; ++step) {
        const float glyph_w = std::max<float>(4.0f, req.base_glyph_w_px * chosen_scale);
        const auto  cols    = static_cast<std::size_t>(std::max<float>(6.0f, std::floor(inner_w / glyph_w)));
        best_wrapped        = wrap_text_kinsoku(req.utf8_text, cols);
        count_lines_and_cols(best_wrapped, best_lines, best_max_cols);

        const float needed_h = static_cast<float>(best_lines) * (req.base_line_h_px * chosen_scale) + 2.0f * req.pad_y_px;
        if (best_lines <= line_cap && needed_h <= res.safe_bounds.height) {
            break;
        }
        if (chosen_scale <= min_scale + 1e-4f) {
            break;
        }
        chosen_scale = std::max<float>(min_scale, chosen_scale - 0.05f);
        res.shrunk_to_fit = true;
    }

    const float final_glyph_w = req.base_glyph_w_px * chosen_scale;
    const float final_line_h  = req.base_line_h_px * chosen_scale;
    const float content_w     = static_cast<float>(best_max_cols) * final_glyph_w;
    const float box_w         = std::clamp<float>(content_w + 2.0f * req.pad_x_px, 120.0f, corridor_w);
    const float box_h         = std::clamp<float>(static_cast<float>(best_lines) * final_line_h + 2.0f * req.pad_y_px,
                                                  final_line_h + 2.0f * req.pad_y_px,
                                                  res.safe_bounds.height);

    // Initial placement centered around anchor
    BubbleRect rect{};
    rect.width  = box_w;
    rect.height = box_h;
    rect.x      = req.anchor_x - box_w * 0.5f;
    rect.y      = req.anchor_y - box_h * 0.5f;

    // Portrait avoidance shift
    if (has_portrait && rects_overlap(rect, padded_portrait)) {
        if (req.portrait.side == BubblePortraitSide::Left) {
            rect.x = avail_left;
            res.shifted_for_portrait = true;
        } else if (req.portrait.side == BubblePortraitSide::Right) {
            rect.x = avail_right - rect.width;
            res.shifted_for_portrait = true;
        }
    }

    // Clamp to safe bounds (respecting portrait corridor)
    const float orig_x = rect.x;
    const float orig_y = rect.y;

    if (rect.x < avail_left) {
        rect.x = avail_left;
    }
    if (rect.right() > avail_right) {
        rect.x = std::max<float>(avail_left, avail_right - rect.width);
    }
    if (rect.y < safe_top) {
        rect.y = safe_top;
    }
    if (rect.bottom() > safe_bottom) {
        rect.y = std::max<float>(safe_top, safe_bottom - rect.height);
    }

    if (std::fabs(rect.x - orig_x) > 1e-3f || std::fabs(rect.y - orig_y) > 1e-3f) {
        res.clamped_to_safe_zone = true;
    }

    res.bubble_rect         = rect;
    res.wrapped_text        = std::move(best_wrapped);
    res.line_count          = best_lines;
    res.max_line_cols       = best_max_cols;
    res.resolved_font_scale = chosen_scale;
    res.overlaps_portrait   = has_portrait && rects_overlap(rect, req.portrait.rect);
    return res;
}

} // namespace vj::l10n
