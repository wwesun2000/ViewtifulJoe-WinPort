#include "vj_ruby_furigana_stripper.hpp"

#include <algorithm>
#include <cctype>

namespace vj::l10n {

namespace {

std::string to_upper_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

bool parse_color_name(std::string_view name, ComicRunColor& out_color) noexcept {
    const std::string up = to_upper_ascii(name);
    if (up == "RED" || up == "HERORED") {
        out_color = ComicRunColor::HeroRed;
        return true;
    }
    if (up == "GOLD" || up == "VFXGOLD") {
        out_color = ComicRunColor::VfxGold;
        return true;
    }
    if (up == "YELLOW" || up == "ALERTYELLOW") {
        out_color = ComicRunColor::AlertYellow;
        return true;
    }
    if (up == "CYAN" || up == "SYSTEMCYAN") {
        out_color = ComicRunColor::SystemCyan;
        return true;
    }
    if (up == "WHITE" || up == "DIALOGUEWHITE") {
        out_color = ComicRunColor::DialogueWhite;
        return true;
    }
    return false;
}

// Decodes one UTF-8 codepoint starting at pos; returns false on invalid sequence.
bool decode_utf8_cp(std::string_view s, size_t pos, uint32_t& out_cp, size_t& out_len) noexcept {
    if (pos >= s.size()) {
        return false;
    }
    const uint8_t b0 = static_cast<uint8_t>(s[pos]);
    if (b0 < 0x80u) {
        out_cp  = b0;
        out_len = 1u;
        return true;
    }
    if ((b0 & 0xE0u) == 0xC0u) {
        if (pos + 1u >= s.size()) { return false; }
        const uint8_t b1 = static_cast<uint8_t>(s[pos + 1u]);
        if ((b1 & 0xC0u) != 0x80u) { return false; }
        const uint32_t cp = ((static_cast<uint32_t>(b0 & 0x1Fu) << 6u) | static_cast<uint32_t>(b1 & 0x3Fu));
        if (cp < 0x80u) { return false; }
        out_cp  = cp;
        out_len = 2u;
        return true;
    }
    if ((b0 & 0xF0u) == 0xE0u) {
        if (pos + 2u >= s.size()) { return false; }
        const uint8_t b1 = static_cast<uint8_t>(s[pos + 1u]);
        const uint8_t b2 = static_cast<uint8_t>(s[pos + 2u]);
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u) { return false; }
        const uint32_t cp = (static_cast<uint32_t>(b0 & 0x0Fu) << 12u) |
                            (static_cast<uint32_t>(b1 & 0x3Fu) << 6u)  |
                            static_cast<uint32_t>(b2 & 0x3Fu);
        if (cp < 0x800u || (cp >= 0xD800u && cp <= 0xDFFFu)) { return false; }
        out_cp  = cp;
        out_len = 3u;
        return true;
    }
    if ((b0 & 0xF8u) == 0xF0u) {
        if (pos + 3u >= s.size()) { return false; }
        const uint8_t b1 = static_cast<uint8_t>(s[pos + 1u]);
        const uint8_t b2 = static_cast<uint8_t>(s[pos + 2u]);
        const uint8_t b3 = static_cast<uint8_t>(s[pos + 3u]);
        if ((b1 & 0xC0u) != 0x80u || (b2 & 0xC0u) != 0x80u || (b3 & 0xC0u) != 0x80u) { return false; }
        const uint32_t cp = (static_cast<uint32_t>(b0 & 0x07u) << 18u) |
                            (static_cast<uint32_t>(b1 & 0x3Fu) << 12u) |
                            (static_cast<uint32_t>(b2 & 0x3Fu) << 6u)  |
                            static_cast<uint32_t>(b3 & 0x3Fu);
        if (cp < 0x10000u || cp > 0x10FFFFu) { return false; }
        out_cp  = cp;
        out_len = 4u;
        return true;
    }
    return false;
}

void append_utf8_cp(std::string& out, uint32_t cp) {
    if (cp < 0x80u) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800u) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp < 0x10000u) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

