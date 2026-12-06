#include "vj_credits_roll_localizer.hpp"

#include <algorithm>
#include <cctype>

namespace vj::l10n {

namespace {

std::string to_upper_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        const unsigned char c = static_cast<unsigned char>(ch);
        out.push_back(static_cast<char>(std::toupper(c)));
    }
    return out;
}

uint32_t decode_utf8(std::string_view s, std::size_t& idx) noexcept {
    if (idx >= s.size()) {
        return 0u;
    }
    const unsigned char b0 = static_cast<unsigned char>(s[idx]);
    if (b0 < 0x80u) {
        idx += 1u;
        return static_cast<uint32_t>(b0);
    }
    if ((b0 & 0xE0u) == 0xC0u && idx + 1u < s.size()) {
        const unsigned char b1 = static_cast<unsigned char>(s[idx + 1u]);
        if ((b1 & 0xC0u) == 0x80u) {
            idx += 2u;
            return ((static_cast<uint32_t>(b0 & 0x1Fu)) << 6u) | static_cast<uint32_t>(b1 & 0x3Fu);
        }
    }
    if ((b0 & 0xF0u) == 0xE0u && idx + 2u < s.size()) {
        const unsigned char b1 = static_cast<unsigned char>(s[idx + 1u]);
        const unsigned char b2 = static_cast<unsigned char>(s[idx + 2u]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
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
            idx += 4u;
            return ((static_cast<uint32_t>(b0 & 0x07u)) << 18u) |
                   ((static_cast<uint32_t>(b1 & 0x3Fu)) << 12u) |
                   ((static_cast<uint32_t>(b2 & 0x3Fu)) << 6u) |
                   static_cast<uint32_t>(b3 & 0x3Fu);
        }
    }
    idx += 1u;
    return static_cast<uint32_t>(b0);
}

} // namespace

VjCreditsRollLocalizer::VjCreditsRollLocalizer() {
    seed_defaults();
}

void VjCreditsRollLocalizer::seed_defaults() {
    auto add = [&](const char* key, const char* zh, const char* en, const char* ja) {
        table_[normalize_key(key)] = LocaleTriple{zh, en, ja};
    };

    // Section headers
    add("STAFF",                     "制作人员表",           "STAFF",                     "スタッフ");
    add("CAST",                      "配音演员",             "CAST",                      "キャスト");
    add("DIRECTION",                 "导演与策划",           "DIRECTION",                 "ディレクション");
    add("PROGRAMMING",               "程序开发",             "PROGRAMMING",               "プログラミング");
    add("ART_AND_DESIGN",            "美术与设计",           "ART & DESIGN",              "アート＆デザイン");
    add("SOUND",                     "音效与配乐",           "SOUND",                     "サウンド");
    add("QUALITY_ASSURANCE",         "品质保证",             "QUALITY ASSURANCE",         "品質保証");
    add("LOCALIZATION",              "本地化团队",           "LOCALIZATION",              "ローカライズ");
    add("SPECIAL_THANKS",            "特别鸣谢",             "SPECIAL THANKS",            "スペシャルサンクス");
    add("PRESENTED_BY",              "联合呈现",             "PRESENTED BY",              "制作・著作");
    add("THE_END",                   "剧终",                 "THE END",                   "おわり");

    // Role titles
    add("DIRECTOR",                  "导演",                 "DIRECTOR",                  "ディレクター");
    add("PRODUCER",                  "制作人",               "PRODUCER",                  "プロデューサー");
    add("EXECUTIVE_PRODUCER",        "执行制作人",           "EXECUTIVE PRODUCER",        "エグゼクティブプロデューサー");
    add("LEAD_PROGRAMMER",           "主程序",               "LEAD PROGRAMMER",           "リードプログラマー");
    add("PROGRAMMER",                "程序员",               "PROGRAMMER",                "プログラマー");
    add("CHARACTER_DESIGN",          "角色设计",             "CHARACTER DESIGN",          "キャラクターデザイン");
    add("ART_DIRECTOR",              "美术总监",             "ART DIRECTOR",              "アートディレクター");
    add("UI_DESIGN",                 "界面设计",             "UI DESIGN",                 "UIデザイン");
    add("SOUND_DIRECTOR",            "音效总监",             "SOUND DIRECTOR",            "サウンドディレクター");
    add("MUSIC_COMPOSER",            "作曲",                 "MUSIC COMPOSER",            "音楽");
    add("VOICE_ACTOR",               "配音",                 "VOICE CAST",                "声優");
    add("QA_LEAD",                   "测试主管",             "QA LEAD",                   "QAリーダー");

    // Capcom / Clover acknowledgements
    add("ACK_CAPCOM_STUDIO4",
        "致谢 Capcom 第四开发部全体开发人员",
        "With gratitude to Capcom Production Studio 4",
        "カプコン第四開発部スタッフ一同に感謝を込めて");
    add("ACK_CLOVER_SPIRIT",
        "向 Clover Studio 经典电影动作美学致敬",
        "In tribute to the classic cinema-action craft of Clover Studio",
        "クローバースタジオのシネマアクション精神に敬意を表して");
    add("ACK_PLAYERS",
        "感谢每一位热爱电影英雄的观众与玩家！",
        "Thank you for playing and watching!",
        "プレイしてくださったすべての皆様へ！");
}

