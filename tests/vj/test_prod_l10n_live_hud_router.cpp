#include "vj_prod_l10n_live_hud_router.hpp"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void write_bytes_to_mem1(std::vector<uint8_t>& mem1, uint32_t vaddr, const std::vector<uint8_t>& bytes) {
    const size_t off = static_cast<size_t>(vaddr - vj::l10n::VjProdL10nLiveHudRouter::kMem1Base);
    for (size_t i = 0u; i < bytes.size(); ++i) {
        mem1[off + i] = bytes[i];
    }
    mem1[off + bytes.size()] = 0x00u;
}

void write_ascii_to_mem1(std::vector<uint8_t>& mem1, uint32_t vaddr, const char* s) {
    const size_t len = std::strlen(s);
    std::vector<uint8_t> bytes(len);
    for (size_t i = 0u; i < len; ++i) {
        bytes[i] = static_cast<uint8_t>(s[i]);
    }
    write_bytes_to_mem1(mem1, vaddr, bytes);
}

} // namespace

int main() {
    using namespace vj::l10n;

    VjProdL10nLiveHudRouter router;
    ProdL10nRouterConfig cfg{};
    cfg.locale            = ProdL10nLocale::ZhCn;
    cfg.skip_stylized_art = true; // DEC-022
    cfg.base_font_px      = 24.0f;
    cfg.min_vertical_gap  = 4.0f;
    cfg.safe_box          = ProdL10nSafeBox{32.0f, 16.0f, 608.0f, 464.0f};
    router.configure(cfg);

    // Prepare 1 MiB mock MEM1 buffer starting at 0x80000000
    std::vector<uint8_t> mem1(1024u * 1024u, 0u);
    constexpr uint32_t kAddrHenShin    = 0x80010000u;
    constexpr uint32_t kAddrPressStart = 0x80010100u;
    constexpr uint32_t kAddrShopMenu   = 0x80010200u;
    constexpr uint32_t kAddrSweetMode  = 0x80010300u;

    // Shift-JIS katakana "ヘンシン" -> 0x83 0x77, 0x83 0x93, 0x83 0x56, 0x83 0x93
    const std::vector<uint8_t> sjis_henshin = {0x83u, 0x77u, 0x83u, 0x93u, 0x83u, 0x56u, 0x83u, 0x93u};
    write_bytes_to_mem1(mem1, kAddrHenShin, sjis_henshin);
    write_ascii_to_mem1(mem1, kAddrPressStart, "PRESS START");
    write_ascii_to_mem1(mem1, kAddrShopMenu, "POWER UP SHOP");
    write_ascii_to_mem1(mem1, kAddrSweetMode, "SWEET MODE");

    const std::string decoded_henshin = VjProdL10nLiveHudRouter::decode_shift_jis_to_utf8(sjis_henshin);
    CHECK(!decoded_henshin.empty());
    CHECK(decoded_henshin == "\xE3\x83\x98\xE3\x83\xB3\xE3\x82\xB7\xE3\x83\xB3"); // ヘンシン

    // Register trilingual overrides with original comic palettes
    router.register_override(decoded_henshin, ProdL10nTrilingualEntry{
        "变身！酷炫无比！",
        "Henshin-a-Go-Go, Baby!",
        "ヘンシン・ア・ゴーゴー！",
        ProdL10nPalette::HeroRed,
        ProdL10nScope::StoryDialogue
    });
    router.register_override("POWER UP SHOP", ProdL10nTrilingualEntry{
        "强化商店",
        "Power-Up Shop",
        "パワーアップショップ",
        ProdL10nPalette::VfxGold,
        ProdL10nScope::FunctionalMenu
    });

    // 1. Frame 1 (ZhCn): Scan MEM1 Shift-JIS -> ZhCn override -> 3-layer GPU quads
    router.begin_frame(1ull);
    const auto r_zh = router.scan_and_route_mem1(mem1, kAddrHenShin, 120.0f, 360.0f);
    CHECK(r_zh.status == ProdL10nScanStatus::Ok);
    CHECK(r_zh.emitted);
    CHECK(!r_zh.skipped_stylized_art);
    CHECK(r_zh.resolved_locale == ProdL10nLocale::ZhCn);
    CHECK(r_zh.display_text == "变身！酷炫无比！");
    CHECK(r_zh.palette == ProdL10nPalette::HeroRed);
    CHECK(r_zh.fill_rgba == 0xE62117FFu);
    CHECK(r_zh.outline_rgba == 0x101014FFu);
    CHECK(r_zh.shadow_rgba == 0x000000D9u);
    CHECK(r_zh.gpu_quads.size() == 3u);
    CHECK(r_zh.gpu_quads[0].layer == 0u && r_zh.gpu_quads[1].layer == 1u && r_zh.gpu_quads[2].layer == 2u);
    CHECK(r_zh.gpu_quads[2].verts[0].rgba8 == 0xE62117FFu);

    // 2. Per-frame deduplication
    const auto r_dup = router.scan_and_route_mem1(mem1, kAddrHenShin, 120.0f, 360.0f);
    CHECK(r_dup.status == ProdL10nScanStatus::Deduplicated);
    CHECK(!r_dup.emitted);

    // 3. HUD safe-box collision avoidance (submit shop menu at same anchor_x/y as henshin)
    const auto r_shop = router.scan_and_route_mem1(mem1, kAddrShopMenu, 120.0f, 360.0f);
    CHECK(r_shop.emitted);
    CHECK(r_shop.collision_adjusted);
    CHECK(r_shop.display_text == "强化商店");
    CHECK(r_shop.fill_rgba == 0xFFD21EFFu); // VfxGold
    CHECK(r_shop.hud_box.y >= r_zh.hud_box.y + r_zh.hud_box.height + 3.9f);
    CHECK(r_shop.hud_box.x >= cfg.safe_box.left);
    CHECK(r_shop.hud_box.x + r_shop.hud_box.width <= cfg.safe_box.right + 0.1f);

    // 4. DEC-022 StylizedArtSkip for PRESS START and SWEET MODE
    const auto r_press = router.scan_and_route_mem1(mem1, kAddrPressStart, 240.0f, 300.0f);
    CHECK(r_press.status == ProdL10nScanStatus::SkippedStylizedArt);
    CHECK(r_press.skipped_stylized_art);
    CHECK(!r_press.emitted);
    CHECK(r_press.gpu_quads.empty());

    const auto r_sweet = router.scan_and_route_mem1(mem1, kAddrSweetMode, 240.0f, 260.0f);
    CHECK(r_sweet.status == ProdL10nScanStatus::SkippedStylizedArt);
    CHECK(r_sweet.skipped_stylized_art);
    CHECK(!r_sweet.emitted);

    // 5. Invalid pointer bounds handling
    const auto r_null = router.scan_and_route_mem1(mem1, 0u, 100.0f, 100.0f);
    CHECK(r_null.status == ProdL10nScanStatus::NullPointer);
    const auto r_oob = router.scan_and_route_mem1(mem1, 0x817FFF00u, 100.0f, 100.0f);
    CHECK(r_oob.status == ProdL10nScanStatus::OutOfMem1Bounds);

    // 6. Trilingual switching: EnUs and JaJp
    router.set_locale(ProdL10nLocale::EnUs);
    router.begin_frame(2ull);
    const auto r_en = router.scan_and_route_mem1(mem1, kAddrHenShin, 100.0f, 300.0f);
    CHECK(r_en.emitted);
    CHECK(r_en.resolved_locale == ProdL10nLocale::EnUs);
    CHECK(r_en.display_text == "Henshin-a-Go-Go, Baby!");

    router.set_locale(ProdL10nLocale::JaJp);
    router.begin_frame(3ull);
    const auto r_ja = router.scan_and_route_mem1(mem1, kAddrHenShin, 100.0f, 300.0f);
    CHECK(r_ja.emitted);
    CHECK(r_ja.resolved_locale == ProdL10nLocale::JaJp);
    CHECK(r_ja.display_text == "ヘンシン・ア・ゴーゴー！");

    // 7. Stats verification
    const auto& st = router.stats();
    CHECK(st.frames_begun == 3ull);
    CHECK(st.stylized_art_skipped == 2ull);
    CHECK(st.deduplicated_items == 1ull);
    CHECK(st.collision_adjustments == 1ull);
    CHECK(st.rejected_pointers == 2ull);
    CHECK(st.overlays_emitted == 4ull);
    CHECK(st.gpu_quads_emitted == 12ull);

    router.reset();
    CHECK(router.stats().frames_begun == 0ull);
    CHECK(router.active_overlays().empty());

    std::cout << "test_prod_l10n_live_hud_router: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0 && g_assertions >= 30) ? 0 : 1;
}
