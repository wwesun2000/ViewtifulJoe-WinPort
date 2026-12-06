#include "vj_comic_typography_engine.hpp"

#include <algorithm>
#include <cmath>

namespace vj::l10n {

TypoPaletteStyle VjComicTypographyEngine::resolve_palette(TypoPaletteToken token) noexcept {
    TypoPaletteStyle st{};
    st.outline_rgba = 0x101014FFu;
    st.shadow_rgba  = 0x000000D9u;
    switch (token) {
    case TypoPaletteToken::DialogueWhite:
        st.fill_rgba = 0xFFFDF8FFu;
        break;
    case TypoPaletteToken::HeroRed:
        st.fill_rgba = 0xE62117FFu;
        break;
    case TypoPaletteToken::VfxGold:
        st.fill_rgba = 0xFFD21EFFu;
        break;
    case TypoPaletteToken::AlertYellow:
        st.fill_rgba = 0xFFE94AFFu;
        break;
    case TypoPaletteToken::SystemCyan:
        st.fill_rgba = 0x4CE8FFFFu;
        break;
    }
    return st;
}

TypoStrokeShadowMetrics VjComicTypographyEngine::compute_stroke_shadow(uint32_t efb_scale_factor) noexcept {
    const uint32_t s = std::clamp<uint32_t>(efb_scale_factor, 1u, 6u);
    TypoStrokeShadowMetrics m{};
    m.scale_factor = s;
    // Scales smoothly from 1x native 480p (1.5px outline) up to 6x 4K+ (6.5px crisp ink border)
    m.outline_px   = 1.0f + 0.90f * static_cast<float>(s);
    m.shadow_dx_px = 1.0f + 0.85f * static_cast<float>(s);
    m.shadow_dy_px = 1.0f + 0.85f * static_cast<float>(s);
    return m;
}

uint32_t VjComicTypographyEngine::decode_utf8(std::string_view s, std::size_t& idx) noexcept {
    if (idx >= s.size()) {
        return 0u;
    }
    const auto b0 = static_cast<uint8_t>(s[idx]);
    if (b0 < 0x80u) {
        idx += 1u;
        return b0;
    }
    if ((b0 & 0xE0u) == 0xC0u && idx + 1u < s.size()) {
        const auto b1 = static_cast<uint8_t>(s[idx + 1u]);
        idx += 2u;
        return (static_cast<uint32_t>(b0 & 0x1Fu) << 6u) | static_cast<uint32_t>(b1 & 0x3Fu);
    }
    if ((b0 & 0xF0u) == 0xE0u && idx + 2u < s.size()) {
        const auto b1 = static_cast<uint8_t>(s[idx + 1u]);
        const auto b2 = static_cast<uint8_t>(s[idx + 2u]);
        idx += 3u;
        return (static_cast<uint32_t>(b0 & 0x0Fu) << 12u) |
               (static_cast<uint32_t>(b1 & 0x3Fu) << 6u) |
               static_cast<uint32_t>(b2 & 0x3Fu);
    }
    if ((b0 & 0xF8u) == 0xF0u && idx + 3u < s.size()) {
        const auto b1 = static_cast<uint8_t>(s[idx + 1u]);
        const auto b2 = static_cast<uint8_t>(s[idx + 2u]);
        const auto b3 = static_cast<uint8_t>(s[idx + 3u]);
        idx += 4u;
        return (static_cast<uint32_t>(b0 & 0x07u) << 18u) |
               (static_cast<uint32_t>(b1 & 0x3Fu) << 12u) |
               (static_cast<uint32_t>(b2 & 0x3Fu) << 6u) |
               static_cast<uint32_t>(b3 & 0x3Fu);
    }
    idx += 1u;
    return 0xFFFDu;
}

std::vector<uint32_t> VjComicTypographyEngine::to_codepoints(std::string_view s) {
    std::vector<uint32_t> cps;
    cps.reserve(s.size());
    std::size_t idx = 0u;
    while (idx < s.size()) {
        cps.push_back(decode_utf8(s, idx));
    }
    return cps;
}

bool VjComicTypographyEngine::is_cjk_closing_punct(uint32_t cp) noexcept {
    switch (cp) {
    case 0x3001u: // 、
    case 0x3002u: // 。
    case 0xFF0Cu: // ，
    case 0xFF01u: // ！
    case 0xFF1Fu: // ？
    case 0xFF09u: // ）
    case 0x300Du: // 」
    case 0x300Fu: // 』
    case 0x3011u: // 】
        return true;
    default:
        return false;
    }
}

bool VjComicTypographyEngine::is_cjk_opening_punct(uint32_t cp) noexcept {
    switch (cp) {
    case 0xFF08u: // （
    case 0x300Cu: // 「
    case 0x300Eu: // 『
    case 0x3010u: // 【
        return true;
    default:
        return false;
    }
}

float VjComicTypographyEngine::base_advance_for_cp(uint32_t cp, float font_px) noexcept {
    if (cp < 0x80u) {
        if (cp == ' ') {
            return font_px * 0.35f;
        }
        return font_px * 0.56f;
    }
    return font_px; // full-width CJK / Kana / fullwidth punct
}

float VjComicTypographyEngine::compute_pair_kerning(uint32_t prev_cp,
                                                    uint32_t next_cp,
                                                    float font_px,
                                                    bool enable_latin_kern,
                                                    bool enable_cjk_squeeze,
                                                    bool& out_was_cjk_squeeze,
                                                    bool& out_was_latin_kern) noexcept {
    out_was_cjk_squeeze = false;
    out_was_latin_kern  = false;

    if (enable_cjk_squeeze) {
        // Adjacent CJK closing + opening (e.g., 。「 or 、「 or ）（) -> 45% em squeeze
        if (is_cjk_closing_punct(prev_cp) && is_cjk_opening_punct(next_cp)) {
            out_was_cjk_squeeze = true;
            return -0.45f * font_px;
        }
        // Adjacent closing + closing (e.g., 。」 or ！？) -> 35% em squeeze
        if (is_cjk_closing_punct(prev_cp) && is_cjk_closing_punct(next_cp)) {
            out_was_cjk_squeeze = true;
            return -0.35f * font_px;
        }
        // Adjacent opening + opening (e.g., 「（) -> 35% em squeeze
        if (is_cjk_opening_punct(prev_cp) && is_cjk_opening_punct(next_cp)) {
            out_was_cjk_squeeze = true;
            return -0.35f * font_px;
        }
    }

    if (enable_latin_kern) {
        const bool tight_pair =
            (prev_cp == 'A' && (next_cp == 'V' || next_cp == 'W' || next_cp == 'Y')) ||
            (prev_cp == 'V' && (next_cp == 'A' || next_cp == 'a' || next_cp == 'o')) ||
            (prev_cp == 'T' && (next_cp == 'o' || next_cp == 'a' || next_cp == 'e')) ||
            (prev_cp == 'W' && (next_cp == 'a' || next_cp == 'e' || next_cp == 'o')) ||
            (prev_cp == 'L' && (next_cp == 'T' || next_cp == 'V' || next_cp == 'Y'));
        if (tight_pair) {
            out_was_latin_kern = true;
            return -0.09f * font_px;
        }
    }
    return 0.0f;
}

std::vector<VjComicTypographyEngine::ParsedSegment>
VjComicTypographyEngine::parse_ruby_segments(std::string_view input) {
    std::vector<ParsedSegment> segs;
    std::string plain_acc;

    auto flush_plain = [&]() {
        if (!plain_acc.empty()) {
            ParsedSegment s{};
            s.base_text = std::move(plain_acc);
            s.has_ruby  = false;
            segs.push_back(std::move(s));
            plain_acc.clear();
        }
    };

    const std::string_view kAozoraBar   = "\xEF\xBD\x9C"; // ｜
    const std::string_view kAozoraOpen  = "\xE3\x80\x8A"; // 《
    const std::string_view kAozoraClose = "\xE3\x80\x8B"; // 》
    const std::string_view kXmlPrefix   = "<RUBY=";

    std::size_t i = 0u;
    while (i < input.size()) {
        // Format 1: {base|ruby}
        if (input[i] == '{') {
            const std::size_t bar   = input.find('|', i + 1u);
            const std::size_t close = (bar != std::string_view::npos) ? input.find('}', bar + 1u) : std::string_view::npos;
            if (bar != std::string_view::npos && close != std::string_view::npos) {
                flush_plain();
                ParsedSegment s{};
                s.base_text = std::string(input.substr(i + 1u, bar - (i + 1u)));
                s.ruby_text = std::string(input.substr(bar + 1u, close - (bar + 1u)));
                s.has_ruby  = true;
                segs.push_back(std::move(s));
                i = close + 1u;
                continue;
            }
        }
        // Format 2: <RUBY=base|ruby>
        if (input.substr(i, kXmlPrefix.size()) == kXmlPrefix) {
            const std::size_t bar   = input.find('|', i + kXmlPrefix.size());
            const std::size_t close = (bar != std::string_view::npos) ? input.find('>', bar + 1u) : std::string_view::npos;
            if (bar != std::string_view::npos && close != std::string_view::npos) {
                flush_plain();
                ParsedSegment s{};
                s.base_text = std::string(input.substr(i + kXmlPrefix.size(), bar - (i + kXmlPrefix.size())));
                s.ruby_text = std::string(input.substr(bar + 1u, close - (bar + 1u)));
                s.has_ruby  = true;
                segs.push_back(std::move(s));
                i = close + 1u;
                continue;
            }
        }
        // Format 3: ｜base《ruby》
        if (input.substr(i, kAozoraBar.size()) == kAozoraBar) {
            const std::size_t open  = input.find(kAozoraOpen, i + kAozoraBar.size());
            const std::size_t close = (open != std::string_view::npos) ? input.find(kAozoraClose, open + kAozoraOpen.size()) : std::string_view::npos;
            if (open != std::string_view::npos && close != std::string_view::npos) {
                flush_plain();
                ParsedSegment s{};
                s.base_text = std::string(input.substr(i + kAozoraBar.size(), open - (i + kAozoraBar.size())));
                s.ruby_text = std::string(input.substr(open + kAozoraOpen.size(), close - (open + kAozoraOpen.size())));
                s.has_ruby  = true;
                segs.push_back(std::move(s));
                i = close + kAozoraClose.size();
                continue;
            }
        }

        plain_acc.push_back(input[i]);
        ++i;
    }
    flush_plain();
    return segs;
}

TypoLayoutResult VjComicTypographyEngine::layout_text(std::string_view utf8_input,
                                                      const TypoLayoutConfig& cfg) const {
    TypoLayoutResult res{};
    res.stroke_metrics = compute_stroke_shadow(cfg.efb_scale_factor);
    res.palette_style  = resolve_palette(cfg.palette);

    const float base_px = std::clamp<float>(cfg.base_font_px, 8.0f, 128.0f);
    const float ruby_px = base_px * std::clamp<float>(cfg.ruby_scale_ratio, 0.35f, 0.70f);
    const bool  emit_ruby = (cfg.locale == TypoLocale::JaJp);

    const auto segments = parse_ruby_segments(utf8_input);
    const float base_y  = emit_ruby ? (ruby_px + cfg.ruby_gap_px) : 0.0f;

    float cursor_x = 0.0f;
    uint32_t prev_cp = 0u;

    for (const auto& seg : segments) {
        if (seg.has_ruby) {
            ++res.ruby_segments_found;
        }
        res.plain_base_text.append(seg.base_text);

        const float seg_start_x = cursor_x;
        const auto base_cps = to_codepoints(seg.base_text);
        for (uint32_t cp : base_cps) {
            bool was_cjk = false;
            bool was_lat = false;
            float kern = 0.0f;
            if (prev_cp != 0u) {
                kern = compute_pair_kerning(
                    prev_cp, cp, base_px, cfg.enable_latin_kern, cfg.enable_cjk_squeeze, was_cjk, was_lat);
                if (was_cjk) {
                    ++res.cjk_squeeze_count;
                }
                if (was_lat) {
                    ++res.latin_kern_count;
                }
                cursor_x += kern;
            }
            const float adv = base_advance_for_cp(cp, base_px);
            TypoPlacedGlyph g{};
            g.codepoint     = cp;
            g.x             = cursor_x;
            g.y             = base_y;
            g.advance_x     = adv;
            g.font_px       = base_px;
            g.kerning_delta = kern;
            g.is_ruby       = false;
            g.fill_rgba     = res.palette_style.fill_rgba;
            g.outline_rgba  = res.palette_style.outline_rgba;
            res.base_glyphs.push_back(g);

            cursor_x += adv;
            prev_cp = cp;
        }
        const float seg_end_x = cursor_x;

        // Emit centered ruby furigana above the base kanji span for ja_JP ONLY
        if (emit_ruby && seg.has_ruby && !seg.ruby_text.empty()) {
            const auto ruby_cps = to_codepoints(seg.ruby_text);
            float ruby_total_w = 0.0f;
            for (uint32_t rcp : ruby_cps) {
                ruby_total_w += base_advance_for_cp(rcp, ruby_px);
            }
            const float seg_center_x = (seg_start_x + seg_end_x) * 0.5f;
            float rx = seg_center_x - ruby_total_w * 0.5f;
            const float ry = base_y - ruby_px - cfg.ruby_gap_px;

            for (uint32_t rcp : ruby_cps) {
                const float radv = base_advance_for_cp(rcp, ruby_px);
                TypoPlacedGlyph rg{};
                rg.codepoint    = rcp;
                rg.x            = rx;
                rg.y            = ry;
                rg.advance_x    = radv;
                rg.font_px      = ruby_px;
                rg.is_ruby      = true;
                rg.fill_rgba    = res.palette_style.fill_rgba;
                rg.outline_rgba = res.palette_style.outline_rgba;
                res.ruby_glyphs.push_back(rg);
                rx += radv;
            }
            ++res.ruby_segments_emitted;
        }
    }

    res.total_width_px  = cursor_x;
    res.total_height_px = base_y + base_px;
    return res;
}

} // namespace vj::l10n
