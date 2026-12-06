#include "vj_l10n.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace vj::l10n {

namespace {

constexpr int kMaxJsonDepth = 32;

void append_utf8_cp(uint32_t cp, std::string& out) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool parse_hex4(const std::string& src, size_t pos, uint32_t& out_val) noexcept {
    if (pos + 4u > src.size()) {
        return false;
    }
    uint32_t v = 0u;
    for (size_t k = 0u; k < 4u; ++k) {
        const char h = src[pos + k];
        v <<= 4u;
        if (h >= '0' && h <= '9') {
            v |= static_cast<uint32_t>(h - '0');
        } else if (h >= 'a' && h <= 'f') {
            v |= static_cast<uint32_t>(h - 'a' + 10);
        } else if (h >= 'A' && h <= 'F') {
            v |= static_cast<uint32_t>(h - 'A' + 10);
        } else {
            return false;
        }
    }
    out_val = v;
    return true;
}

bool parse_json_string(const std::string& src, size_t& pos, std::string& out) {
    if (pos >= src.size() || src[pos] != '"') {
        return false;
    }
    ++pos;
    out.clear();
    while (pos < src.size()) {
        const char ch = src[pos++];
        if (ch == '"') {
            return true;
        }
        if (ch == '\\' && pos < src.size()) {
            const char esc = src[pos++];
            switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0u;
                    if (parse_hex4(src, pos, cp)) {
                        pos += 4u;
                        if (cp >= 0xD800u && cp <= 0xDBFFu && pos + 6u <= src.size() &&
                            src[pos] == '\\' && src[pos + 1u] == 'u') {
                            uint32_t low = 0u;
                            if (parse_hex4(src, pos + 2u, low) && low >= 0xDC00u && low <= 0xDFFFu) {
                                pos += 6u;
                                cp = 0x10000u + (((cp - 0xD800u) << 10u) | (low - 0xDC00u));
                            }
                        }
                        append_utf8_cp(cp, out);
                    }
                    break;
                }
                default:
                    out.push_back(esc);
                    break;
            }
        } else {
            out.push_back(ch);
        }
    }
    return false;
}

void skip_ws(const std::string& src, size_t& pos) noexcept {
    while (pos < src.size()) {
        const char c = src[pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++pos;
        } else {
            break;
        }
    }
}

bool skip_json_value(const std::string& src, size_t& pos, int depth);