CreditsLocale VjCreditsRollLocalizer::parse_locale(std::string_view tag) noexcept {
    std::string up = to_upper_ascii(tag);
    if (up.find("JA") == 0u || up.find("JP") != std::string::npos) {
        return CreditsLocale::JaJp;
    }
    if (up.find("EN") == 0u) {
        return CreditsLocale::EnUs;
    }
    return CreditsLocale::ZhCn;
}

bool VjCreditsRollLocalizer::is_trademark_protected(std::string_view text) noexcept {
    if (text.empty()) {
        return false;
    }
    // Check UTF-8 copyright/trademark/registered symbols
    if (text.find("\xC2\xA9") != std::string_view::npos ||       // ©
        text.find("\xC2\xAE") != std::string_view::npos ||       // ®
        text.find("\xE2\x84\xA2") != std::string_view::npos) {   // ™
        return true;
    }
    const std::string up = to_upper_ascii(text);
    if (up.find("(C)") != std::string::npos ||
        up.find("(TM)") != std::string::npos ||
        up.find("(R)") != std::string::npos ||
        up.find("ALL RIGHTS RESERVED") != std::string::npos ||
        up.find("CAPCOM CO., LTD") != std::string::npos ||
        up.find("TRADEMARK") != std::string::npos) {
        return true;
    }
    return false;
}

std::size_t VjCreditsRollLocalizer::measure_display_cols(std::string_view utf8_text) noexcept {
    std::size_t cols = 0u;
    std::size_t idx = 0u;
    while (idx < utf8_text.size()) {
        const uint32_t cp = decode_utf8(utf8_text, idx);
        if (cp == 0u || cp == '\r' || cp == '\n') {
            continue;
        }
        if (cp < 0x80u) {
            cols += 1u;
        } else if ((cp >= 0x2E80u && cp <= 0x9FFFu) ||
                   (cp >= 0xAC00u && cp <= 0xD7AFu) ||
                   (cp >= 0xF900u && cp <= 0xFAFFu) ||
                   (cp >= 0xFE10u && cp <= 0xFE6Fu) ||
                   (cp >= 0xFF01u && cp <= 0xFF60u) ||
                   (cp >= 0xFFE0u && cp <= 0xFFE6u) ||
                   (cp >= 0x20000u && cp <= 0x2FA1Fu)) {
            cols += 2u;
        } else {
            cols += 1u;
        }
    }
    return cols;
}

