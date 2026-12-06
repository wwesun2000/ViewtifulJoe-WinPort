#include "vj_dialogue_parser.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace vj::l10n {

namespace {

bool equals_icase_sv(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0u; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool starts_with_icase_sv(std::string_view s, std::string_view prefix) noexcept {
    if (s.size() < prefix.size()) return false;
    return equals_icase_sv(s.substr(0u, prefix.size()), prefix);
}

bool parse_hex_rgb24(std::string_view hex, uint32_t& out_rgba) noexcept {
    if (hex.size() != 6u) return false;
    uint32_t rgb = 0u;
    for (char c : hex) {
        rgb <<= 4u;
        if (c >= '0' && c <= '9') {
            rgb |= static_cast<uint32_t>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            rgb |= static_cast<uint32_t>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            rgb |= static_cast<uint32_t>(c - 'A' + 10);
        } else {
            return false;
        }
    }
    out_rgba = (rgb << 8u) | 0xFFu;
    return true;
}

ComicPaletteToken nearest_palette_token(uint32_t rgba) noexcept {
    switch (rgba) {
        case static_cast<uint32_t>(ComicPaletteToken::HeroRed):       return ComicPaletteToken::HeroRed;
        case static_cast<uint32_t>(ComicPaletteToken::VfxGold):       return ComicPaletteToken::VfxGold;
        case static_cast<uint32_t>(ComicPaletteToken::AlertYellow):   return ComicPaletteToken::AlertYellow;
        case static_cast<uint32_t>(ComicPaletteToken::SystemCyan):    return ComicPaletteToken::SystemCyan;
        case static_cast<uint32_t>(ComicPaletteToken::OutlineBlack):  return ComicPaletteToken::OutlineBlack;
        case static_cast<uint32_t>(ComicPaletteToken::DialogueWhite): return ComicPaletteToken::DialogueWhite;
        default: break;
    }
    const uint32_t r = (rgba >> 24u) & 0xFFu;
    const uint32_t g = (rgba >> 16u) & 0xFFu;
    const uint32_t b = (rgba >> 8u)  & 0xFFu;
    if (r > 180u && g < 80u && b < 80u)   return ComicPaletteToken::HeroRed;
    if (r > 200u && g > 170u && b < 110u) return ComicPaletteToken::VfxGold;
    if (r < 120u && g > 180u && b > 200u) return ComicPaletteToken::SystemCyan;
    return ComicPaletteToken::DialogueWhite;
}

uint32_t parse_u32_decimal(std::string_view s) noexcept {
    uint32_t v = 0u;
    for (char c : s) {
        if (c >= '0' && c <= '9') {
            v = v * 10u + static_cast<uint32_t>(c - '0');
        }
    }
    return v;
}

// Returns true if s contains at least one visible character (ignoring ASCII whitespace and UTF-8 ideographic space U+3000).
bool has_visible_text(std::string_view s) noexcept {
    size_t i = 0u;
    while (i < s.size()) {
        const unsigned char b = static_cast<unsigned char>(s[i]);
        if (b == ' ' || b == '\t' || b == '\r' || b == '\n') {
            ++i;
            continue;
        }
        // UTF-8 full-width space U+3000 = E3 80 80
        if (b == 0xE3u && i + 2u < s.size() &&
            static_cast<unsigned char>(s[i + 1u]) == 0x80u &&
            static_cast<unsigned char>(s[i + 2u]) == 0x80u) {
            i += 3u;
            continue;
        }
        return true;
    }
    return false;
}

} // namespace

ComicPaletteToken resolve_dialogue_color_tag(std::string_view tag_value, uint32_t& out_rgba) noexcept {
    if (equals_icase_sv(tag_value, "HeroRed") || equals_icase_sv(tag_value, "Red")) {
        out_rgba = static_cast<uint32_t>(ComicPaletteToken::HeroRed);
        return ComicPaletteToken::HeroRed;
    }
    if (equals_icase_sv(tag_value, "CelCyan") || equals_icase_sv(tag_value, "SystemCyan") ||
        equals_icase_sv(tag_value, "Cyan")) {
        out_rgba = static_cast<uint32_t>(ComicPaletteToken::SystemCyan);
        return ComicPaletteToken::SystemCyan;
    }
    if (equals_icase_sv(tag_value, "VfxGold") || equals_icase_sv(tag_value, "Gold")) {
        out_rgba = static_cast<uint32_t>(ComicPaletteToken::VfxGold);
        return ComicPaletteToken::VfxGold;
    }
    if (equals_icase_sv(tag_value, "AlertYellow") || equals_icase_sv(tag_value, "Yellow")) {
        out_rgba = static_cast<uint32_t>(ComicPaletteToken::AlertYellow);
        return ComicPaletteToken::AlertYellow;
    }
    if (equals_icase_sv(tag_value, "DialogueWhite") || equals_icase_sv(tag_value, "White") ||
        equals_icase_sv(tag_value, "Default")) {
        out_rgba = static_cast<uint32_t>(ComicPaletteToken::DialogueWhite);
        return ComicPaletteToken::DialogueWhite;
    }
    if (tag_value.size() == 7u && tag_value[0] == '#') {
        uint32_t parsed = 0u;
        if (parse_hex_rgb24(tag_value.substr(1u), parsed)) {
            out_rgba = parsed;
            return nearest_palette_token(parsed);
        }
    }
    out_rgba = static_cast<uint32_t>(ComicPaletteToken::DialogueWhite);
    return ComicPaletteToken::DialogueWhite;
}

ComicPaletteToken resolve_speaker_palette(std::string_view speaker_name) noexcept {
    if (equals_icase_sv(speaker_name, "Joe") || speaker_name == "乔伊" || speaker_name == "ジョー" ||
        equals_icase_sv(speaker_name, "Alastor") || speaker_name == "阿拉斯托" || speaker_name == "アラストル") {
        return ComicPaletteToken::HeroRed;
    }
    if (equals_icase_sv(speaker_name, "Blue") || equals_icase_sv(speaker_name, "Captain Blue") ||
        equals_icase_sv(speaker_name, "King Blue") || speaker_name == "蓝队长" || speaker_name == "蓝王" ||
        equals_icase_sv(speaker_name, "System") || speaker_name == "系统") {
        return ComicPaletteToken::SystemCyan;
    }
    if (equals_icase_sv(speaker_name, "Hulk") || equals_icase_sv(speaker_name, "Hulk Davidson") ||
        equals_icase_sv(speaker_name, "Charles") || equals_icase_sv(speaker_name, "Gran Bruce") ||
        equals_icase_sv(speaker_name, "Fire Leo")) {
        return ComicPaletteToken::AlertYellow;
    }
    if (equals_icase_sv(speaker_name, "Silvia") || speaker_name == "希尔维亚" || speaker_name == "シルヴィア") {
        return ComicPaletteToken::VfxGold;
    }
    return ComicPaletteToken::VfxGold;
}

std::vector<std::vector<uint8_t>> split_shift_jis_pages(
    std::span<const uint8_t> raw_bytes,
    uint8_t page_break_byte
) {
    std::vector<std::vector<uint8_t>> pages;
    std::vector<uint8_t> current;

    size_t i = 0u;
    while (i < raw_bytes.size()) {
        const uint8_t b = raw_bytes[i];
        if (b == 0x00u) {
            break;
        }
        if (is_shift_jis_lead_byte(b) && (i + 1u) < raw_bytes.size() &&
            is_shift_jis_trail_byte(raw_bytes[i + 1u])) {
            current.push_back(b);
            current.push_back(raw_bytes[i + 1u]);
            i += 2u;
            continue;
        }
        if (b == page_break_byte) {
            if (!current.empty()) {
                pages.push_back(std::move(current));
                current.clear();
            }
            ++i;
            continue;
        }
        current.push_back(b);
        ++i;
    }

    if (!current.empty()) {
        pages.push_back(std::move(current));
    }
    return pages;
}

void DialoguePaginator::reset() noexcept {
    active_page_idx_   = 0u;
    finished_          = pages_.empty();
    waiting_for_input_ = (!pages_.empty() && pages_[0].requires_wait_input);
}

void DialoguePaginator::load_script(std::string_view utf8_script, size_t max_cols) {
    pages_.clear();
    last_script_.assign(utf8_script.data(), utf8_script.size());

    struct ColorState {
        ComicPaletteToken token;
        uint32_t          rgba;
    };
    const ColorState kDefaultColor{
        ComicPaletteToken::DialogueWhite,
        static_cast<uint32_t>(ComicPaletteToken::DialogueWhite)
    };
    std::vector<ColorState> color_stack;
    color_stack.push_back(kDefaultColor);

    auto active_color = [&]() -> const ColorState& {
        return color_stack.back();
    };
    auto push_color = [&](std::string_view tag_val) {
        uint32_t rgba = kDefaultColor.rgba;
        const ComicPaletteToken tok = resolve_dialogue_color_tag(tag_val, rgba);
        color_stack.push_back(ColorState{tok, rgba});
    };
    auto pop_color = [&]() {
        if (color_stack.size() > 1u) {
            color_stack.pop_back();
        }
    };
    auto reset_color = [&]() {
        color_stack.clear();
        color_stack.push_back(kDefaultColor);
    };

    std::string       cur_speaker;
    ComicPaletteToken cur_speaker_pal = ComicPaletteToken::VfxGold;
    bool              pending_newline = false;
    uint32_t          pending_wait    = 0u;

    DialoguePage page{};
    std::string  accum;

    auto flush_span = [&]() {
        if (accum.empty()) return;
        DialogueColorSpan span{};
        span.text            = std::move(accum);
        span.token           = active_color().token;
        span.rgba            = active_color().rgba;
        span.starts_new_line = pending_newline;
        span.wait_frames     = pending_wait;
        accum.clear();
        pending_newline = false;
        pending_wait    = 0u;

        if (!page.plain_text.empty() && span.starts_new_line && page.plain_text.back() != '\n') {
            page.plain_text.push_back('\n');
        }
        page.plain_text += span.text;
        page.spans.push_back(std::move(span));
    };

    auto finalize_page = [&](bool force_keep) {
        flush_span();
        if (!force_keep && (page.spans.empty() || !has_visible_text(page.plain_text))) {
            page = DialoguePage{};
            pending_newline = false;
            pending_wait    = 0u;
            return;
        }
        page.page_index      = pages_.size();
        page.speaker_name    = cur_speaker;
        page.speaker_palette = cur_speaker_pal;
        page.wrapped_text    = wrap_text_kinsoku(page.plain_text, max_cols);
        pages_.push_back(std::move(page));
        page = DialoguePage{};
        pending_newline = false;
        pending_wait    = 0u;
    };

    size_t i = 0u;
    while (i < utf8_script.size()) {
        const char ch = utf8_script[i];

        // Square-bracket tags: [PAGE], [NL], [WAIT], [WAIT=N], [SPEAKER=Name], [COLOR=...], [/COLOR]
        if (ch == '[') {
            const size_t close = utf8_script.find(']', i + 1u);
            if (close != std::string_view::npos) {
                const std::string_view tag = utf8_script.substr(i + 1u, close - i - 1u);
                if (equals_icase_sv(tag, "PAGE")) {
                    page.requires_wait_input = true;
                    finalize_page(false);
                    i = close + 1u;
                    continue;
                }
                if (equals_icase_sv(tag, "NL")) {
                    flush_span();
                    pending_newline = true;
                    i = close + 1u;
                    continue;
                }
                if (equals_icase_sv(tag, "WAIT")) {
                    flush_span();
                    page.requires_wait_input = true;
                    i = close + 1u;
                    continue;
                }
                if (starts_with_icase_sv(tag, "WAIT=")) {
                    flush_span();
                    const uint32_t wf = parse_u32_decimal(tag.substr(5u));
                    page.requires_wait_input = true;
                    page.wait_frames = (std::max)(page.wait_frames, wf);
                    pending_wait = wf;
                    i = close + 1u;
                    continue;
                }
                if (starts_with_icase_sv(tag, "SPEAKER=")) {
                    flush_span();
                    const std::string_view sp = tag.substr(8u);
                    cur_speaker.assign(sp.data(), sp.size());
                    cur_speaker_pal = resolve_speaker_palette(sp);
                    i = close + 1u;
                    continue;
                }
                if (starts_with_icase_sv(tag, "COLOR=")) {
                    flush_span();
                    push_color(tag.substr(6u));
                    i = close + 1u;
                    continue;
                }
                if (equals_icase_sv(tag, "/COLOR")) {
                    flush_span();
                    pop_color();
                    i = close + 1u;
                    continue;
                }
            }
        }

        // Angle-bracket tags:
        //   <04> PageBreak, <01>/<0A> LineBreak, <05> WaitInput,
        //   <C0> Reset color, <C1>..<C4> Push color, </C1>..</C4>/</C> Pop color
        if (ch == '<') {
            const size_t close = utf8_script.find('>', i + 1u);
            if (close != std::string_view::npos && close > i + 1u && (close - i - 1u) <= 4u) {
                const std::string_view tag = utf8_script.substr(i + 1u, close - i - 1u);
                if (equals_icase_sv(tag, "/C") || equals_icase_sv(tag, "/C0") ||
                    equals_icase_sv(tag, "/C1") || equals_icase_sv(tag, "/C2") ||
                    equals_icase_sv(tag, "/C3") || equals_icase_sv(tag, "/C4")) {
                    flush_span();
                    pop_color();
                    i = close + 1u;
                    continue;
                }
                bool all_hex = true;
                for (char hc : tag) {
                    if (!std::isxdigit(static_cast<unsigned char>(hc))) {
                        all_hex = false;
                        break;
                    }
                }
                if (all_hex) {
                    if (equals_icase_sv(tag, "04")) {
                        page.requires_wait_input = true;
                        finalize_page(false);
                        i = close + 1u;
                        continue;
                    }
                    if (equals_icase_sv(tag, "01") || equals_icase_sv(tag, "0A")) {
                        flush_span();
                        pending_newline = true;
                        i = close + 1u;
                        continue;
                    }
                    if (equals_icase_sv(tag, "05")) {
                        flush_span();
                        page.requires_wait_input = true;
                        i = close + 1u;
                        continue;
                    }
                    if (equals_icase_sv(tag, "C0")) {
                        flush_span();
                        reset_color();
                        i = close + 1u;
                        continue;
                    }
                    if (equals_icase_sv(tag, "C1")) {
                        flush_span();
                        push_color("HeroRed");
                        i = close + 1u;
                        continue;
                    }
                    if (equals_icase_sv(tag, "C2")) {
                        flush_span();
                        push_color("CelCyan");
                        i = close + 1u;
                        continue;
                    }
                    if (equals_icase_sv(tag, "C3")) {
                        flush_span();
                        push_color("VfxGold");
                        i = close + 1u;
                        continue;
                    }
                    if (equals_icase_sv(tag, "C4")) {
                        flush_span();
                        push_color("AlertYellow");
                        i = close + 1u;
                        continue;
                    }
                }
            }
        }

        if (ch == '\r') {
            ++i;
            continue;
        }
        if (ch == '\n') {
            flush_span();
            pending_newline = true;
            ++i;
            continue;
        }

        accum.push_back(ch);
        ++i;
    }

    finalize_page(false);
    reset();
}

void DialoguePaginator::update_active_pointer(
    uint32_t guest_text_ptr,
    std::string_view utf8_script,
    size_t max_cols
) {
    if (guest_text_ptr != 0u && guest_text_ptr == active_guest_ptr_ && last_script_ == utf8_script) {
        return; // Keep active page intact across frames for the same guest text pointer
    }
    active_guest_ptr_ = guest_text_ptr;
    load_script(utf8_script, max_cols);
}

bool DialoguePaginator::is_finished() const noexcept {
    return finished_ || pages_.empty();
}

const DialoguePage* DialoguePaginator::active_page() const noexcept {
    if (pages_.empty() || finished_ || active_page_idx_ >= pages_.size()) {
        return nullptr;
    }
    return &pages_[active_page_idx_];
}

bool DialoguePaginator::confirm_input() noexcept {
    if (pages_.empty() || finished_) {
        finished_ = true;
        return false;
    }
    if (waiting_for_input_ && active_page_idx_ + 1u >= pages_.size()) {
        waiting_for_input_ = false;
        finished_ = true;
        return false;
    }
    return advance_page();
}

bool DialoguePaginator::advance_page() noexcept {
    if (pages_.empty() || finished_) {
        finished_ = true;
        return false;
    }
    if (active_page_idx_ + 1u < pages_.size()) {
        active_page_idx_ += 1u;
        waiting_for_input_ = pages_[active_page_idx_].requires_wait_input;
        return true;
    }
    finished_ = true;
    waiting_for_input_ = false;
    return false;
}

bool DialoguePaginator::seek_page(size_t page_index) noexcept {
    if (page_index >= pages_.size()) {
        return false;
    }
    active_page_idx_   = page_index;
    finished_          = false;
    waiting_for_input_ = pages_[page_index].requires_wait_input;
    return true;
}

DialoguePageLayout DialoguePaginator::layout_active_page(
    float base_x,
    float base_y,
    const ngc::LocalizationOverlayConfig& cfg,
    ngc::AspectRatioMode aspect_mode,
    size_t max_cols
) const {
    DialoguePageLayout out{};
    const DialoguePage* cur = active_page();
    if (!cur) {
        return out;
    }
    out.page = *cur;
    std::string combined = cur->plain_text;
    if (!cur->speaker_name.empty()) {
        combined = "【" + cur->speaker_name + "】\n" + cur->plain_text;
    }
    out.box = layout_dialogue_box(base_x, base_y, combined, cfg, max_cols);

    constexpr float kBaseW  = 512.0f;
    constexpr float kBaseH  = 448.0f;
    constexpr float kBase43 = 4.0f / 3.0f;

    const float target_aspect = ngc::resolve_target_aspect_ratio(aspect_mode);
    const float canvas_w      = kBaseW * (target_aspect / kBase43);
    const float pillar_pad    = (std::max)(0.0f, (canvas_w - kBaseW) * 0.5f);

    const float safe_min_x = pillar_pad + kDialogueSafePortraitSideMargin;
    const float safe_max_x = pillar_pad + kBaseW - kDialogueSafePortraitSideMargin;
    const float safe_min_y = kDialogueSafeTopMargin;
    const float safe_max_y = kBaseH - kDialogueSafeBottomSprocketMargin;

    const float clamped_w = (std::min)(out.box.width, safe_max_x - safe_min_x);
    const float clamped_h = (std::min)(out.box.height, safe_max_y - safe_min_y);

    out.logical_canvas_w = canvas_w;
    out.logical_canvas_h = kBaseH;
    out.safe_x           = std::clamp(pillar_pad + out.box.x, safe_min_x, safe_max_x - clamped_w);
    out.safe_y           = std::clamp(out.box.y, safe_min_y, safe_max_y - clamped_h);
    out.safe_w           = clamped_w;
    out.safe_h           = clamped_h;
    out.scale_x          = out.box.scale;
    out.scale_y          = out.box.scale;
    return out;
}

} // namespace vj::l10n