bool skip_json_object(const std::string& src, size_t& pos, int depth) {
    if (depth > kMaxJsonDepth || pos >= src.size() || src[pos] != '{') return false;
    ++pos;
    skip_ws(src, pos);
    if (pos < src.size() && src[pos] == '}') {
        ++pos;
        return true;
    }
    while (pos < src.size()) {
        skip_ws(src, pos);
        std::string k;
        if (!parse_json_string(src, pos, k)) return false;
        skip_ws(src, pos);
        if (pos >= src.size() || src[pos] != ':') return false;
        ++pos;
        skip_ws(src, pos);
        if (!skip_json_value(src, pos, depth + 1)) return false;
        skip_ws(src, pos);
        if (pos < src.size() && src[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < src.size() && src[pos] == '}') {
            ++pos;
            return true;
        }
        return false;
    }
    return false;
}

bool skip_json_array(const std::string& src, size_t& pos, int depth) {
    if (depth > kMaxJsonDepth || pos >= src.size() || src[pos] != '[') return false;
    ++pos;
    skip_ws(src, pos);
    if (pos < src.size() && src[pos] == ']') {
        ++pos;
        return true;
    }
    while (pos < src.size()) {
        skip_ws(src, pos);
        if (!skip_json_value(src, pos, depth + 1)) return false;
        skip_ws(src, pos);
        if (pos < src.size() && src[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < src.size() && src[pos] == ']') {
            ++pos;
            return true;
        }
        return false;
    }
    return false;
}

bool skip_json_value(const std::string& src, size_t& pos, int depth) {
    if (depth > kMaxJsonDepth || pos >= src.size()) return false;
    skip_ws(src, pos);
    if (pos >= src.size()) return false;
    const char c = src[pos];
    if (c == '"') {
        std::string tmp;
        return parse_json_string(src, pos, tmp);
    }
    if (c == '{') return skip_json_object(src, pos, depth + 1);
    if (c == '[') return skip_json_array(src, pos, depth + 1);
    if (src.compare(pos, 4u, "true") == 0)  { pos += 4u; return true; }
    if (src.compare(pos, 5u, "false") == 0) { pos += 5u; return true; }
    if (src.compare(pos, 4u, "null") == 0)  { pos += 4u; return true; }
    if (c == '-' || (c >= '0' && c <= '9')) {
        while (pos < src.size()) {
            const char n = src[pos];
            if ((n >= '0' && n <= '9') || n == '-' || n == '+' || n == '.' || n == 'e' || n == 'E') {
                ++pos;
            } else {
                break;
            }
        }
        return true;
    }
    return false;
}

bool parse_entry_object(
    const std::string& src,
    size_t& pos,
    const std::string& active_locale,
    DictionaryEntry& out_entry
) {
    if (pos >= src.size() || src[pos] != '{') return false;
    ++pos;
    out_entry = DictionaryEntry{};
    std::string fallback_text;
    std::string locale_text;
    bool has_explicit_text = false;

    skip_ws(src, pos);
    if (pos < src.size() && src[pos] == '}') {
        ++pos;
        return true;
    }
    while (pos < src.size()) {
        skip_ws(src, pos);
        std::string field;
        if (!parse_json_string(src, pos, field)) return false;
        skip_ws(src, pos);
        if (pos >= src.size() || src[pos] != ':') return false;
        ++pos;
        skip_ws(src, pos);
        if (pos < src.size() && src[pos] == '"') {
            std::string val;
            if (!parse_json_string(src, pos, val)) return false;
            if (field == "text") {
                out_entry.text = std::move(val);
                has_explicit_text = true;
            } else if (field == "palette") {
                out_entry.palette = parse_palette_token_name(val);
            } else if (field == "scope") {
                out_entry.scope = parse_overlay_scope_name(val);
            } else if (field == "page_tag") {
                if (!val.empty()) out_entry.page_tag = std::move(val);
            } else if (!active_locale.empty() && field == active_locale) {
                locale_text = std::move(val);
            } else if (fallback_text.empty() &&
                       (field == "zh-CN" || field == "en-US" || field == "ja-JP" || field == "zh-TW")) {
                fallback_text = std::move(val);
            }
        } else {
            if (!skip_json_value(src, pos, 1)) return false;
        }
        skip_ws(src, pos);
        if (pos < src.size() && src[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < src.size() && src[pos] == '}') {
            ++pos;
            if (!has_explicit_text) {
                out_entry.text = !locale_text.empty() ? std::move(locale_text) : std::move(fallback_text);
            }
            return true;
        }
        return false;
    }
    return false;
}

bool equals_ascii_icase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0u; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

} // namespace

ComicPaletteToken parse_palette_token_name(const std::string& name) noexcept {
    if (name == "HeroRed")       return ComicPaletteToken::HeroRed;
    if (name == "VfxGold")       return ComicPaletteToken::VfxGold;
    if (name == "AlertYellow")   return ComicPaletteToken::AlertYellow;
    if (name == "SystemCyan")    return ComicPaletteToken::SystemCyan;
    if (name == "OutlineBlack")  return ComicPaletteToken::OutlineBlack;
    if (name == "ShadowDark")    return ComicPaletteToken::ShadowDark;
    return ComicPaletteToken::DialogueWhite;
}

uint32_t next_utf8_cp(const std::string& s, size_t& io_index, size_t& out_byte_len) noexcept {
    if (io_index >= s.size()) {
        out_byte_len = 0u;
        return 0u;
    }
    const unsigned char c = static_cast<unsigned char>(s[io_index]);
    if (c < 0x80u) {
        out_byte_len = 1u;
        io_index += 1u;
        return c;
    }
    size_t n = 1u;
    uint32_t cp = c;
    uint32_t min_cp = 0u;
    if ((c & 0xF8u) == 0xF0u && io_index + 3u < s.size()) {
        n = 4u; cp = c & 0x07u; min_cp = 0x10000u;
    } else if ((c & 0xF0u) == 0xE0u && io_index + 2u < s.size()) {
        n = 3u; cp = c & 0x0Fu; min_cp = 0x800u;
    } else if ((c & 0xE0u) == 0xC0u && io_index + 1u < s.size()) {
        n = 2u; cp = c & 0x1Fu; min_cp = 0x80u;
    }
    for (size_t k = 1u; k < n; ++k) {
        const unsigned char cont = static_cast<unsigned char>(s[io_index + k]);
        if ((cont & 0xC0u) != 0x80u) {
            out_byte_len = 1u;
            io_index += 1u;
            return 0xFFFDu;
        }
        cp = (cp << 6u) | (cont & 0x3Fu);
    }
    if (n > 1u && (cp < min_cp || cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))) {
        out_byte_len = 1u;
        io_index += 1u;
        return 0xFFFDu;
    }
    out_byte_len = n;
    io_index += n;
    return cp;
}

size_t cp_display_cols(uint32_t cp) noexcept {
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
    if (cp >= 0x2190u && cp <= 0x25FFu) return 2u;
    if (cp >= 0x2000u && cp <= 0x206Fu) return 2u;
    return 1u;
}

bool cp_no_line_start(uint32_t cp) noexcept {
    switch (cp) {
        case 0x3001u: case 0x3002u: case 0x3005u: case 0x301Cu: case 0x30FCu:
        case 0x30FBu: case 0xFF0Cu: case 0xFF0Eu: case 0xFF01u: case 0xFF1Fu: case 0xFF1Bu:
        case 0xFF1Au: case 0xFF09u: case 0x3009u: case 0x300Bu: case 0x300Du: case 0x300Fu: case 0x3011u:
        case 0x3015u: case 0x3017u: case 0xFF3Du: case 0xFF5Du: case 0xFF60u:
        case 0x3041u: case 0x3043u: case 0x3045u: case 0x3047u: case 0x3049u:
        case 0x3063u: case 0x3083u: case 0x3085u: case 0x3087u: case 0x308Eu:
        case 0x30A1u: case 0x30A3u: case 0x30A5u: case 0x30A7u: case 0x30A9u:
        case 0x30C3u: case 0x30E3u: case 0x30E5u: case 0x30E7u: case 0x30EEu:
        case 0x30F5u: case 0x30F6u:
        case 0x2026u: case 0x2019u: case 0x201Du: case 0x2014u: case 0x00B7u:
        case '.': case ',': case '!': case '?': case ':': case ';': case ')': case ']': case '}':
            return true;
        default:
            return false;
    }
}

bool cp_no_line_end(uint32_t cp) noexcept {
    switch (cp) {
        case 0x3008u: case 0x300Au: case 0x300Cu: case 0x300Eu: case 0x3010u:
        case 0x3014u: case 0x3016u: case 0xFF08u: case 0xFF3Bu: case 0xFF5Bu:
        case 0x2018u: case 0x201Cu: case '(': case '[': case '{':
            return true;
        default:
            return false;
    }
}

size_t display_cols(const std::string& utf8_line) noexcept {
    size_t cols = 0u;
    size_t i = 0u;
    while (i < utf8_line.size()) {
        size_t n = 1u;
        const uint32_t cp = next_utf8_cp(utf8_line, i, n);
        cols += cp_display_cols(cp);
    }
    return cols;
}

std::string trim_ascii(const std::string& s) {
    size_t b = 0u;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) {
        ++b;
    }
    size_t e = s.size();
    while (e > b && (s[e - 1u] == ' ' || s[e - 1u] == '\t' || s[e - 1u] == '\r' || s[e - 1u] == '\n')) {
        --e;
    }
    return s.substr(b, e - b);
}

