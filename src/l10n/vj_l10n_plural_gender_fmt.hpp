#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Locale-Aware Number, Rank, Plural & Time Formatter
// Supports zh_CN / en_US / ja_JP counters, English/CJK ordinals, 3-digit &
// CJK myriad digit grouping, <time> MM:SS.CC formatting, and printf-safe
// percent formatting without sprintf or accidental "% <alpha>" sequences.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstdint>
#include <string>
#include <string_view>

namespace vj::l10n {

enum class FmtLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class FmtCounterKind : uint8_t {
    Life          = 0u,
    VPoint        = 1u,
    ComboHit      = 2u,
    Enemy         = 3u,
    ContinueCount = 4u,
    Stage         = 5u
};

enum class FmtGrammaticalGender : uint8_t {
    Neutral   = 0u,
    Masculine = 1u,
    Feminine  = 2u
};

enum class FmtRankGrade : uint8_t {
    D        = 0u,
    C        = 1u,
    B        = 2u,
    A        = 3u,
    V        = 4u,
    RainbowV = 5u
};

class VjL10nPluralGenderFmt {
public:
    explicit VjL10nPluralGenderFmt(FmtLocale locale = FmtLocale::ZhCn) noexcept
        : locale_(locale) {}

    void set_locale(FmtLocale locale) noexcept { locale_ = locale; }
    [[nodiscard]] FmtLocale locale() const noexcept { return locale_; }

    [[nodiscard]] static FmtLocale parse_locale(std::string_view tag) noexcept;
    [[nodiscard]] static std::string_view locale_tag(FmtLocale locale) noexcept;

    // Formats integers with standard 3-digit commas or CJK 4-digit myriad units (万/亿/億).
    [[nodiscard]] static std::string format_integer_grouped(
        int64_t value,
        FmtLocale locale,
        bool cjk_myriad_units = false
    );

    // Formats localized counters ("0 lives", "1 life", "2 lives", "1 条命", "1 機", etc.).
    [[nodiscard]] static std::string format_counter(
        uint64_t count,
        FmtCounterKind kind,
        FmtLocale locale,
        FmtGrammaticalGender gender = FmtGrammaticalGender::Neutral
    );

    // Formats ordinals ("1st", "2nd", "3rd", "11th", "21st", "第1名", "第1位").
    [[nodiscard]] static std::string format_ordinal(uint32_t rank, FmtLocale locale);

    // Formats localized stage clear rank badges (D / C / B / A / V / Rainbow-V).
    [[nodiscard]] static std::string format_rank_label(FmtRankGrade grade, FmtLocale locale);

    // Formats duration in seconds as "MM:SS.CC" (clamps negative/NaN to "00:00.00").
    [[nodiscard]] static std::string format_time_mmsscc(double total_seconds);

    // Replaces all "<time>" tokens inside template_text with formatted "MM:SS.CC".
    [[nodiscard]] static std::string expand_time_token(
        std::string_view template_text,
        double total_seconds
    );

    // Formats a percentage cleanly while preventing accidental "% <ascii-letter>" sequences.
    [[nodiscard]] static std::string format_percent_safe(
        int32_t whole_percent,
        FmtLocale locale,
        std::string_view trailing_label = {}
    );

    // Returns true if text contains '%' followed by whitespace and an ASCII letter.
    [[nodiscard]] static bool has_unsafe_printf_percent_alpha(std::string_view text) noexcept;

    // Instance convenience wrappers using current locale_.
    [[nodiscard]] std::string counter(
        uint64_t count,
        FmtCounterKind kind,
        FmtGrammaticalGender gender = FmtGrammaticalGender::Neutral
    ) const {
        return format_counter(count, kind, locale_, gender);
    }

    [[nodiscard]] std::string ordinal(uint32_t rank) const {
        return format_ordinal(rank, locale_);
    }

    [[nodiscard]] std::string integer_grouped(int64_t value, bool cjk_myriad_units = false) const {
        return format_integer_grouped(value, locale_, cjk_myriad_units);
    }

    [[nodiscard]] std::string rank_label(FmtRankGrade grade) const {
        return format_rank_label(grade, locale_);
    }

private:
    FmtLocale locale_ = FmtLocale::ZhCn;
};

} // namespace vj::l10n
