#include "vj_gc_text_hook_sanitizer.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_impl(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "FAIL line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_impl((expr), #expr, __LINE__)

void test_shift_jis_classification_and_double_byte_safety() {
    using vj::l10n::VjGcTextHookSanitizer;

    VJ_EXPECT(VjGcTextHookSanitizer::is_sjis_lead(0x81u));
    VJ_EXPECT(VjGcTextHookSanitizer::is_sjis_lead(0x9Fu));
    VJ_EXPECT(VjGcTextHookSanitizer::is_sjis_lead(0xE0u));
    VJ_EXPECT(VjGcTextHookSanitizer::is_sjis_lead(0xEFu));
    VJ_EXPECT(!VjGcTextHookSanitizer::is_sjis_lead(0x41u));
    VJ_EXPECT(!VjGcTextHookSanitizer::is_sjis_lead(0xA1u));
    VJ_EXPECT(VjGcTextHookSanitizer::is_sjis_halfwidth_kana(0xB1u));

    // Hiragana "あ"(0x82 0xA0), "い"(0x82 0xA2), punctuation "！"(0x81 0x49) + Kanji pair (0x88 0x9F)
    // Note: 0x81 0x49 has trail byte 0x49; 0x82 0xA0 has trail byte 0xA0; none misread as control codes.
    const std::vector<uint8_t> raw = {
        0x82u, 0xA0u, 0x82u, 0xA2u, 0x81u, 0x49u, 0x88u, 0x9Fu, 0x00u, 'X', 'Y'
    };
    VjGcTextHookSanitizer san{};
    const auto res = san.sanitize_raw_bytes(raw);
    VJ_EXPECT(res.terminated_by_null);
    VJ_EXPECT(res.double_byte_sjis_count == 4u);
    VJ_EXPECT(res.truncated_lead_byte_count == 0u);
    VJ_EXPECT(res.pages.size() == 1u);
    VJ_EXPECT(res.full_plain_text.find("あい！") != std::string::npos);
    VJ_EXPECT(res.full_plain_text.find("[SJ:889F]") != std::string::npos);
    VJ_EXPECT(res.full_plain_text.find('X') == std::string::npos); // stopped at null
}

void test_inline_control_codes_and_pagination() {
    using namespace vj::l10n;
    // Page 1: <02:01> "Henshin" <03> <01>
    // <04>
    // Page 2: "Press " <07:02> "!"
    const std::vector<uint8_t> raw = {
        0x02u, 0x01u, 'H', 'e', 'n', 's', 'h', 'i', 'n', 0x03u, 0x01u,
        0x04u,
        'P', 'r', 'e', 's', 's', ' ', 0x07u, 0x02u, '!', 0x00u
    };

    VjGcTextHookSanitizer san{};
    const auto res = san.sanitize_raw_bytes(raw);
    VJ_EXPECT(res.pages.size() == 2u);
    VJ_EXPECT(res.control_event_count == 5u); // Color, Shake, Wait, PageSplit, Icon
    VJ_EXPECT(res.pages[0].has_wait);
    VJ_EXPECT(res.pages[0].has_shake);
    VJ_EXPECT(res.pages[0].plain_text == "Henshin");
    VJ_EXPECT(res.pages[0].normalized_markup == "<02:01>Henshin<03><01>");
    // Color persists onto Page 2 as initial_color
    VJ_EXPECT(res.pages[1].initial_color == GcHookColorToken::HeroRed);
    VJ_EXPECT(res.pages[1].plain_text == "Press !");
    VJ_EXPECT(res.pages[1].normalized_markup == "Press <07:02>!");
    VJ_EXPECT(res.full_normalized_markup.find("<04>") != std::string::npos);
}

void test_truncated_lead_byte_resilience_and_hash_stability() {
    using namespace vj::l10n;
    // Ends abruptly on lead byte 0x82 without trail byte
    const std::vector<uint8_t> truncated = { 'V', 'F', 'X', 0xB1u, 0x82u };
    VjGcTextHookSanitizer san{};
    const auto res = san.sanitize_raw_bytes(truncated);
    VJ_EXPECT(res.truncated_lead_byte_count == 1u);
    VJ_EXPECT(res.halfwidth_kana_count == 1u);
    VJ_EXPECT(!res.terminated_by_null);
    VJ_EXPECT(res.full_plain_text.find("VFX") == 0u);

    // Tagged text parser & whitespace-normalized stable lookup hash
    const auto t1 = san.sanitize_tagged_text("<02:02>Henshin  a  Go-Go!<04>Baby!<01>");
    const auto t2 = san.sanitize_tagged_text("Henshin a Go-Go!<04>Baby!");
    VJ_EXPECT(t1.pages.size() == 2u);
    VJ_EXPECT(t1.pages[1].initial_color == GcHookColorToken::VfxGold);
    VJ_EXPECT(t1.pages[1].has_wait);
    VJ_EXPECT(t1.stable_lookup_hash != 0ull);
    VJ_EXPECT(t1.stable_lookup_hash == t2.stable_lookup_hash);
}

} // namespace

int main() {
    test_shift_jis_classification_and_double_byte_safety();
    test_inline_control_codes_and_pagination();
    test_truncated_lead_byte_resilience_and_hash_stability();

    std::cout << "test_gc_text_hook_sanitizer: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return g_failures == 0 ? 0 : 1;
}