std::string strip_hex_control_tags(const std::string& s, const std::string& page_tag) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0u; i < s.size(); ++i) {
        if (s[i] == '<') {
            size_t j = i + 1u;
            while (j < s.size() && std::isxdigit(static_cast<unsigned char>(s[j]))) {
                ++j;
            }
            if (j > i + 1u && j < s.size() && s[j] == '>') {
                const std::string tag = s.substr(i + 1u, j - i - 1u);
                if (!page_tag.empty() && equals_ascii_icase(tag, page_tag)) {
                    if (!out.empty() && out.back() != '\n') {
                        out.push_back('\n');
                    }
                } else if (equals_ascii_icase(tag, "ffff")) {
                    out += "%s";
                }
                i = j;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return trim_ascii(out);
}

std::string normalize_lookup_key(const std::string& s) {
    const std::string stripped = strip_hex_control_tags(s);
    std::string out;
    out.reserve(stripped.size());
    bool prev_space = false;
    for (unsigned char c : stripped) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!out.empty() && !prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
        } else {
            out.push_back(static_cast<char>(std::toupper(c)));
            prev_space = false;
        }
    }
    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

static std::vector<std::string> split_page_segments_internal(const std::string& raw_with_tags, const std::string& page_tag) {
    const std::string marker = "<" + (page_tag.empty() ? std::string("04") : page_tag) + ">";
    std::vector<std::string> pages;
    size_t start = 0u;
    for (size_t i = 0u; i + marker.size() <= raw_with_tags.size(); ++i) {
        if (equals_ascii_icase(raw_with_tags.substr(i, marker.size()), marker)) {
            pages.push_back(raw_with_tags.substr(start, i - start));
            start = i + marker.size();
            i += marker.size() - 1u;
        }
    }
    pages.push_back(raw_with_tags.substr(start));
    while (pages.size() > 1u && trim_ascii(strip_hex_control_tags(pages.back(), page_tag)).empty()) {
        pages.pop_back();
    }
    return pages;
}

size_t count_page_segments(const std::string& raw_with_tags, const std::string& page_tag) {
    return split_page_segments_internal(raw_with_tags, page_tag).size();
}

std::string extract_page_segment(const std::string& raw_with_tags, size_t page_idx, const std::string& page_tag) {
    const auto pages = split_page_segments_internal(raw_with_tags, page_tag);
    return pages[(std::min)(page_idx, pages.size() - 1u)];
}

std::string wrap_text_kinsoku(const std::string& utf8_text, size_t max_cols) {
    if (max_cols < 4u) {
        max_cols = 4u;
    }
    std::string out;
    out.reserve(utf8_text.size() + 8u);
    size_t line_cols = 0u;
    size_t line_start_out = 0u;
    size_t last_space_out = std::string::npos;
    size_t cols_at_space = 0u;
    size_t i = 0u;

    while (i < utf8_text.size()) {
        const size_t cp_begin = i;
        size_t n = 1u;
        const uint32_t cp = next_utf8_cp(utf8_text, i, n);
        if (cp == '\n') {
            out.push_back('\n');
            line_cols = 0u;
            line_start_out = out.size();
            last_space_out = std::string::npos;
            continue;
        }
        if (cp == '\r') {
            continue;
        }
        const size_t w = cp_display_cols(cp);
        if (cp_no_line_end(cp) && line_cols > 0u && (line_cols + w + 2u) > max_cols) {
            out.push_back('\n');
            line_cols = 0u;
            line_start_out = out.size();
            last_space_out = std::string::npos;
        }
        if (line_cols + w > max_cols && !(cp_no_line_start(cp) && line_cols + w <= max_cols + 4u)) {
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
                if (tail_cols + w <= max_cols && line_cols >= cols_at_space + 1u) {
                    out.resize(last_space_out);
                    out.push_back('\n');
                    line_start_out = out.size();
                    out += tail;
                    line_cols = tail_cols;
                } else {
                    out.push_back('\n');
                    line_start_out = out.size();
                    line_cols = 0u;
                }
                last_space_out = std::string::npos;
            } else {
                std::string pulled_opener;
                size_t scan = out.size();
                while (scan > line_start_out) {
                    size_t cstart = scan - 1u;
                    while (cstart > line_start_out && (static_cast<uint8_t>(out[cstart]) & 0xC0u) == 0x80u) {
                        --cstart;
                    }
                    size_t tmp_i = cstart;
                    size_t tmp_n = 0u;
                    const uint32_t tail_cp = next_utf8_cp(out, tmp_i, tmp_n);
                    if (!cp_no_line_end(tail_cp)) break;
                    pulled_opener.insert(0u, out.substr(cstart, scan - cstart));
                    scan = cstart;
                }
                if (scan > line_start_out && !pulled_opener.empty()) {
                    out.resize(scan);
                    out.push_back('\n');
                    line_start_out = out.size();
                    out += pulled_opener;
                    line_cols = display_cols(pulled_opener);
                } else {
                    out.push_back('\n');
                    line_start_out = out.size();
                    line_cols = 0u;
                }
                last_space_out = std::string::npos;
            }
        }
        if (cp == ' ') {
            if (line_cols == 0u) {
                continue;
            }
            last_space_out = out.size();
            cols_at_space = line_cols;
        }
        out.append(utf8_text, cp_begin, n);
        line_cols += w;
    }
    return out;
}

