#include "vj_credits_roll_localizer.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
    }
}

#define CHECK(x) check((x), #x, __LINE__)

bool approx_eq(float a, float b, float eps = 0.05f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::l10n;
    VjCreditsRollLocalizer loc;

    // 1. Locale tag parsing
    CHECK(VjCreditsRollLocalizer::parse_locale("zh_CN") == CreditsLocale::ZhCn);
    CHECK(VjCreditsRollLocalizer::parse_locale("en_US") == CreditsLocale::EnUs);
    CHECK(VjCreditsRollLocalizer::parse_locale("ja_JP") == CreditsLocale::JaJp);

    // 2. Trademark detector
    CHECK(VjCreditsRollLocalizer::is_trademark_protected("© CAPCOM CO., LTD. 2003 ALL RIGHTS RESERVED."));
    CHECK(VjCreditsRollLocalizer::is_trademark_protected("VIEWTIFUL JOE™"));
    CHECK(VjCreditsRollLocalizer::is_trademark_protected("(C) CAPCOM CO., LTD."));
    CHECK(!VjCreditsRollLocalizer::is_trademark_protected("DIRECTOR"));

    // 3. Build representative credits script
    const std::vector<CreditsRawLine> script = {
        {CreditsEntryKind::SectionHeader,   "STAFF",              "STAFF",                                          false},
        {CreditsEntryKind::RoleTitle,       "DIRECTOR",           "DIRECTOR",                                       false},
        {CreditsEntryKind::StaffName,       "STAFF_DIR_01",       "HIDEKI KAMIYA",                                  false},
        {CreditsEntryKind::RoleTitle,       "PRODUCER",           "PRODUCER",                                       false},
        {CreditsEntryKind::StaffName,       "STAFF_PROD_01",      "ATSUSHI INABA",                                  false},
        {CreditsEntryKind::RoleTitle,       "MUSIC_COMPOSER",     "MUSIC COMPOSER",                                 false},
        {CreditsEntryKind::StaffName,       "STAFF_MUS_01",       "MASAKAZU SUGIMORI",                              false},
        {CreditsEntryKind::BlankSpacer,     "",                   "",                                               false},
        {CreditsEntryKind::Acknowledgement, "ACK_CAPCOM_STUDIO4", "With gratitude to Capcom Production Studio 4",   false},
        {CreditsEntryKind::Acknowledgement, "ACK_CLOVER_SPIRIT",  "In tribute to Clover Studio",                    false},
        {CreditsEntryKind::TrademarkNotice, "TM_CAPCOM",          "© CAPCOM CO., LTD. 2003 ALL RIGHTS RESERVED.",   false},
        // Even if mis-tagged as Acknowledgement, copyright line MUST remain locked verbatim
        {CreditsEntryKind::Acknowledgement, "TM_CLOVER",          "Clover Studio® Trademark Notice",                false}
    };

    // Intentionally attempt to register bogus translations for staff name & trademark keys
    // to prove immutability cannot be bypassed.
    loc.register_translation("STAFF_DIR_01", CreditsLocale::ZhCn, "不应被翻译的导演姓名");
    loc.register_translation("HIDEKI KAMIYA", CreditsLocale::ZhCn, "不应覆盖");
    loc.register_translation("TM_CAPCOM", CreditsLocale::ZhCn, "不应修改版权声明");

    // 4. zh_CN roll check
    CreditsRollConfig cfg_zh{};
    cfg_zh.locale = CreditsLocale::ZhCn;
    cfg_zh.bilingual_role_headers = true;
    cfg_zh.scroll_speed_px_per_sec = 50.0f;
    cfg_zh.viewport_height_px = 480.0f;

    const auto roll_zh = loc.build_roll(script, cfg_zh);
    CHECK(roll_zh.locale == CreditsLocale::ZhCn);
    CHECK(roll_zh.lines.size() == script.size());
    CHECK(roll_zh.lines[0u].localized_text == "制作人员表");
    CHECK(roll_zh.lines[0u].secondary_subtitle == "STAFF");
    CHECK(roll_zh.lines[1u].localized_text == "导演");
    CHECK(roll_zh.lines[1u].secondary_subtitle == "DIRECTOR");
    CHECK(roll_zh.lines[3u].localized_text == "制作人");
    CHECK(roll_zh.lines[5u].localized_text == "作曲");

    // Strict staff name immutability
    CHECK(roll_zh.lines[2u].localized_text == "HIDEKI KAMIYA");
    CHECK(roll_zh.lines[2u].locked_immutable);
    CHECK(!roll_zh.lines[2u].localized_changed);
    CHECK(roll_zh.lines[4u].localized_text == "ATSUSHI INABA");
    CHECK(roll_zh.lines[4u].locked_immutable);
    CHECK(roll_zh.lines[6u].localized_text == "MASAKAZU SUGIMORI");
    CHECK(roll_zh.lines[6u].locked_immutable);

    // Acknowledgements localized, trademarks strictly locked
    CHECK(roll_zh.lines[8u].localized_text.find("Capcom") != std::string::npos);
    CHECK(roll_zh.lines[8u].localized_changed);
    CHECK(roll_zh.lines[9u].localized_text.find("Clover Studio") != std::string::npos);
    CHECK(roll_zh.lines[10u].localized_text == "© CAPCOM CO., LTD. 2003 ALL RIGHTS RESERVED.");
    CHECK(roll_zh.lines[10u].locked_immutable);
    CHECK(roll_zh.lines[11u].localized_text == "Clover Studio® Trademark Notice");
    CHECK(roll_zh.lines[11u].locked_immutable);

    // 5. en_US roll check
    CreditsRollConfig cfg_en = cfg_zh;
    cfg_en.locale = CreditsLocale::EnUs;
    const auto roll_en = loc.build_roll(script, cfg_en);
    CHECK(roll_en.lines[0u].localized_text == "STAFF");
    CHECK(roll_en.lines[1u].localized_text == "DIRECTOR");
    CHECK(roll_en.lines[1u].secondary_subtitle.empty());
    CHECK(roll_en.lines[2u].localized_text == "HIDEKI KAMIYA");

    // 6. ja_JP roll check
    CreditsRollConfig cfg_ja = cfg_zh;
    cfg_ja.locale = CreditsLocale::JaJp;
    const auto roll_ja = loc.build_roll(script, cfg_ja);
    CHECK(roll_ja.lines[0u].localized_text == "スタッフ");
    CHECK(roll_ja.lines[1u].localized_text == "ディレクター");
    CHECK(roll_ja.lines[3u].localized_text == "プロデューサー");
    CHECK(roll_ja.lines[2u].localized_text == "HIDEKI KAMIYA");
    CHECK(roll_ja.lines[2u].locked_immutable);

    // 7. Scroll line metrics and monotonic Y progression
    CHECK(roll_zh.metrics.total_lines == script.size());
    CHECK(roll_zh.metrics.locked_staff_lines == 3u);
    CHECK(roll_zh.metrics.locked_trademark_lines == 2u);
    CHECK(roll_zh.metrics.total_scroll_height_px > 300.0f);
    CHECK(approx_eq(roll_zh.metrics.estimated_duration_sec,
                    (roll_zh.metrics.total_scroll_height_px + 480.0f) / 50.0f));
    for (std::size_t i = 1u; i < roll_zh.lines.size(); ++i) {
        CHECK(roll_zh.lines[i].y_offset_px > roll_zh.lines[i - 1u].y_offset_px);
    }

    // 8. Visible window sampling at start, mid-scroll, and post-end
    const auto vis_mid = VjCreditsRollLocalizer::sample_visible_lines(roll_zh, 4.0f, 50.0f, 480.0f);
    CHECK(!vis_mid.empty());
    const auto vis_end = VjCreditsRollLocalizer::sample_visible_lines(
        roll_zh, roll_zh.metrics.estimated_duration_sec + 5.0f, 50.0f, 480.0f);
    CHECK(vis_end.empty());

    std::cout << "VjCreditsRollLocalizer tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 24) ? 0 : 1;
}
