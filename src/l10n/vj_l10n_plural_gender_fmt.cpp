#include "l10n/vj_l10n_plural_gender_fmt.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace vj::l10n {

namespace {

std::string u64_to_ascii(uint64_t value) {
    std::array<char, 32u> buf{};
    const auto res = std::to_chars(buf.data(), buf.data() + buf.size(), value);
    if (res.ec != std::errc{}) {
        return "0";
    }
    return std::string(buf.data(), res.ptr);
}

std::string group_three_digits(uint64_t abs_val) {
    const std::string digits = u64_to_ascii(abs_val);
    if (digits.size() <= 3u) {
        return digits;
    }
    std::string out;
    out.reserve(digits.size() + (digits.size() - 1u) / 3u);
    const size_t first_group = digits.size() % 3u;
    size_t idx = 0u;
    if (first_group > 0u) {
        out.append(digits, 0u, first_group);
        idx = first_group;
        if (idx < digits.size()) {
            out.push_back(',');
        }
    }
    while (idx < digits.size()) {
        out.append(digits, idx, 3u);
        idx += 3u;
        if (idx < digits.size()) {
            out.push_back(',');
        }
    }
    return out;
}

std::string group_cjk_myriad(uint64_t abs_val, FmtLocale locale) {
    if (abs_val < 10000ull) {
        return u64_to_ascii(abs_val);
    }
    const char* oku_unit = (locale == FmtLocale::JaJp) ? "\xE5\x84\x84" : "\xE4\xBA\xBF"; // 億 vs 亿
    const char* man_unit = "\xE4\xB8\x87"; // 万

    const uint64_t oku = abs_val / 100000000ull;
    const uint64_t rem_after_oku = abs_val % 100000000ull;
    const uint64_t man = rem_after_oku / 10000ull;
    const uint64_t ones = rem_after_oku % 10000ull;

    std::string out;
    if (oku > 0ull) {
        out += u64_to_ascii(oku);
        out += oku_unit;
    }
    if (man > 0ull) {
        out += u64_to_ascii(man);
        out += man_unit;
    }
    if (ones > 0ull) {
        out += u64_to_ascii(ones);
    }
    return out;
}

bool is_ascii_alpha(char c) noexcept {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

} // namespace

FmtLocale VjL10nPluralGenderFmt::parse_locale(std::string_view tag) noexcept {
    if (tag == "en_US" || tag == "en-US" || tag == "en") {
        return FmtLocale::EnUs;
    }
    if (tag == "ja_JP" || tag == "ja-JP" || tag == "ja") {
        return FmtLocale::JaJp;
    }
    return FmtLocale::ZhCn;
}

std::string_view VjL10nPluralGenderFmt::locale_tag(FmtLocale locale) noexcept {
    switch (locale) {
        case FmtLocale::ZhCn: return "zh_CN";
        case FmtLocale::EnUs: return "en_US";
        case FmtLocale::JaJp: return "ja_JP";
    }
    return "zh_CN";
}

std::string VjL10nPluralGenderFmt::format_integer_grouped(
    int64_t value,
    FmtLocale locale,
    bool cjk_myriad_units
) {
    const bool negative = value < 0;
    uint64_t abs_val = 0ull;
    if (negative) {
        abs_val = static_cast<uint64_t>(-(value + 1)) + 1ull;
    } else {
        abs_val = static_cast<uint64_t>(value);
    }

    std::string body;
    if (cjk_myriad_units && (locale == FmtLocale::ZhCn || locale == FmtLocale::JaJp)) {
        body = group_cjk_myriad(abs_val, locale);
    } else {
        body = group_three_digits(abs_val);
    }

    if (negative) {
        return "-" + body;
    }
    return body;
}

std::string VjL10nPluralGenderFmt::format_counter(
    uint64_t count,
    FmtCounterKind kind,
    FmtLocale locale,
    FmtGrammaticalGender /*gender*/
) {
    const std::string num = group_three_digits(count);
    const bool singular = (count == 1ull);

    if (locale == FmtLocale::EnUs) {
        switch (kind) {
            case FmtCounterKind::Life:
                return num + (singular ? " life" : " lives");
            case FmtCounterKind::VPoint:
                return num + (singular ? " V-Point" : " V-Points");
            case FmtCounterKind::ComboHit:
                return num + (singular ? " hit" : " hits");
            case FmtCounterKind::Enemy:
                return num + (singular ? " enemy" : " enemies");
            case FmtCounterKind::ContinueCount:
                return num + (singular ? " continue" : " continues");
            case FmtCounterKind::Stage:
                return num + (singular ? " stage" : " stages");
        }
        return num;
    }

    if (locale == FmtLocale::JaJp) {
        switch (kind) {
            case FmtCounterKind::Life:          return num + " \xE6\xA9\x9F"; // 機
            case FmtCounterKind::VPoint:        return num + " V\xE3\x83\x9D\xE3\x82\xA4\xE3\x83\xB3\xE3\x83\x88"; // Vポイント
            case FmtCounterKind::ComboHit:      return num + " \xE3\x83\x92\xE3\x83\x83\xE3\x83\x88"; // ヒット
            case FmtCounterKind::Enemy:         return num + " \xE4\xBD\x93"; // 体
            case FmtCounterKind::ContinueCount: return num + " \xE3\x82\xB3\xE3\x83\xB3\xE3\x83\x86\xE3\x82\xA3\xE3\x83\x8B\xE3\x83\xA5\xE3\x83\xBC"; // コンティニュー
            case FmtCounterKind::Stage:         return num + " \xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8"; // ステージ
        }
        return num;
    }

    // ZhCn
    switch (kind) {
        case FmtCounterKind::Life:          return num + " \xE6\x9D\xA1\xE5\x91\xBD"; // 条命
        case FmtCounterKind::VPoint:        return num + " V\xE7\x82\xB9\xE6\x95\xB0"; // V点数
        case FmtCounterKind::ComboHit:      return num + " \xE8\xBF\x9E\xE5\x87\xBB"; // 连击
        case FmtCounterKind::Enemy:         return num + " \xE5\x90\x8D\xE6\x95\x8C\xE4\xBA\xBA"; // 名敌人
        case FmtCounterKind::ContinueCount: return num + " \xE6\xAC\xA1\xE7\xBB\xAD\xE5\x85\xB3"; // 次续关
        case FmtCounterKind::Stage:         return num + " \xE5\x85\xB3\xE5\x8D\xA1"; // 关卡
    }
    return num;
}

std::string VjL10nPluralGenderFmt::format_ordinal(uint32_t rank, FmtLocale locale) {
    const std::string num = u64_to_ascii(rank);
    if (locale == FmtLocale::ZhCn) {
        return std::string("\xE7\xAC\xAC") + num + "\xE5\x90\x8D"; // 第N名
    }
    if (locale == FmtLocale::JaJp) {
        return std::string("\xE7\xAC\xAC") + num + "\xE4\xBD\x8D"; // 第N位
    }

    // English ordinal with teen exception (11th, 12th, 13th)
    const uint32_t mod100 = rank % 100u;
    const uint32_t mod10 = rank % 10u;
    const char* suffix = "th";
    if (mod100 < 11u || mod100 > 13u) {
        if (mod10 == 1u) {
            suffix = "st";
        } else if (mod10 == 2u) {
            suffix = "nd";
        } else if (mod10 == 3u) {
            suffix = "rd";
        }
    }
    return num + suffix;
}

std::string VjL10nPluralGenderFmt::format_rank_label(FmtRankGrade grade, FmtLocale locale) {
    if (locale == FmtLocale::ZhCn) {
        switch (grade) {
            case FmtRankGrade::D:        return "D \xE7\xBA\xA7";
            case FmtRankGrade::C:        return "C \xE7\xBA\xA7";
            case FmtRankGrade::B:        return "B \xE7\xBA\xA7";
            case FmtRankGrade::A:        return "A \xE7\xBA\xA7";
            case FmtRankGrade::V:        return "V \xE7\xBA\xA7";
            case FmtRankGrade::RainbowV: return "\xE5\xBD\xA9\xE8\x99\xB9 V"; // 彩虹 V
        }
    } else if (locale == FmtLocale::JaJp) {
        switch (grade) {
            case FmtRankGrade::D:        return "\xE3\x83\xA9\xE3\x83\xB3\xE3\x82\xAF D";
            case FmtRankGrade::C:        return "\xE3\x83\xA9\xE3\x83\xB3\xE3\x82\xAF C";
            case FmtRankGrade::B:        return "\xE3\x83\xA9\xE3\x83\xB3\xE3\x82\xAF B";
            case FmtRankGrade::A:        return "\xE3\x83\xA9\xE3\x83\xB3\xE3\x82\xAF A";
            case FmtRankGrade::V:        return "\xE3\x83\xA9\xE3\x83\xB3\xE3\x82\xAF V";
            case FmtRankGrade::RainbowV: return "\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xB3\xE3\x83\x9C\xE3\x83\xBCV"; // レインボーV
        }
    }
    switch (grade) {
        case FmtRankGrade::D:        return "Rank D";
        case FmtRankGrade::C:        return "Rank C";
        case FmtRankGrade::B:        return "Rank B";
        case FmtRankGrade::A:        return "Rank A";
        case FmtRankGrade::V:        return "Rank V";
        case FmtRankGrade::RainbowV: return "Rainbow-V";
    }
    return "Rank D";
}

std::string VjL10nPluralGenderFmt::format_time_mmsscc(double total_seconds) {
    if (!std::isfinite(total_seconds) || total_seconds <= 0.0) {
        return "00:00.00";
    }
    const double clamped = std::min<double>(total_seconds, 5999.99);
    const uint64_t total_cs = static_cast<uint64_t>(std::llround(clamped * 100.0));
    const unsigned int cs = static_cast<unsigned int>(total_cs % 100ull);
    const uint64_t total_sec = total_cs / 100ull;
    const unsigned int sec = static_cast<unsigned int>(total_sec % 60ull);
    const unsigned int mins = static_cast<unsigned int>(total_sec / 60ull);

    std::array<char, 16u> buf{};
    const int written = std::snprintf(buf.data(), buf.size(), "%02u:%02u.%02u", mins, sec, cs);
    if (written <= 0) {
        return "00:00.00";
    }
    return std::string(buf.data(), static_cast<size_t>(written));
}

std::string VjL10nPluralGenderFmt::expand_time_token(
    std::string_view template_text,
    double total_seconds
) {
    const std::string formatted = format_time_mmsscc(total_seconds);
    constexpr std::string_view kToken = "<time>";
    std::string out;
    out.reserve(template_text.size() + 8u);

    size_t pos = 0u;
    while (pos < template_text.size()) {
        const size_t hit = template_text.find(kToken, pos);
        if (hit == std::string_view::npos) {
            out.append(template_text.substr(pos));
            break;
        }
        out.append(template_text.substr(pos, hit - pos));
        out.append(formatted);
        pos = hit + kToken.size();
    }
    return out;
}

std::string VjL10nPluralGenderFmt::format_percent_safe(
    int32_t whole_percent,
    FmtLocale locale,
    std::string_view trailing_label
) {
    const std::string num = format_integer_grouped(whole_percent, locale, false);
    if (trailing_label.empty()) {
        return num + "%";
    }
    if (is_ascii_alpha(trailing_label.front())) {
        return num + " percent " + std::string(trailing_label);
    }
    return num + "% " + std::string(trailing_label);
}

bool VjL10nPluralGenderFmt::has_unsafe_printf_percent_alpha(std::string_view text) noexcept {
    for (size_t i = 0u; i + 2u < text.size(); ++i) {
        if (text[i] == '%' && (text[i + 1u] == ' ' || text[i + 1u] == '\t')) {
            size_t j = i + 1u;
            while (j < text.size() && (text[j] == ' ' || text[j] == '\t')) {
                ++j;
            }
            if (j < text.size() && is_ascii_alpha(text[j])) {
                return true;
            }
        }
    }
    return false;
}

} // namespace vj::l10n