void strip_ruby_only_into(std::string_view input, bool strip_aozora, bool strip_xml_ruby, std::string& out) {
    const std::string_view kFullPipe  = "\xEF\xBD\x9C"; // U+FF5C ｜
    const std::string_view kOpenBook  = "\xE3\x80\x8A"; // U+300A 《
    const std::string_view kCloseBook = "\xE3\x80\x8B"; // U+300B 》

    size_t i = 0u;
    while (i < input.size()) {
        // 1. Aozora ruby: ｜base《rt》 or base《rt》
        if (strip_aozora && input.substr(i).rfind(kFullPipe, 0u) == 0u) {
            i += kFullPipe.size();
            continue;
        }
        if (strip_aozora && input.substr(i).rfind(kOpenBook, 0u) == 0u) {
            const size_t close = input.find(kCloseBook, i + kOpenBook.size());
            if (close != std::string_view::npos) {
                i = close + kCloseBook.size();
                continue;
            }
        }
        // 2. Curly-brace ruby: {base|rt}
        if (strip_aozora && input[i] == '{') {
            const size_t bar   = input.find('|', i + 1u);
            const size_t close = input.find('}', i + 1u);
            if (bar != std::string_view::npos && close != std::string_view::npos && bar < close) {
                out.append(input.substr(i + 1u, bar - (i + 1u)));
                i = close + 1u;
                continue;
            }
        }
        // 3. XML-like ruby: <RUBY=base|rt>
        if (strip_xml_ruby && input[i] == '<') {
            const size_t gt = input.find('>', i + 1u);
            if (gt != std::string_view::npos) {
                const std::string_view tag = input.substr(i + 1u, gt - (i + 1u));
                const std::string up       = to_upper_ascii(tag);
                if (up.rfind("RUBY=", 0u) == 0u) {
                    const std::string_view payload = tag.substr(5u);
                    const size_t bar               = payload.find('|');
                    if (bar != std::string_view::npos) {
                        out.append(payload.substr(0u, bar));
                    } else {
                        out.append(payload);
                    }
                    i = gt + 1u;
                    continue;
                }
            }
        }
        out.push_back(input[i++]);
    }
}

} // namespace

bool is_valid_utf8(std::string_view bytes) noexcept {
    size_t pos = 0u;
    while (pos < bytes.size()) {
        uint32_t cp = 0u;
        size_t len  = 0u;
        if (!decode_utf8_cp(bytes, pos, cp, len)) {
            return false;
        }
        pos += len;
    }
    return true;
}

std::string sanitize_mixed_encoding_to_utf8(std::string_view raw_bytes) {
    std::string out;
    out.reserve(raw_bytes.size());
    size_t pos = 0u;
    while (pos < raw_bytes.size()) {
        uint32_t cp = 0u;
        size_t len  = 0u;
        if (decode_utf8_cp(raw_bytes, pos, cp, len)) {
            out.append(raw_bytes.substr(pos, len));
            pos += len;
        } else {
            // Skip Shift-JIS 2-byte lead+trail pair if present, else 1 invalid byte -> emit U+FFFD
            const uint8_t b0 = static_cast<uint8_t>(raw_bytes[pos]);
            const bool sjis_lead = ((b0 >= 0x81u && b0 <= 0x9Fu) || (b0 >= 0xE0u && b0 <= 0xFCu));
            if (sjis_lead && pos + 1u < raw_bytes.size()) {
                const uint8_t b1 = static_cast<uint8_t>(raw_bytes[pos + 1u]);
                if ((b1 >= 0x40u && b1 <= 0x7Eu) || (b1 >= 0x80u && b1 <= 0xFCu)) {
                    pos += 2u;
                } else {
                    pos += 1u;
                }
            } else {
                pos += 1u;
            }
            append_utf8_cp(out, 0xFFFDu);
        }
    }
    return out;
}

std::string strip_ruby_and_style_tags(std::string_view input, RubyStripOptions opts) {
    const std::string safe = is_valid_utf8(input) ? std::string(input) : sanitize_mixed_encoding_to_utf8(input);
    std::string no_ruby;
    no_ruby.reserve(safe.size());
    strip_ruby_only_into(safe, opts.strip_aozora_ruby, opts.strip_xml_ruby_tags, no_ruby);

    if (!opts.strip_xml_ruby_tags) {
        return no_ruby;
    }

    std::string out;
    out.reserve(no_ruby.size());
    size_t i = 0u;
    while (i < no_ruby.size()) {
        if (no_ruby[i] == '<') {
            const size_t gt = no_ruby.find('>', i + 1u);
            if (gt != std::string_view::npos) {
                const std::string_view tag = std::string_view(no_ruby).substr(i + 1u, gt - (i + 1u));
                const std::string up       = to_upper_ascii(tag);
                if (up == "04") {
                    if (opts.preserve_page_tags) {
                        out.append("<04>");
                    }
                    i = gt + 1u;
                    continue;
                }
                if (up.rfind("COLOR=", 0u) == 0u || up == "/COLOR" || up == "RT" || up == "/RT" || up == "RUBY" || up == "/RUBY") {
                    i = gt + 1u;
                    continue;
                }
            }
        }
        if (no_ruby[i] == '[') {
            const size_t rb = no_ruby.find(']', i + 1u);
            if (rb != std::string_view::npos) {
                const std::string up = to_upper_ascii(std::string_view(no_ruby).substr(i + 1u, rb - (i + 1u)));
                if (up == "VFX" || up == "/VFX") {
                    i = rb + 1u;
                    continue;
                }
            }
        }
        out.push_back(no_ruby[i++]);
    }
    return out;
}

