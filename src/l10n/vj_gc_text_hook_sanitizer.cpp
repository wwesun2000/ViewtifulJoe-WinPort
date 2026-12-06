#include "vj_gc_text_hook_sanitizer.hpp"

#include <cctype>
#include <cstdio>

namespace vj::l10n {

namespace {

void append_utf8_cp(uint32_t cp, std::string& out) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | ((cp >> 6u) & 0x1Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | ((cp >> 12u) & 0x0Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else {
        out.push_back(static_cast<char>(0xF0u | ((cp >> 18u) & 0x07u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool parse_hex_pair(std::string_view sv, uint8_t& out_val) noexcept {
    if (sv.size() != 2u) {
        return false;
    }
    auto nibble = [](char c) noexcept -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        return -1;
    };
    const int hi = nibble(sv[0]);
    const int lo = nibble(sv[1]);
    if (hi < 0 || lo < 0) {
        return false;
    }
    out_val = static_cast<uint8_t>((hi << 4) | lo);
    return true;
}

} // namespace

GcHookColorToken VjGcTextHookSanitizer::map_color_param(uint8_t param) noexcept {
    switch (param) {
    case 1u:
        return GcHookColorToken::HeroRed;
    case 2u:
        return GcHookColorToken::VfxGold;
    case 3u:
        return GcHookColorToken::SystemCyan;
    case 4u:
        return GcHookColorToken::AlertYellow;
    default:
        return GcHookColorToken::DefaultWhite;
    }
}

uint64_t VjGcTextHookSanitizer::compute_stable_lookup_hash(std::string_view plain_text) noexcept {
    uint64_t h = 14695981039346656037ull;
    bool prev_space = true;
    for (unsigned char c : plain_text) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!prev_space) {
                h ^= static_cast<uint64_t>(' ');
                h *= 1099511628211ull;
                prev_space = true;
            }
            continue;
        }
        prev_space = false;
        h ^= static_cast<uint64_t>(c);
        h *= 1099511628211ull;
    }
    return h;
}

std::string VjGcTextHookSanitizer::format_hex_byte(uint8_t b) {
    char buf[8]{};
    std::snprintf(buf, sizeof(buf), "%02X", static_cast<unsigned>(b));
    return std::string(buf);
}

void VjGcTextHookSanitizer::append_sjis_pair_token(uint8_t lead,
                                                   uint8_t trail,
                                                   std::string& out_markup,
                                                   std::string& out_plain) {
    // Common full-width space (0x81 0x40) -> UTF-8 U+3000
    if (lead == 0x81u && trail == 0x40u) {
        append_utf8_cp(0x3000u, out_markup);
        append_utf8_cp(0x3000u, out_plain);
        return;
    }
    // Common Shift-JIS punctuation: 、(0x81 0x41), 。(0x81 0x42), ！(0x81 0x49), ？(0x81 0x48)
    if (lead == 0x81u && trail == 0x41u) {
        append_utf8_cp(0x3001u, out_markup);
        append_utf8_cp(0x3001u, out_plain);
        return;
    }
    if (lead == 0x81u && trail == 0x42u) {
        append_utf8_cp(0x3002u, out_markup);
        append_utf8_cp(0x3002u, out_plain);
        return;
    }
    if (lead == 0x81u && trail == 0x48u) {
        append_utf8_cp(0xFF1Fu, out_markup);
        append_utf8_cp(0xFF1Fu, out_plain);
        return;
    }
    if (lead == 0x81u && trail == 0x49u) {
        append_utf8_cp(0xFF01u, out_markup);
        append_utf8_cp(0xFF01u, out_plain);
        return;
    }
    // Hiragana block 0x82 0x9F..0xF1 -> U+3041..U+3093
    if (lead == 0x82u && trail >= 0x9Fu && trail <= 0xF1u) {
        const uint32_t cp = 0x3041u + static_cast<uint32_t>(trail - 0x9Fu);
        append_utf8_cp(cp, out_markup);
        append_utf8_cp(cp, out_plain);
        return;
    }
    // Katakana block 0x83 0x40..0x96 (skip 0x7F) -> U+30A1..U+30F6
    if (lead == 0x83u && trail >= 0x40u && trail <= 0x96u && trail != 0x7Fu) {
        const uint32_t offset = (trail < 0x7Fu)
                                    ? static_cast<uint32_t>(trail - 0x40u)
                                    : static_cast<uint32_t>(trail - 0x41u);
        const uint32_t cp = 0x30A1u + offset;
        append_utf8_cp(cp, out_markup);
        append_utf8_cp(cp, out_plain);
        return;
    }
    // Deterministic lossless hex-pair representation for Kanji / extended Shift-JIS glyphs
    char buf[16]{};
    std::snprintf(buf, sizeof(buf), "[SJ:%02X%02X]", static_cast<unsigned>(lead), static_cast<unsigned>(trail));
    out_markup.append(buf);
    out_plain.append(buf);
}

void VjGcTextHookSanitizer::append_halfwidth_kana_utf8(uint8_t b,
                                                       std::string& out_markup,
                                                       std::string& out_plain) {
    // JIS X 0201 half-width Katakana 0xA1..0xDF maps linearly to U+FF61..U+FF9F
    const uint32_t cp = 0xFF61u + static_cast<uint32_t>(b - 0xA1u);
    append_utf8_cp(cp, out_markup);
    append_utf8_cp(cp, out_plain);
}

void VjGcTextHookSanitizer::finalize_page(GcHookSanitizedPage& page) {
    page.page_hash = compute_stable_lookup_hash(page.plain_text);
}

GcHookSanitizeResult VjGcTextHookSanitizer::sanitize_raw_bytes(std::span<const uint8_t> raw_bytes) const {
    GcHookSanitizeResult result{};
    GcHookSanitizedPage  cur_page{};
    cur_page.page_index    = 0u;
    GcHookColorToken active_color = GcHookColorToken::DefaultWhite;
    cur_page.initial_color = active_color;

    std::size_t i = 0u;
    while (i < raw_bytes.size()) {
        const uint8_t b = raw_bytes[i];

        if (b == 0x00u) {
            result.terminated_by_null = true;
            break;
        }

        // Shift-JIS double-byte sequence (MUST be checked before control bytes!)
        if (is_sjis_lead(b)) {
            if (i + 1u >= raw_bytes.size()) {
                // Truncated trailing lead byte: record resilience metric, do not crash or misread
                ++result.truncated_lead_byte_count;
                cur_page.raw_bytes.push_back(b);
                break;
            }
            const uint8_t trail = raw_bytes[i + 1u];
            if (is_sjis_trail(trail)) {
                cur_page.raw_bytes.push_back(b);
                cur_page.raw_bytes.push_back(trail);
                append_sjis_pair_token(b, trail, cur_page.normalized_markup, cur_page.plain_text);
                ++result.double_byte_sjis_count;
                i += 2u;
                continue;
            }
            // Invalid trail byte: treat lead byte as malformed/truncated
            ++result.truncated_lead_byte_count;
            cur_page.raw_bytes.push_back(b);
            ++i;
            continue;
        }

        // Half-width Katakana 0xA1..0xDF
        if (is_sjis_halfwidth_kana(b)) {
            cur_page.raw_bytes.push_back(b);
            append_halfwidth_kana_utf8(b, cur_page.normalized_markup, cur_page.plain_text);
            ++result.halfwidth_kana_count;
            ++i;
            continue;
        }

        // GameCube inline control codes 0x01..0x0F
        if (b >= 0x01u && b <= 0x0Fu) {
            if (b == 0x04u) {
                // <04> Page split
                GcHookControlEvent ev{};
                ev.kind         = GcHookControlKind::PageSplit;
                ev.raw_opcode   = 0x04u;
                ev.page_index   = cur_page.page_index;
                ev.token_offset = cur_page.normalized_markup.size();
                cur_page.events.push_back(ev);
                ++result.control_event_count;

                finalize_page(cur_page);
                result.pages.push_back(std::move(cur_page));

                cur_page = GcHookSanitizedPage{};
                cur_page.page_index    = result.pages.size();
                cur_page.initial_color = active_color;
                ++i;
                continue;
            }

            if (b == 0x0Au) {
                cur_page.raw_bytes.push_back(b);
                cur_page.normalized_markup.push_back('\n');
                cur_page.plain_text.push_back('\n');
                GcHookControlEvent ev{};
                ev.kind         = GcHookControlKind::LineBreak;
                ev.raw_opcode   = 0x0Au;
                ev.page_index   = cur_page.page_index;
                ev.token_offset = cur_page.normalized_markup.size();
                cur_page.events.push_back(ev);
                ++result.control_event_count;
                ++i;
                continue;
            }

            cur_page.raw_bytes.push_back(b);
            GcHookControlEvent ev{};
            ev.raw_opcode   = b;
            ev.page_index   = cur_page.page_index;
            ev.token_offset = cur_page.normalized_markup.size();

            if (b == 0x01u) {
                ev.kind = GcHookControlKind::Wait;
                cur_page.has_wait = true;
                cur_page.normalized_markup.append("<01>");
                ++i;
            } else if (b == 0x02u) {
                ev.kind = GcHookControlKind::Color;
                if (i + 1u < raw_bytes.size() && raw_bytes[i + 1u] != 0x00u) {
                    ev.param_byte = raw_bytes[i + 1u];
                    cur_page.raw_bytes.push_back(ev.param_byte);
                    i += 2u;
                } else {
                    ++i;
                }
                active_color = map_color_param(ev.param_byte);
                cur_page.normalized_markup.append("<02:");
                cur_page.normalized_markup.append(format_hex_byte(ev.param_byte));
                cur_page.normalized_markup.push_back('>');
            } else if (b == 0x03u) {
                ev.kind = GcHookControlKind::Shake;
                cur_page.has_shake = true;
                cur_page.normalized_markup.append("<03>");
                ++i;
            } else if (b == 0x07u) {
                ev.kind = GcHookControlKind::Icon;
                if (i + 1u < raw_bytes.size() && raw_bytes[i + 1u] != 0x00u) {
                    ev.param_byte = raw_bytes[i + 1u];
                    cur_page.raw_bytes.push_back(ev.param_byte);
                    i += 2u;
                } else {
                    ++i;
                }
                cur_page.normalized_markup.append("<07:");
                cur_page.normalized_markup.append(format_hex_byte(ev.param_byte));
                cur_page.normalized_markup.push_back('>');
            } else {
                ev.kind = GcHookControlKind::OtherCtrl;
                cur_page.normalized_markup.push_back('<');
                cur_page.normalized_markup.append(format_hex_byte(b));
                cur_page.normalized_markup.push_back('>');
                ++i;
            }

            cur_page.events.push_back(ev);
            ++result.control_event_count;
            continue;
        }

        // Standard printable ASCII (0x20..0x7E)
        if (b >= 0x20u && b <= 0x7Eu) {
            cur_page.raw_bytes.push_back(b);
            cur_page.normalized_markup.push_back(static_cast<char>(b));
            cur_page.plain_text.push_back(static_cast<char>(b));
            ++i;
            continue;
        }

        // Ignore other non-printable bytes cleanly
        ++i;
    }

    finalize_page(cur_page);
    result.pages.push_back(std::move(cur_page));

    // Assemble full normalized markup and plain text
    for (std::size_t p = 0u; p < result.pages.size(); ++p) {
        if (p > 0u) {
            result.full_normalized_markup.append("<04>");
            result.full_plain_text.push_back('\n');
        }
        result.full_normalized_markup.append(result.pages[p].normalized_markup);
        result.full_plain_text.append(result.pages[p].plain_text);
    }
    result.stable_lookup_hash = compute_stable_lookup_hash(result.full_plain_text);
    return result;
}

GcHookSanitizeResult VjGcTextHookSanitizer::sanitize_tagged_text(std::string_view tagged_text) const {
    GcHookSanitizeResult result{};
    GcHookSanitizedPage  cur_page{};
    cur_page.page_index    = 0u;
    GcHookColorToken active_color = GcHookColorToken::DefaultWhite;
    cur_page.initial_color = active_color;

    std::size_t i = 0u;
    while (i < tagged_text.size()) {
        if (tagged_text[i] == '<') {
            const std::size_t close_pos = tagged_text.find('>', i + 1u);
            if (close_pos != std::string_view::npos && (close_pos - i) >= 3u && (close_pos - i) <= 7u) {
                const std::string_view inner = tagged_text.substr(i + 1u, close_pos - i - 1u);
                uint8_t opcode = 0u;
                uint8_t param  = 0u;
                bool matched   = false;
                bool has_param = false;

                if (inner.size() == 2u && parse_hex_pair(inner, opcode) && opcode >= 0x01u && opcode <= 0x0Fu) {
                    matched = true;
                } else if (inner.size() == 5u && inner[2] == ':' &&
                           parse_hex_pair(inner.substr(0u, 2u), opcode) &&
                           parse_hex_pair(inner.substr(3u, 2u), param) &&
                           opcode >= 0x01u && opcode <= 0x0Fu) {
                    matched   = true;
                    has_param = true;
                }

                if (matched) {
                    if (opcode == 0x04u) {
                        GcHookControlEvent ev{};
                        ev.kind         = GcHookControlKind::PageSplit;
                        ev.raw_opcode   = 0x04u;
                        ev.page_index   = cur_page.page_index;
                        ev.token_offset = cur_page.normalized_markup.size();
                        cur_page.events.push_back(ev);
                        ++result.control_event_count;

                        finalize_page(cur_page);
                        result.pages.push_back(std::move(cur_page));

                        cur_page = GcHookSanitizedPage{};
                        cur_page.page_index    = result.pages.size();
                        cur_page.initial_color = active_color;
                        i = close_pos + 1u;
                        continue;
                    }

                    GcHookControlEvent ev{};
                    ev.raw_opcode   = opcode;
                    ev.param_byte   = param;
                    ev.page_index   = cur_page.page_index;
                    ev.token_offset = cur_page.normalized_markup.size();

                    if (opcode == 0x01u) {
                        ev.kind = GcHookControlKind::Wait;
                        cur_page.has_wait = true;
                    } else if (opcode == 0x02u) {
                        ev.kind = GcHookControlKind::Color;
                        active_color = map_color_param(param);
                    } else if (opcode == 0x03u) {
                        ev.kind = GcHookControlKind::Shake;
                        cur_page.has_shake = true;
                    } else if (opcode == 0x07u) {
                        ev.kind = GcHookControlKind::Icon;
                    } else {
                        ev.kind = GcHookControlKind::OtherCtrl;
                    }

                    cur_page.normalized_markup.push_back('<');
                    cur_page.normalized_markup.append(format_hex_byte(opcode));
                    if (has_param) {
                        cur_page.normalized_markup.push_back(':');
                        cur_page.normalized_markup.append(format_hex_byte(param));
                    }
                    cur_page.normalized_markup.push_back('>');
                    cur_page.events.push_back(ev);
                    ++result.control_event_count;
                    i = close_pos + 1u;
                    continue;
                }
            }
        }

        const char ch = tagged_text[i];
        cur_page.normalized_markup.push_back(ch);
        cur_page.plain_text.push_back(ch);
        ++i;
    }

    finalize_page(cur_page);
    result.pages.push_back(std::move(cur_page));

    for (std::size_t p = 0u; p < result.pages.size(); ++p) {
        if (p > 0u) {
            result.full_normalized_markup.append("<04>");
            result.full_plain_text.push_back('\n');
        }
        result.full_normalized_markup.append(result.pages[p].normalized_markup);
        result.full_plain_text.append(result.pages[p].plain_text);
    }
    result.stable_lookup_hash = compute_stable_lookup_hash(result.full_plain_text);
    return result;
}

} // namespace vj::l10n
