#include "vj_dialogue_choice_menu_layout.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vj::l10n {

uint32_t VjDialogueChoiceMenuLayout::decode_utf8_cp(std::string_view s,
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
            return ((static_cast<uint32_t>(b0 & 0x1Fu)) << 6u) |
                   static_cast<uint32_t>(b1 & 0x3Fu);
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

std::size_t VjDialogueChoiceMenuLayout::cp_cols(uint32_t cp) noexcept {
    if (cp == 0u || cp == '\r' || cp == '\n') {
        return 0u;
    }
    if (cp < 0x80u) {
        return 1u;
    }
    // CJK Unified Ideographs, CJK Symbols/Punctuation, Hiragana, Katakana,
    // Fullwidth Forms, Hangul Syllables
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

bool VjDialogueChoiceMenuLayout::is_no_line_start(uint32_t cp) noexcept {
    switch (cp) {
        case ',': case '.': case '!': case '?': case ':': case ';':
        case ')': case ']': case '}':
        case 0x3001u: // 、
        case 0x3002u: // 。
        case 0xFF0Cu: // ，
        case 0xFF0Eu: // ．
        case 0xFF01u: // ！
        case 0xFF1Fu: // ？
        case 0xFF1Au: // ：
        case 0xFF1Bu: // ；
        case 0xFF09u: // ）
        case 0x300Bu: // 》
        case 0x300Du: // 」
        case 0x300Fu: // 』
        case 0x3011u: // 】
            return true;
        default:
            return false;
    }
}

bool VjDialogueChoiceMenuLayout::is_no_line_end(uint32_t cp) noexcept {
    switch (cp) {
        case '(': case '[': case '{':
        case 0xFF08u: // （
        case 0x300Au: // 《
        case 0x300Cu: // 「
        case 0x300Eu: // 『
        case 0x3010u: // 【
            return true;
        default:
            return false;
    }
}

ChoiceMenuSafeBox VjDialogueChoiceMenuLayout::compute_safe_box(ChoiceMenuAspect aspect) noexcept {
    ChoiceMenuSafeBox box{};
    box.canvas_h = 480.0f;
    box.margin_top = 34.0f;
    box.margin_bottom = 44.0f; // Reserve film-sprocket / HUD bottom bar

    switch (aspect) {
        case ChoiceMenuAspect::Ratio4x3:
            box.canvas_w = 640.0f;
            box.margin_left = 32.0f;
            box.margin_right = 32.0f;
            break;
        case ChoiceMenuAspect::Ratio16x9:
            box.canvas_w = 854.0f;
            box.margin_left = 64.0f;
            box.margin_right = 64.0f;
            break;
        case ChoiceMenuAspect::Ratio21x9:
            box.canvas_w = 1120.0f;
            box.margin_left = 140.0f;
            box.margin_right = 140.0f;
            break;
    }

    box.x = box.margin_left;
    box.y = box.margin_top;
    box.width = box.canvas_w - box.margin_left - box.margin_right;
    box.height = box.canvas_h - box.margin_top - box.margin_bottom;
    return box;
}

std::size_t VjDialogueChoiceMenuLayout::measure_display_cols(std::string_view utf8_text) noexcept {
    std::size_t max_cols = 0u;
    std::size_t cur_cols = 0u;
    std::size_t idx = 0u;
    while (idx < utf8_text.size()) {
        std::size_t len = 0u;
        const uint32_t cp = decode_utf8_cp(utf8_text, idx, len);
        if (cp == '\n') {
            if (cur_cols > max_cols) {
                max_cols = cur_cols;
            }
            cur_cols = 0u;
        } else {
            cur_cols += cp_cols(cp);
        }
    }
    if (cur_cols > max_cols) {
        max_cols = cur_cols;
    }
    return max_cols;
}

std::vector<std::string> VjDialogueChoiceMenuLayout::wrap_greedy_lines(std::string_view utf8_text,
                                                                       std::size_t max_cols) {
    const std::size_t limit = (max_cols < 4u) ? 4u : max_cols;
    std::vector<std::string> lines;
    std::string cur;
    std::size_t cur_cols = 0u;

    struct Token {
        std::string text;
        std::size_t cols = 0u;
        uint32_t    first_cp = 0u;
        uint32_t    last_cp = 0u;
        bool        is_newline = false;
        bool        is_space = false;
    };

    std::vector<Token> tokens;
    std::size_t idx = 0u;
    while (idx < utf8_text.size()) {
        const std::size_t start = idx;
        std::size_t len = 0u;
        const uint32_t cp = decode_utf8_cp(utf8_text, idx, len);
        if (cp == '\r') {
            continue;
        }
        if (cp == '\n') {
            Token t{};
            t.is_newline = true;
            tokens.push_back(std::move(t));
            continue;
        }
        if (cp == ' ' || cp == '\t') {
            Token t{};
            t.text = " ";
            t.cols = 1u;
            t.first_cp = ' ';
            t.last_cp = ' ';
            t.is_space = true;
            tokens.push_back(std::move(t));
            continue;
        }
        // Group contiguous ASCII word characters so Latin words stay intact when possible
        if (cp < 0x80u && !is_no_line_start(cp) && !is_no_line_end(cp)) {
            std::size_t end_idx = idx;
            std::size_t word_cols = 1u;
            uint32_t last = cp;
            while (end_idx < utf8_text.size()) {
                std::size_t peek_idx = end_idx;
                std::size_t peek_len = 0u;
                const uint32_t next_cp = decode_utf8_cp(utf8_text, peek_idx, peek_len);
                if (next_cp < 0x80u && next_cp != ' ' && next_cp != '\t' &&
                    next_cp != '\n' && next_cp != '\r' &&
                    !is_no_line_start(next_cp) && !is_no_line_end(next_cp)) {
                    end_idx = peek_idx;
                    word_cols += 1u;
                    last = next_cp;
                } else {
                    break;
                }
            }
            idx = end_idx;
            Token t{};
            t.text.assign(utf8_text.substr(start, end_idx - start));
            t.cols = word_cols;
            t.first_cp = cp;
            t.last_cp = last;
            tokens.push_back(std::move(t));
            continue;
        }

        Token t{};
        t.text.assign(utf8_text.substr(start, len));
        t.cols = cp_cols(cp);
        t.first_cp = cp;
        t.last_cp = cp;
        tokens.push_back(std::move(t));
    }

    auto flush_line = [&]() {
        while (!cur.empty() && cur.back() == ' ') {
            cur.pop_back();
            if (cur_cols > 0u) {
                cur_cols -= 1u;
            }
        }
        lines.push_back(cur);
        cur.clear();
        cur_cols = 0u;
    };

    for (std::size_t i = 0u; i < tokens.size(); ++i) {
        const Token& tok = tokens[i];
        if (tok.is_newline) {
            flush_line();
            continue;
        }
        if (tok.is_space) {
            if (cur.empty()) {
                continue;
            }
            if (cur_cols + 1u <= limit) {
                cur.push_back(' ');
                cur_cols += 1u;
            } else {
                flush_line();
            }
            continue;
        }
        // Keep closing punctuation attached to the current line (kinsoku)
        if (!cur.empty() && is_no_line_start(tok.first_cp) && cur_cols + tok.cols <= limit + 2u) {
            cur.append(tok.text);
            cur_cols += tok.cols;
            continue;
        }
        // Avoid stranding an opening bracket at the end of a line
        if (!cur.empty() && is_no_line_end(tok.last_cp) && (i + 1u) < tokens.size() &&
            !tokens[i + 1u].is_newline && (cur_cols + tok.cols + tokens[i + 1u].cols) > limit) {
            flush_line();
        }
        if (!cur.empty() && (cur_cols + tok.cols) > limit) {
            flush_line();
        }
        // If a single ASCII token exceeds limit, hard-split it across lines
        if (cur.empty() && tok.cols > limit && tok.text.size() == tok.cols) {
            std::size_t pos = 0u;
            while (pos < tok.text.size()) {
                const std::size_t chunk = std::min<std::size_t>(limit, tok.text.size() - pos);
                cur = tok.text.substr(pos, chunk);
                cur_cols = chunk;
                pos += chunk;
                if (pos < tok.text.size()) {
                    flush_line();
                }
            }
        } else {
            cur.append(tok.text);
            cur_cols += tok.cols;
        }
    }

    if (!cur.empty() || lines.empty()) {
        flush_line();
    }
    return lines;
}

std::size_t VjDialogueChoiceMenuLayout::max_cols_of_lines(const std::vector<std::string>& lines) noexcept {
    std::size_t best = 0u;
    for (const auto& l : lines) {
        const std::size_t c = measure_display_cols(l);
        if (c > best) {
            best = c;
        }
    }
    return best;
}

std::string VjDialogueChoiceMenuLayout::wrap_balanced_cjk(std::string_view utf8_text,
                                                          std::size_t max_cols,
                                                          std::size_t max_lines) {
    if (utf8_text.empty()) {
        return {};
    }
    const std::size_t safe_max_cols = (max_cols < 4u) ? 4u : max_cols;
    std::vector<std::string> base_lines = wrap_greedy_lines(utf8_text, safe_max_cols);

    // If single line or explicit newlines present, return greedy result directly
    const bool has_explicit_nl = (utf8_text.find('\n') != std::string_view::npos);
    if (base_lines.size() > 1u && !has_explicit_nl) {
        const std::size_t target_lines = base_lines.size();
        const std::size_t total_cols = measure_display_cols(utf8_text);
        const std::size_t min_target_cols = std::max<std::size_t>(
            4u, (total_cols + target_lines - 1u) / target_lines);

        // Search smallest column width in [min_target_cols, safe_max_cols]
        // that still fits within target_lines, balancing line widths cleanly.
        std::vector<std::string> best_lines = base_lines;
        std::size_t best_spread = std::numeric_limits<std::size_t>::max();
        for (std::size_t candidate_cols = min_target_cols; candidate_cols <= safe_max_cols; ++candidate_cols) {
            auto trial = wrap_greedy_lines(utf8_text, candidate_cols);
            if (trial.size() <= target_lines) {
                std::size_t lo = std::numeric_limits<std::size_t>::max();
                std::size_t hi = 0u;
                for (const auto& line : trial) {
                    const std::size_t c = measure_display_cols(line);
                    if (c < lo) lo = c;
                    if (c > hi) hi = c;
                }
                const std::size_t spread = (hi >= lo) ? (hi - lo) : 0u;
                if (spread < best_spread) {
                    best_spread = spread;
                    best_lines = std::move(trial);
                }
            }
        }
        base_lines = std::move(best_lines);
    }

    if (max_lines > 0u && base_lines.size() > max_lines) {
        base_lines.resize(max_lines);
    }

    std::string out;
    for (std::size_t i = 0u; i < base_lines.size(); ++i) {
        if (i > 0u) {
            out.push_back('\n');
        }
        out.append(base_lines[i]);
    }
    return out;
}

bool VjDialogueChoiceMenuLayout::rect_inside_safe_box(const ChoiceMenuRect& r,
                                                      const ChoiceMenuSafeBox& box,
                                                      float eps) noexcept {
    return (r.x >= box.x - eps) &&
           (r.y >= box.y - eps) &&
           (r.right() <= box.right() + eps) &&
           (r.bottom() <= box.bottom() + eps) &&
           (r.width >= 0.0f) &&
           (r.height >= 0.0f);
}

ChoiceMenuLayoutResult VjDialogueChoiceMenuLayout::compute_layout(const ChoiceMenuLayoutRequest& req) const {
    ChoiceMenuLayoutResult res{};
    res.safe_box = compute_safe_box(req.aspect);

    const std::size_t count = req.options.size();
    if (count < kMinOptions || count > kMaxOptions) {
        res.valid = false;
        return res;
    }

    const float min_scale = std::clamp<float>(req.min_font_scale, 0.35f, 1.0f);
    const float max_scale = std::clamp<float>(req.max_font_scale, min_scale, 1.5f);
    const float half_col_base = std::max<float>(4.0f, req.base_half_col_px);
    const float line_h_base = std::max<float>(12.0f, req.base_line_h_px);
    const float pad_x = std::max<float>(6.0f, req.pad_x_px);
    const float pad_y = std::max<float>(6.0f, req.pad_y_px);
    const float opt_gap = std::max<float>(4.0f, req.option_gap_px);
    const float cursor_w = std::max<float>(8.0f, req.cursor_badge_w_px);
    const float cursor_h = std::max<float>(8.0f, req.cursor_badge_h_px);
    const float cursor_gap = std::max<float>(4.0f, req.cursor_gap_px);

    // Horizontal layout is used when explicitly requested AND there are exactly 2 options (e.g. Yes/No).
    const bool use_horizontal = (req.orientation == ChoiceMenuOrientation::HorizontalRow) && (count == 2u);
    res.resolved_orientation = use_horizontal
        ? ChoiceMenuOrientation::HorizontalRow
        : ChoiceMenuOrientation::VerticalStack;

    const float max_panel_w = res.safe_box.width;
    const float max_panel_h = res.safe_box.height;
    float target_panel_w = std::clamp<float>(req.preferred_width_px, 180.0f, max_panel_w);
    if (req.preferred_width_px > max_panel_w) {
        res.clamped_to_safe_box = true;
    }

    const std::size_t selected_idx = (req.selected_index < count) ? req.selected_index : 0u;
    res.selected_index = selected_idx;

    // Cursor gutters on left (and symmetric right when enabled)
    const float left_cursor_gutter = cursor_w + cursor_gap;
    const float right_cursor_gutter = req.symmetric_cursor ? (cursor_w + cursor_gap) : 0.0f;
    const float total_cursor_gutters = left_cursor_gutter + right_cursor_gutter;

    // Iterative scale search from max_scale down to min_scale until panel height <= max_panel_h
    float resolved_scale = max_scale;
    const int steps = 12;

    std::string best_title;
    std::size_t best_title_lines = 0u;
    std::vector<ChoiceMenuOptionBox> best_boxes;
    float best_panel_w = target_panel_w;
    float best_panel_h = 0.0f;
    float best_title_h = 0.0f;

    for (int s = 0; s <= steps; ++s) {
        const float t = static_cast<float>(s) / static_cast<float>(steps);
        const float scale = max_scale - t * (max_scale - min_scale);
        const float col_px = half_col_base * scale;
        const float line_h = line_h_base * scale;
        const float scaled_cursor_w = cursor_w * scale;
        const float scaled_cursor_h = cursor_h * scale;
        const float scaled_cursor_gap = cursor_gap * scale;
        const float scaled_left_gutter = scaled_cursor_w + scaled_cursor_gap;
        const float scaled_right_gutter = req.symmetric_cursor ? (scaled_cursor_w + scaled_cursor_gap) : 0.0f;
        const float scaled_gutters = scaled_left_gutter + scaled_right_gutter;

        const float inner_w = std::max<float>(80.0f, target_panel_w - 2.0f * pad_x);
        const std::size_t title_max_cols = static_cast<std::size_t>(
            std::max<float>(6.0f, std::floor(inner_w / col_px)));

        std::string wrapped_title;
        std::size_t title_lines = 0u;
        float title_h = 0.0f;
        if (!req.prompt_title_utf8.empty()) {
            wrapped_title = wrap_balanced_cjk(req.prompt_title_utf8, title_max_cols, req.max_title_lines);
            title_lines = static_cast<std::size_t>(std::count(wrapped_title.begin(), wrapped_title.end(), '\n')) + 1u;
            title_h = static_cast<float>(title_lines) * line_h + opt_gap;
        }

        const float slot_avail_w = use_horizontal
            ? std::max<float>(60.0f, (inner_w - opt_gap) * 0.5f)
            : inner_w;
        const float text_avail_w = std::max<float>(32.0f, slot_avail_w - scaled_gutters - 12.0f);
        const std::size_t opt_max_cols = static_cast<std::size_t>(
            std::max<float>(4.0f, std::floor(text_avail_w / col_px)));

        std::vector<ChoiceMenuOptionBox> boxes(count);
        float options_block_h = 0.0f;
        float max_row_h = 0.0f;
        float needed_inner_w = 0.0f;

        if (!wrapped_title.empty()) {
            const float title_px = static_cast<float>(measure_display_cols(wrapped_title)) * col_px;
            needed_inner_w = std::max<float>(needed_inner_w, title_px);
        }

        for (std::size_t i = 0u; i < count; ++i) {
            const auto& inp = req.options[i];
            ChoiceMenuOptionBox ob{};
            ob.index = i;
            ob.id = inp.id;
            ob.badge_utf8 = inp.badge_utf8;
            ob.enabled = inp.enabled;
            ob.selected = (i == selected_idx);

            std::string display = inp.label_utf8;
            if (!inp.badge_utf8.empty()) {
                display.append(" [");
                display.append(inp.badge_utf8);
                display.push_back(']');
            }
            ob.wrapped_label = wrap_balanced_cjk(display, opt_max_cols, req.max_option_lines);
            ob.line_count = ob.wrapped_label.empty()
                ? 1u
                : (static_cast<std::size_t>(std::count(ob.wrapped_label.begin(), ob.wrapped_label.end(), '\n')) + 1u);
            ob.max_line_cols = measure_display_cols(ob.wrapped_label);

            const float text_h = static_cast<float>(ob.line_count) * line_h;
            const float slot_h = std::max<float>(text_h + 10.0f, scaled_cursor_h + 10.0f);
            ob.slot_rect.height = slot_h;
            ob.text_rect.height = text_h;
            ob.text_rect.width = std::min<float>(
                text_avail_w,
                static_cast<float>(ob.max_line_cols) * col_px);

            if (use_horizontal) {
                if (slot_h > max_row_h) {
                    max_row_h = slot_h;
                }
            } else {
                options_block_h += slot_h;
                if (i + 1u < count) {
                    options_block_h += opt_gap;
                }
                const float row_needed_w = ob.text_rect.width + scaled_gutters + 16.0f;
                if (row_needed_w > needed_inner_w) {
                    needed_inner_w = row_needed_w;
                }
            }
            boxes[i] = std::move(ob);
        }

        if (use_horizontal) {
            options_block_h = max_row_h;
            float max_cell_need = 0.0f;
            for (auto& ob : boxes) {
                ob.slot_rect.height = max_row_h;
                const float cell_need = ob.text_rect.width + scaled_gutters + 16.0f;
                if (cell_need > max_cell_need) {
                    max_cell_need = cell_need;
                }
            }
            needed_inner_w = std::max<float>(needed_inner_w, max_cell_need * 2.0f + opt_gap);
        }

        const float computed_panel_w = std::clamp<float>(
            std::max<float>(target_panel_w, needed_inner_w + 2.0f * pad_x),
            180.0f,
            max_panel_w);
        const float computed_panel_h = pad_y * 2.0f + title_h + options_block_h;

        resolved_scale = scale;
        best_title = std::move(wrapped_title);
        best_title_lines = title_lines;
        best_boxes = std::move(boxes);
        best_panel_w = computed_panel_w;
        best_panel_h = computed_panel_h;
        best_title_h = title_h;

        if (computed_panel_h <= max_panel_h) {
            break;
        }
    }

    if (resolved_scale < max_scale - 0.001f) {
        res.shrunk_to_fit = true;
    }

    // Clamp final panel height to safe_box if still slightly over (at extreme min_scale)
    if (best_panel_h > max_panel_h) {
        best_panel_h = max_panel_h;
        res.clamped_to_safe_box = true;
    }

    // Center horizontally in safe box, place in lower-center third of safe box
    res.panel_rect.width = best_panel_w;
    res.panel_rect.height = best_panel_h;
    res.panel_rect.x = res.safe_box.x + (res.safe_box.width - res.panel_rect.width) * 0.5f;
    float desired_y = res.safe_box.y + (res.safe_box.height - res.panel_rect.height) * 0.62f;
    if (desired_y < res.safe_box.y) {
        desired_y = res.safe_box.y;
        res.clamped_to_safe_box = true;
    }
    if (desired_y + res.panel_rect.height > res.safe_box.bottom()) {
        desired_y = res.safe_box.bottom() - res.panel_rect.height;
        res.clamped_to_safe_box = true;
    }
    res.panel_rect.y = desired_y;

    const float final_inner_x = res.panel_rect.x + pad_x;
    const float final_inner_w = std::max<float>(60.0f, res.panel_rect.width - 2.0f * pad_x);
    float cur_y = res.panel_rect.y + pad_y;

    res.wrapped_title = std::move(best_title);
    res.title_line_count = best_title_lines;
    if (best_title_lines > 0u) {
        res.title_rect.x = final_inner_x;
        res.title_rect.y = cur_y;
        res.title_rect.width = final_inner_w;
        res.title_rect.height = std::max<float>(0.0f, best_title_h - opt_gap);
        cur_y += best_title_h;
    }

    const float scaled_cursor_w = cursor_w * resolved_scale;
    const float scaled_cursor_h = cursor_h * resolved_scale;
    const float scaled_cursor_gap = cursor_gap * resolved_scale;
    const float avail_options_h = std::max<float>(20.0f, (res.panel_rect.bottom() - pad_y) - cur_y);

    if (use_horizontal) {
        const float slot_w = (final_inner_w - opt_gap) * 0.5f;
        const float slot_h = std::min<float>(best_boxes[0u].slot_rect.height, avail_options_h);
        for (std::size_t i = 0u; i < count; ++i) {
            auto& ob = best_boxes[i];
            ob.slot_rect.x = final_inner_x + static_cast<float>(i) * (slot_w + opt_gap);
            ob.slot_rect.y = cur_y;
            ob.slot_rect.width = slot_w;
            ob.slot_rect.height = slot_h;

            // Center text symmetrically inside slot_rect so left and right cursor badges mirror cleanly
            const float max_text_w = std::max<float>(
                12.0f,
                slot_w - (scaled_cursor_w + scaled_cursor_gap) * (req.symmetric_cursor ? 2.0f : 1.0f));
            ob.text_rect.width = std::min<float>(ob.text_rect.width, max_text_w);
            ob.text_rect.height = std::min<float>(ob.text_rect.height, slot_h);
            ob.text_rect.x = ob.slot_rect.center_x() - ob.text_rect.width * 0.5f;
            ob.text_rect.y = ob.slot_rect.center_y() - ob.text_rect.height * 0.5f;

            ob.left_cursor_rect.width = scaled_cursor_w;
            ob.left_cursor_rect.height = scaled_cursor_h;
            ob.left_cursor_rect.x = std::max<float>(
                ob.slot_rect.x,
                ob.text_rect.x - scaled_cursor_gap - scaled_cursor_w);
            ob.left_cursor_rect.y = ob.slot_rect.center_y() - scaled_cursor_h * 0.5f;

            ob.right_cursor_rect.width = scaled_cursor_w;
            ob.right_cursor_rect.height = scaled_cursor_h;
            ob.right_cursor_rect.x = std::min<float>(
                ob.slot_rect.right() - scaled_cursor_w,
                ob.text_rect.right() + scaled_cursor_gap);
            ob.right_cursor_rect.y = ob.slot_rect.center_y() - scaled_cursor_h * 0.5f;
        }
    } else {
        // Compute vertical scale factor only if total stack exceeds remaining panel height
        float raw_stack_h = 0.0f;
        for (std::size_t i = 0u; i < count; ++i) {
            raw_stack_h += best_boxes[i].slot_rect.height;
            if (i + 1u < count) {
                raw_stack_h += opt_gap;
            }
        }
        const float y_compress = (raw_stack_h > avail_options_h && raw_stack_h > 0.0f)
            ? (avail_options_h / raw_stack_h)
            : 1.0f;
        const float eff_gap = opt_gap * y_compress;

        float row_y = cur_y;
        for (std::size_t i = 0u; i < count; ++i) {
            auto& ob = best_boxes[i];
            const float slot_h = ob.slot_rect.height * y_compress;
            ob.slot_rect.x = final_inner_x;
            ob.slot_rect.y = row_y;
            ob.slot_rect.width = final_inner_w;
            ob.slot_rect.height = slot_h;

            const float max_text_w = std::max<float>(
                12.0f,
                final_inner_w - (scaled_cursor_w + scaled_cursor_gap) * (req.symmetric_cursor ? 2.0f : 1.0f));
            ob.text_rect.width = std::min<float>(ob.text_rect.width, max_text_w);
            ob.text_rect.height = std::min<float>(ob.text_rect.height, slot_h);

            // Center text horizontally inside the slot so left/right cursor badges are symmetric
            // around slot center_x (and strictly inside slot_rect).
            ob.text_rect.x = ob.slot_rect.center_x() - ob.text_rect.width * 0.5f;
            ob.text_rect.y = ob.slot_rect.center_y() - ob.text_rect.height * 0.5f;

            ob.left_cursor_rect.width = scaled_cursor_w;
            ob.left_cursor_rect.height = std::min<float>(scaled_cursor_h, slot_h);
            ob.left_cursor_rect.x = std::max<float>(
                ob.slot_rect.x,
                ob.text_rect.x - scaled_cursor_gap - scaled_cursor_w);
            ob.left_cursor_rect.y = ob.slot_rect.center_y() - ob.left_cursor_rect.height * 0.5f;

            ob.right_cursor_rect.width = scaled_cursor_w;
            ob.right_cursor_rect.height = std::min<float>(scaled_cursor_h, slot_h);
            ob.right_cursor_rect.x = std::min<float>(
                ob.slot_rect.right() - scaled_cursor_w,
                ob.text_rect.right() + scaled_cursor_gap);
            ob.right_cursor_rect.y = ob.slot_rect.center_y() - ob.right_cursor_rect.height * 0.5f;

            row_y += slot_h + eff_gap;
        }
    }

    (void)total_cursor_gutters;
    res.resolved_font_scale = resolved_scale;
    res.active_left_cursor = best_boxes[selected_idx].left_cursor_rect;
    res.active_right_cursor = best_boxes[selected_idx].right_cursor_rect;
    res.option_boxes = std::move(best_boxes);

    bool all_ok = rect_inside_safe_box(res.panel_rect, res.safe_box);
    if (res.title_line_count > 0u) {
        all_ok = all_ok && rect_inside_safe_box(res.title_rect, res.safe_box);
    }
    for (const auto& ob : res.option_boxes) {
        all_ok = all_ok &&
                 rect_inside_safe_box(ob.slot_rect, res.safe_box) &&
                 rect_inside_safe_box(ob.text_rect, res.safe_box) &&
                 rect_inside_safe_box(ob.left_cursor_rect, res.safe_box) &&
                 rect_inside_safe_box(ob.right_cursor_rect, res.safe_box);
    }
    res.all_within_safe_box = all_ok;
    res.valid = true;
    return res;
}

} // namespace vj::l10n