std::string normalize_for_dict_lookup(std::string_view input) {
    const std::string stripped = strip_ruby_and_style_tags(input, RubyStripOptions{ false, true, true });
    std::string out;
    out.reserve(stripped.size());

    bool prev_space = true; // trims leading whitespace
    size_t pos      = 0u;
    while (pos < stripped.size()) {
        uint32_t cp = 0u;
        size_t len  = 0u;
        if (!decode_utf8_cp(stripped, pos, cp, len)) {
            ++pos;
            continue;
        }
        pos += len;

        // Collapse ASCII whitespace & U+3000 ideographic space
        if (cp == ' ' || cp == '\t' || cp == '\r' || cp == '\n' || cp == 0x3000u) {
            if (!prev_space) {
                out.push_back(' ');
                prev_space = true;
            }
            continue;
        }

        // Fold fullwidth ASCII variants (U+FF01..U+FF5E -> 0x21..0x7E) for canonical dictionary key lookup
        if (cp >= 0xFF01u && cp <= 0xFF5Eu) {
            cp = cp - 0xFF01u + 0x21u;
        }

        append_utf8_cp(out, cp);
        prev_space = false;
    }

    if (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

std::vector<ComicColorRun> split_comic_color_runs(
    std::string_view input,
    ComicRunColor default_color
) {
    const std::string safe = is_valid_utf8(input) ? std::string(input) : sanitize_mixed_encoding_to_utf8(input);
    std::string cleaned;
    cleaned.reserve(safe.size());
    strip_ruby_only_into(safe, true, true, cleaned);

    struct StyleState {
        ComicRunColor color           = ComicRunColor::DialogueWhite;
        bool          is_vfx_gradient = false;
    };

    std::vector<StyleState>    stack = { StyleState{ default_color, false } };
    std::vector<ComicColorRun> runs;
    std::string                current_text;

    auto flush_run = [&]() {
        if (current_text.empty()) {
            return;
        }
        const auto& top = stack.back();
        if (!runs.empty() && runs.back().color == top.color && runs.back().is_vfx_gradient == top.is_vfx_gradient) {
            runs.back().text += current_text;
        } else {
            runs.push_back(ComicColorRun{ current_text, top.color, top.is_vfx_gradient });
        }
        current_text.clear();
    };

    size_t i = 0u;
    while (i < cleaned.size()) {
        if (cleaned[i] == '<') {
            const size_t gt = cleaned.find('>', i + 1u);
            if (gt != std::string_view::npos) {
                const std::string_view tag = std::string_view(cleaned).substr(i + 1u, gt - (i + 1u));
                const std::string up       = to_upper_ascii(tag);
                if (up.rfind("COLOR=", 0u) == 0u) {
                    ComicRunColor c = default_color;
                    if (parse_color_name(tag.substr(6u), c)) {
                        flush_run();
                        stack.push_back(StyleState{ c, stack.back().is_vfx_gradient });
                        i = gt + 1u;
                        continue;
                    }
                } else if (up == "/COLOR") {
                    flush_run();
                    if (stack.size() > 1u) {
                        stack.pop_back();
                    }
                    i = gt + 1u;
                    continue;
                }
            }
        }
        if (cleaned[i] == '[') {
            const size_t rb = cleaned.find(']', i + 1u);
            if (rb != std::string_view::npos) {
                const std::string up = to_upper_ascii(std::string_view(cleaned).substr(i + 1u, rb - (i + 1u)));
                if (up == "VFX") {
                    flush_run();
                    stack.push_back(StyleState{ ComicRunColor::VfxGold, true });
                    i = rb + 1u;
                    continue;
                }
                if (up == "/VFX") {
                    flush_run();
                    if (stack.size() > 1u) {
                        stack.pop_back();
                    }
                    i = rb + 1u;
                    continue;
                }
            }
        }
        current_text.push_back(cleaned[i++]);
    }

    flush_run();
    return runs;
}

} // namespace vj::l10n