std::string VjCreditsRollLocalizer::normalize_key(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    bool prev_sep = false;
    for (char ch : raw) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (std::isalnum(c)) {
            out.push_back(static_cast<char>(std::toupper(c)));
            prev_sep = false;
        } else if (c == ' ' || c == '_' || c == '-' || c == '&') {
            if (!out.empty() && !prev_sep) {
                out.push_back('_');
                prev_sep = true;
            }
        }
    }
    if (!out.empty() && out.back() == '_') {
        out.pop_back();
    }
    return out;
}

float VjCreditsRollLocalizer::height_for_kind(CreditsEntryKind kind, const CreditsRollConfig& cfg) noexcept {
    switch (kind) {
        case CreditsEntryKind::SectionHeader:   return std::max<float>(12.0f, cfg.section_height_px);
        case CreditsEntryKind::RoleTitle:       return std::max<float>(12.0f, cfg.role_height_px);
        case CreditsEntryKind::StaffName:       return std::max<float>(12.0f, cfg.staff_height_px);
        case CreditsEntryKind::Acknowledgement: return std::max<float>(12.0f, cfg.ack_height_px);
        case CreditsEntryKind::TrademarkNotice: return std::max<float>(12.0f, cfg.trademark_height_px);
        case CreditsEntryKind::BlankSpacer:     return std::max<float>(4.0f, cfg.spacer_height_px);
    }
    return 24.0f;
}

const std::string* VjCreditsRollLocalizer::lookup_translation(const std::string& norm_key,
                                                              CreditsLocale locale) const noexcept {
    const auto it = table_.find(norm_key);
    if (it == table_.end()) {
        return nullptr;
    }
    switch (locale) {
        case CreditsLocale::ZhCn: return it->second.zh_cn.empty() ? nullptr : &it->second.zh_cn;
        case CreditsLocale::EnUs: return it->second.en_us.empty() ? nullptr : &it->second.en_us;
        case CreditsLocale::JaJp: return it->second.ja_jp.empty() ? nullptr : &it->second.ja_jp;
    }
    return nullptr;
}

void VjCreditsRollLocalizer::register_translation(std::string_view canonical_key,
                                                  CreditsLocale locale,
                                                  std::string localized_utf8) {
    const std::string norm = normalize_key(canonical_key);
    if (norm.empty()) {
        return;
    }
    LocaleTriple& entry = table_[norm];
    switch (locale) {
        case CreditsLocale::ZhCn: entry.zh_cn = std::move(localized_utf8); break;
        case CreditsLocale::EnUs: entry.en_us = std::move(localized_utf8); break;
        case CreditsLocale::JaJp: entry.ja_jp = std::move(localized_utf8); break;
    }
}

CreditsLocalizedLine VjCreditsRollLocalizer::localize_line(const CreditsRawLine& raw,
                                                           const CreditsRollConfig& cfg) const {
    CreditsLocalizedLine out{};
    out.kind = raw.kind;
    out.original_text = raw.original_text;
    out.line_height_px = height_for_kind(raw.kind, cfg);

    if (raw.kind == CreditsEntryKind::BlankSpacer) {
        out.localized_text.clear();
        out.locked_immutable = false;
        out.localized_changed = false;
        out.display_cols = 0u;
        return out;
    }

    // Strict immutability guard: StaffName, TrademarkNotice, force_lock_verbatim,
    // or any line carrying trademark/copyright markers MUST remain byte-for-byte identical.
    const bool must_lock =
        (raw.kind == CreditsEntryKind::StaffName) ||
        (raw.kind == CreditsEntryKind::TrademarkNotice) ||
        raw.force_lock_verbatim ||
        is_trademark_protected(raw.original_text);

    if (must_lock) {
        out.localized_text = raw.original_text;
        out.locked_immutable = true;
        out.localized_changed = false;
        out.display_cols = measure_display_cols(out.localized_text);
        return out;
    }

    const std::string key_primary = !raw.canonical_key.empty()
        ? normalize_key(raw.canonical_key)
        : normalize_key(raw.original_text);

    const std::string* translated = lookup_translation(key_primary, cfg.locale);
    if (translated == nullptr && !raw.canonical_key.empty()) {
        translated = lookup_translation(normalize_key(raw.original_text), cfg.locale);
    }

    if (translated != nullptr && !translated->empty()) {
        out.localized_text = *translated;
        out.localized_changed = (out.localized_text != raw.original_text);
        if (cfg.bilingual_role_headers &&
            (raw.kind == CreditsEntryKind::SectionHeader || raw.kind == CreditsEntryKind::RoleTitle) &&
            out.localized_changed && !raw.original_text.empty()) {
            out.secondary_subtitle = raw.original_text;
            out.line_height_px += 14.0f; // Extra vertical space for secondary English/original subtitle
        }
    } else {
        out.localized_text = raw.original_text;
        out.localized_changed = false;
    }

    out.display_cols = std::max<std::size_t>(
        measure_display_cols(out.localized_text),
        measure_display_cols(out.secondary_subtitle));
    return out;
}