DialogueLayout layout_dialogue_box(
    float base_x,
    float base_y,
    const std::string& utf8_display,
    const ngc::LocalizationOverlayConfig& cfg,
    size_t max_cols
) {
    constexpr float kGlyphPx = 12.0f;
    constexpr float kLinePx  = 32.0f;
    constexpr float kPadPx   = 12.0f;

    DialogueLayout L{};
    L.scale        = (cfg.dialogue_scale > 0.1f) ? cfg.dialogue_scale : 0.74f;
    L.wrapped_text = wrap_text_kinsoku(utf8_display, max_cols);

    size_t longest_cols = 0u;
    size_t lines = 1u;
    size_t cur_begin = 0u;
    for (size_t i = 0u; i <= L.wrapped_text.size(); ++i) {
        if (i == L.wrapped_text.size() || L.wrapped_text[i] == '\n') {
            longest_cols = (std::max)(longest_cols, display_cols(L.wrapped_text.substr(cur_begin, i - cur_begin)));
            cur_begin = i + 1u;
            if (i != L.wrapped_text.size()) {
                ++lines;
            }
        }
    }

    L.lines  = lines;
    L.width  = (static_cast<float>(longest_cols) * kGlyphPx + kPadPx) * L.scale;
    L.height = (static_cast<float>(lines) * kLinePx + kPadPx) * L.scale;

    float x = base_x;
    if (base_x < 200.0f) {
        x = std::clamp(base_x, 40.0f, 120.0f);
    }
    const float right_limit = (cfg.right_limit_43 > 100.0f) ? cfg.right_limit_43 : 572.0f;
    x = (std::min)(x, (std::max)(16.0f, right_limit - L.width));

    float y = base_y;
    if (y < cfg.top_band_end_y) {
        y = (std::min)(y, (std::max)(8.0f, cfg.top_band_end_y - L.height));
    } else if (y >= cfg.bottom_band_min_y) {
        y = (std::min)(y, (std::max)(cfg.bottom_band_min_y, cfg.bottom_band_max_y - L.height));
    }

    L.x = x;
    L.y = y;
    return L;
}

