#include "l10n/vj_l10n_plural_gender_fmt.hpp"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

namespace {

int g_pass_count = 0;
int g_fail_count = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass_count;
    } else {
        ++g_fail_count;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::l10n;

    // 1. Locale tag parsing & round-trip
    VJ_CHECK(VjL10nPluralGenderFmt::parse_locale("zh_CN") == FmtLocale::ZhCn);
    VJ_CHECK(VjL10nPluralGenderFmt::parse_locale("en_US") == FmtLocale::EnUs);
    VJ_CHECK(VjL10nPluralGenderFmt::parse_locale("ja_JP") == FmtLocale::JaJp);
    VJ_CHECK(VjL10nPluralGenderFmt::locale_tag(FmtLocale::ZhCn) == "zh_CN");
    VJ_CHECK(VjL10nPluralGenderFmt::locale_tag(FmtLocale::EnUs) == "en_US");
    VJ_CHECK(VjL10nPluralGenderFmt::locale_tag(FmtLocale::JaJp) == "ja_JP");

    // 2. Zero / singular / plural counters across en_US, zh_CN, ja_JP
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(0u, FmtCounterKind::Life, FmtLocale::EnUs) == "0 lives");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(1u, FmtCounterKind::Life, FmtLocale::EnUs) == "1 life");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(2u, FmtCounterKind::Life, FmtLocale::EnUs) == "2 lives");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(1u, FmtCounterKind::Enemy, FmtLocale::EnUs) == "1 enemy");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(5u, FmtCounterKind::Enemy, FmtLocale::EnUs) == "5 enemies");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(1500u, FmtCounterKind::VPoint, FmtLocale::EnUs) == "1,500 V-Points");

    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(0u, FmtCounterKind::Life, FmtLocale::ZhCn) == "0 条命");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(1u, FmtCounterKind::Life, FmtLocale::ZhCn) == "1 条命");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(3u, FmtCounterKind::ComboHit, FmtLocale::ZhCn) == "3 连击");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(1u, FmtCounterKind::Life, FmtLocale::JaJp) == "1 機");
    VJ_CHECK(VjL10nPluralGenderFmt::format_counter(2u, FmtCounterKind::ComboHit, FmtLocale::JaJp) == "2 ヒット");

    // 3. Ordinals across 1st/2nd/3rd/4th, teen exceptions (11th/12th/13th), 21st/22nd/23rd, and CJK
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(1u, FmtLocale::EnUs) == "1st");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(2u, FmtLocale::EnUs) == "2nd");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(3u, FmtLocale::EnUs) == "3rd");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(4u, FmtLocale::EnUs) == "4th");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(11u, FmtLocale::EnUs) == "11th");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(12u, FmtLocale::EnUs) == "12th");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(13u, FmtLocale::EnUs) == "13th");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(21u, FmtLocale::EnUs) == "21st");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(22u, FmtLocale::EnUs) == "22nd");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(23u, FmtLocale::EnUs) == "23rd");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(1u, FmtLocale::ZhCn) == "第1名");
    VJ_CHECK(VjL10nPluralGenderFmt::format_ordinal(2u, FmtLocale::JaJp) == "第2位");

    // 4. Integer digit grouping (3-digit commas & CJK myriad units)
    VJ_CHECK(VjL10nPluralGenderFmt::format_integer_grouped(0, FmtLocale::EnUs) == "0");
    VJ_CHECK(VjL10nPluralGenderFmt::format_integer_grouped(1234567, FmtLocale::EnUs) == "1,234,567");
    VJ_CHECK(VjL10nPluralGenderFmt::format_integer_grouped(-42000, FmtLocale::EnUs) == "-42,000");
    VJ_CHECK(VjL10nPluralGenderFmt::format_integer_grouped(1234567, FmtLocale::ZhCn, true) == "123万4567");
    VJ_CHECK(VjL10nPluralGenderFmt::format_integer_grouped(123456789, FmtLocale::ZhCn, true) == "1亿2345万6789");
    VJ_CHECK(VjL10nPluralGenderFmt::format_integer_grouped(123456789, FmtLocale::JaJp, true) == "1億2345万6789");

    // 5. <time> MM:SS.CC formatting & clamping
    VJ_CHECK(VjL10nPluralGenderFmt::format_time_mmsscc(0.0) == "00:00.00");
    VJ_CHECK(VjL10nPluralGenderFmt::format_time_mmsscc(-5.0) == "00:00.00");
    VJ_CHECK(VjL10nPluralGenderFmt::format_time_mmsscc(std::numeric_limits<double>::quiet_NaN()) == "00:00.00");
    VJ_CHECK(VjL10nPluralGenderFmt::format_time_mmsscc(65.42) == "01:05.42");
    VJ_CHECK(VjL10nPluralGenderFmt::expand_time_token("Clear: <time>", 125.07) == "Clear: 02:05.07");

    // 6. Rank labels & safe percent formatting (zero accidental percent-alpha tokens)
    VjL10nPluralGenderFmt fmt(FmtLocale::ZhCn);
    VJ_CHECK(fmt.rank_label(FmtRankGrade::RainbowV) == "彩虹 V");
    fmt.set_locale(FmtLocale::EnUs);
    VJ_CHECK(fmt.rank_label(FmtRankGrade::RainbowV) == "Rainbow-V");
    fmt.set_locale(FmtLocale::JaJp);
    VJ_CHECK(fmt.rank_label(FmtRankGrade::RainbowV) == "レインボーV");

    const std::string pct_en = VjL10nPluralGenderFmt::format_percent_safe(200, FmtLocale::EnUs, "damage");
    VJ_CHECK(pct_en == "200 percent damage");
    VJ_CHECK(!VjL10nPluralGenderFmt::has_unsafe_printf_percent_alpha(pct_en));
    const std::string synthetic_bad = std::string("200") + '%' + " for bonus";
    VJ_CHECK(VjL10nPluralGenderFmt::has_unsafe_printf_percent_alpha(synthetic_bad));

    std::cout << "test_l10n_plural_gender_fmt: " << g_pass_count
              << " passed, " << g_fail_count << " failed.\n";
    return (g_fail_count == 0) ? 0 : 1;
}