CreditsRollOutput VjCreditsRollLocalizer::build_roll(const std::vector<CreditsRawLine>& raw_lines,
                                                     const CreditsRollConfig& cfg) const {
    CreditsRollOutput res{};
    res.locale = cfg.locale;
    res.lines.reserve(raw_lines.size());

    const float gap = std::max<float>(0.0f, cfg.line_gap_px);
    float cursor_y = 0.0f;

    for (std::size_t i = 0u; i < raw_lines.size(); ++i) {
        CreditsLocalizedLine line = localize_line(raw_lines[i], cfg);
        line.y_offset_px = cursor_y;
        cursor_y += line.line_height_px;
        if (i + 1u < raw_lines.size()) {
            cursor_y += gap;
        }

        res.metrics.total_lines += 1u;
        if (line.localized_changed) {
            res.metrics.localized_lines += 1u;
        }
        if (line.locked_immutable) {
            if (line.kind == CreditsEntryKind::StaffName) {
                res.metrics.locked_staff_lines += 1u;
            } else if (line.kind == CreditsEntryKind::TrademarkNotice ||
                       is_trademark_protected(line.original_text)) {
                res.metrics.locked_trademark_lines += 1u;
            }
        }
        if (line.display_cols > res.metrics.max_display_cols) {
            res.metrics.max_display_cols = line.display_cols;
        }

        res.lines.push_back(std::move(line));
    }

    res.metrics.total_scroll_height_px = cursor_y;
    const float speed = std::max<float>(1.0f, cfg.scroll_speed_px_per_sec);
    const float viewport_h = std::max<float>(0.0f, cfg.viewport_height_px);
    res.metrics.estimated_duration_sec = (cursor_y + viewport_h) / speed;
    return res;
}

std::vector<std::size_t> VjCreditsRollLocalizer::sample_visible_lines(
    const CreditsRollOutput& roll,
    float elapsed_sec,
    float scroll_speed_px_per_sec,
    float viewport_height_px) {
    std::vector<std::size_t> visible;
    if (elapsed_sec < 0.0f) {
        return visible;
    }
    const float speed = std::max<float>(1.0f, scroll_speed_px_per_sec);
    const float scroll_dist = elapsed_sec * speed;

    for (std::size_t i = 0u; i < roll.lines.size(); ++i) {
        const auto& line = roll.lines[i];
        // Line enters from bottom of viewport (y = viewport_height_px) and scrolls upward
        const float screen_top = viewport_height_px + line.y_offset_px - scroll_dist;
        const float screen_bottom = screen_top + line.line_height_px;
        if (screen_bottom >= 0.0f && screen_top <= viewport_height_px) {
            visible.push_back(i);
        }
    }
    return visible;
}

} // namespace vj::l10n