bool rasterize_utf8_text_rgba8(
    const std::string& utf8_text,
    const ComicTextStyle& style,
    RasterizedText& out_bitmap
) {
#ifdef _WIN32
    if (utf8_text.empty()) {
        return false;
    }
    const int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8_text.c_str(), -1, nullptr, 0);
    if (wlen <= 1) {
        return false;
    }
    std::wstring wstr(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8_text.c_str(), -1, wstr.data(), wlen);

    HDC hdc = CreateCompatibleDC(nullptr);
    if (!hdc) {
        return false;
    }

    const int px_h = std::clamp(style.pixel_height, 12, 96);
    const int weight = std::clamp(style.font_weight, 100, 900);
    const wchar_t* face = style.font_family.empty() ? L"Microsoft YaHei" : style.font_family.c_str();
    HFONT hfont = CreateFontW(
        -px_h, 0, 0, 0, weight, style.italic ? TRUE : FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, face
    );
    if (!hfont) {
        DeleteDC(hdc);
        return false;
    }
    HGDIOBJ old_font = SelectObject(hdc, hfont);

    const int outline = std::clamp(style.outline_px, 0, 3);
    const int pad = 4 + outline;
    const int max_w = std::clamp(style.max_width_px, 64, 1024);
    const int max_h = std::clamp(style.max_height_px, 32, 512);

    RECT calc_rc{0, 0, max_w, max_h};
    DrawTextW(hdc, wstr.c_str(), -1, &calc_rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    const int bmp_w = std::clamp(static_cast<int>(calc_rc.right - calc_rc.left) + pad * 2, 16, max_w + pad * 2);
    const int bmp_h = std::clamp(static_cast<int>(calc_rc.bottom - calc_rc.top) + pad * 2, 16, max_h + pad * 2);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = bmp_w;
    bmi.bmiHeader.biHeight      = -bmp_h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hbm = CreateDIBSection(hdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hbm || !bits) {
        if (hbm) DeleteObject(hbm);
        SelectObject(hdc, old_font);
        DeleteObject(hfont);
        DeleteDC(hdc);
        return false;
    }
    HGDIOBJ old_bm = SelectObject(hdc, hbm);

    std::memset(bits, 0, static_cast<size_t>(bmp_w) * static_cast<size_t>(bmp_h) * 4u);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(255, 255, 255));
    RECT draw_rc{pad, pad, bmp_w - pad, bmp_h - pad};
    DrawTextW(hdc, wstr.c_str(), -1, &draw_rc, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);

    const size_t px_count = static_cast<size_t>(bmp_w) * static_cast<size_t>(bmp_h);
    std::vector<uint8_t> glyph_alpha(px_count, 0u);
    const uint8_t* src = static_cast<const uint8_t*>(bits);
    for (size_t i = 0u; i < px_count; ++i) {
        glyph_alpha[i] = (std::max)({src[i * 4u + 0u], src[i * 4u + 1u], src[i * 4u + 2u]});
    }

    SelectObject(hdc, old_bm);
    SelectObject(hdc, old_font);
    DeleteObject(hbm);
    DeleteObject(hfont);
    DeleteDC(hdc);

    out_bitmap.width  = bmp_w;
    out_bitmap.height = bmp_h;
    out_bitmap.rgba8.assign(px_count * 4u, 0u);

    const uint8_t fr = style.bake_fill_color ? static_cast<uint8_t>((style.fill_rgba >> 24u) & 0xFFu) : 255u;
    const uint8_t fg = style.bake_fill_color ? static_cast<uint8_t>((style.fill_rgba >> 16u) & 0xFFu) : 255u;
    const uint8_t fb = style.bake_fill_color ? static_cast<uint8_t>((style.fill_rgba >> 8u) & 0xFFu)  : 255u;
    const uint8_t or_ = static_cast<uint8_t>((style.outline_rgba >> 24u) & 0xFFu);
    const uint8_t og_ = static_cast<uint8_t>((style.outline_rgba >> 16u) & 0xFFu);
    const uint8_t ob_ = static_cast<uint8_t>((style.outline_rgba >> 8u) & 0xFFu);
    const uint8_t oa_scale = static_cast<uint8_t>(style.outline_rgba & 0xFFu);

    if (outline == 0) {
        for (size_t i = 0u; i < px_count; ++i) {
            out_bitmap.rgba8[i * 4u + 0u] = fr;
            out_bitmap.rgba8[i * 4u + 1u] = fg;
            out_bitmap.rgba8[i * 4u + 2u] = fb;
            out_bitmap.rgba8[i * 4u + 3u] = glyph_alpha[i];
        }
        return true;
    }

    for (int y = 0; y < bmp_h; ++y) {
        for (int x = 0; x < bmp_w; ++x) {
            uint8_t max_a = 0u;
            for (int dy = -outline; dy <= outline; ++dy) {
                const int ny = y + dy;
                if (ny < 0 || ny >= bmp_h) continue;
                for (int dx = -outline; dx <= outline; ++dx) {
                    if (dx * dx + dy * dy > outline * outline + 1) continue;
                    const int nx = x + dx;
                    if (nx < 0 || nx >= bmp_w) continue;
                    const uint8_t a = glyph_alpha[static_cast<size_t>(ny) * static_cast<size_t>(bmp_w) + static_cast<size_t>(nx)];
                    if (a > max_a) max_a = a;
                }
            }
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(bmp_w) + static_cast<size_t>(x);
            const uint8_t fa = glyph_alpha[idx];
            const uint8_t oa = static_cast<uint8_t>((static_cast<uint32_t>(max_a) * oa_scale) / 255u);
            const uint8_t out_a = (std::max)(fa, oa);
            if (out_a == 0u) {
                continue;
            }
            const float f_t = static_cast<float>(fa) / 255.0f;
            const uint8_t cr = static_cast<uint8_t>(std::clamp(or_ * (1.0f - f_t) + fr * f_t, 0.0f, 255.0f));
            const uint8_t cg = static_cast<uint8_t>(std::clamp(og_ * (1.0f - f_t) + fg * f_t, 0.0f, 255.0f));
            const uint8_t cb = static_cast<uint8_t>(std::clamp(ob_ * (1.0f - f_t) + fb * f_t, 0.0f, 255.0f));
            out_bitmap.rgba8[idx * 4u + 0u] = cr;
            out_bitmap.rgba8[idx * 4u + 1u] = cg;
            out_bitmap.rgba8[idx * 4u + 2u] = cb;
            out_bitmap.rgba8[idx * 4u + 3u] = out_a;
        }
    }
    return true;
#else
    (void)utf8_text;
    (void)style;
    (void)out_bitmap;
    return false;
#endif
}

void DictionaryStore::clear() {
    locale_ = "zh-CN";
    id_to_entry_.clear();
    exact_to_entry_.clear();
    norm_to_entry_.clear();
}

bool DictionaryStore::load_from_json(const std::string& json_path) {
    std::ifstream ifs(json_path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return load_from_json_string(oss.str());
}

bool DictionaryStore::load_from_json_string(const std::string& content) {
    clear();
    if (content.empty()) {
        return false;
    }

    auto insert_entry = [&](const std::string& key, DictionaryEntry entry) {
        if (entry.text.empty()) return;
        if (key.size() > 2u && key[0] == '0' && (key[1] == 'x' || key[1] == 'X')) {
            char* endp = nullptr;
            const unsigned long id = std::strtoul(key.c_str(), &endp, 16);
            if (endp && *endp == '\0') {
                id_to_entry_[static_cast<uint32_t>(id)] = std::move(entry);
                return;
            }
        }
        exact_to_entry_[key] = entry;
        const std::string stripped = strip_hex_control_tags(key, entry.page_tag);
        if (!stripped.empty() && exact_to_entry_.find(stripped) == exact_to_entry_.end()) {
            exact_to_entry_[stripped] = entry;
        }
        const std::string norm = normalize_lookup_key(key);
        if (!norm.empty()) {
            norm_to_entry_.emplace(norm, std::move(entry));
        }
    };

    auto parse_entries_map = [&](size_t& pos) -> bool {
        if (pos >= content.size() || content[pos] != '{') return false;
        ++pos;
        skip_ws(content, pos);
        if (pos < content.size() && content[pos] == '}') {
            ++pos;
            return true;
        }
        while (pos < content.size()) {
            skip_ws(content, pos);
            std::string key;
            if (!parse_json_string(content, pos, key)) return false;
            skip_ws(content, pos);
            if (pos >= content.size() || content[pos] != ':') return false;
            ++pos;
            skip_ws(content, pos);
            if (pos < content.size() && content[pos] == '"') {
                std::string val;
                if (!parse_json_string(content, pos, val)) return false;
                DictionaryEntry entry{};
                entry.text = std::move(val);
                insert_entry(key, std::move(entry));
            } else if (pos < content.size() && content[pos] == '{') {
                DictionaryEntry entry{};
                if (!parse_entry_object(content, pos, locale_, entry)) return false;
                insert_entry(key, std::move(entry));
            } else {
                if (!skip_json_value(content, pos, 1)) return false;
            }
            skip_ws(content, pos);
            if (pos < content.size() && content[pos] == ',') {
                ++pos;
                continue;
            }
            if (pos < content.size() && content[pos] == '}') {
                ++pos;
                return true;
            }
            return false;
        }
        return false;
    };

    size_t pos = 0u;
    skip_ws(content, pos);
    if (pos >= content.size() || content[pos] != '{') {
        return false;
    }
    ++pos;
    skip_ws(content, pos);
    while (pos < content.size()) {
        skip_ws(content, pos);
        if (pos < content.size() && content[pos] == '}') {
            ++pos;
            break;
        }
        std::string key;
        if (!parse_json_string(content, pos, key)) {
            break;
        }
        skip_ws(content, pos);
        if (pos >= content.size() || content[pos] != ':') {
            break;
        }
        ++pos;
        skip_ws(content, pos);
        if (key == "locale" && pos < content.size() && content[pos] == '"') {
            std::string loc;
            if (!parse_json_string(content, pos, loc)) break;
            if (!loc.empty()) locale_ = std::move(loc);
        } else if (key == "schema_version" || key == "game_id" || key == "font_atlas" ||
                   key == "version" || key == "palette_tokens") {
            if (!skip_json_value(content, pos, 1)) break;
        } else if (key == "entries" && pos < content.size() && content[pos] == '{') {
            if (!parse_entries_map(pos)) break;
        } else if (pos < content.size() && content[pos] == '"') {
            std::string val;
            if (!parse_json_string(content, pos, val)) break;
            DictionaryEntry entry{};
            entry.text = std::move(val);
            insert_entry(key, std::move(entry));
        } else if (pos < content.size() && content[pos] == '{') {
            DictionaryEntry entry{};
            if (!parse_entry_object(content, pos, locale_, entry)) break;
            insert_entry(key, std::move(entry));
        } else {
            if (!skip_json_value(content, pos, 1)) break;
        }
        skip_ws(content, pos);
        if (pos < content.size() && content[pos] == ',') {
            ++pos;
            continue;
        }
        if (pos < content.size() && content[pos] == '}') {
            ++pos;
            break;
        }
    }
    return !empty();
}

bool DictionaryStore::has_id(uint32_t msg_id) const {
    return id_to_entry_.find(msg_id) != id_to_entry_.end();
}

bool DictionaryStore::has_text(const std::string& source_text) const {
    if (source_text.empty()) {
        return false;
    }
    if (exact_to_entry_.find(source_text) != exact_to_entry_.end()) {
        return true;
    }
    const std::string trimmed = trim_ascii(source_text);
    if (exact_to_entry_.find(trimmed) != exact_to_entry_.end()) {
        return true;
    }
    const std::string stripped = strip_hex_control_tags(source_text);
    if (exact_to_entry_.find(stripped) != exact_to_entry_.end()) {
        return true;
    }
    const std::string norm = normalize_lookup_key(source_text);
    return norm_to_entry_.find(norm) != norm_to_entry_.end();
}

DictionaryEntry DictionaryStore::lookup_entry_by_id(uint32_t msg_id) const {
    auto it = id_to_entry_.find(msg_id);
    return (it != id_to_entry_.end()) ? it->second : DictionaryEntry{};
}

DictionaryEntry DictionaryStore::lookup_entry_text(const std::string& source_text) const {
    if (source_text.empty()) {
        return {};
    }
    if (auto it = exact_to_entry_.find(source_text); it != exact_to_entry_.end()) {
        return it->second;
    }
    const std::string trimmed = trim_ascii(source_text);
    if (auto it = exact_to_entry_.find(trimmed); it != exact_to_entry_.end()) {
        return it->second;
    }
    const std::string stripped = strip_hex_control_tags(source_text);
    if (auto it = exact_to_entry_.find(stripped); it != exact_to_entry_.end()) {
        return it->second;
    }
    const std::string norm = normalize_lookup_key(source_text);
    if (auto it = norm_to_entry_.find(norm); it != norm_to_entry_.end()) {
        return it->second;
    }
    DictionaryEntry fallback{};
    fallback.text = source_text;
    return fallback;
}

std::string DictionaryStore::translate_by_id(uint32_t msg_id) const {
    return lookup_entry_by_id(msg_id).text;
}

std::string DictionaryStore::translate_text(const std::string& source_text) const {
    return lookup_entry_text(source_text).text;
}

} // namespace vj::l10n
