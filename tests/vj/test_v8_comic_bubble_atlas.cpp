#include "../../src/l10n/vj_v8_comic_bubble_atlas.hpp"

#include <cassert>
#include <iostream>

int main() {
    using namespace vj::l10n;

    // 2x2 small atlas (4 slots) to deterministically test LRU eviction
    VjV8AtlasConfig cfg{};
    cfg.atlas_width = 80u;
    cfg.atlas_height = 80u;
    cfg.cell_width = 40u;
    cfg.cell_height = 40u;
    VjV8ComicBubbleAtlas atlas(cfg);
    assert(atlas.capacity_slots() == 4u);

    // UTF-8 CJK + ASCII decoding
    const auto cps = VjV8ComicBubbleAtlas::decode_utf8("Henshin!\xE5\x8F\x98\xE8\xBA\xAB");
    assert(cps.size() == 10u);
    assert(cps[8] == 0x53D8u);
    assert(cps[9] == 0x8EABu);

    // Shift-JIS decoding (ASCII 'V' + 2-byte SJIS 0x82 0xA0)
    const auto sjis = VjV8ComicBubbleAtlas::decode_shift_jis_keys({0x56u, 0x82u, 0xA0u});
    assert(sjis.size() == 2u);
    assert(sjis[0] == 0x56u);
    assert(sjis[1] == 0x1082A0u);

    // Pack 4 glyphs, touch slot 0, then pack 5th -> slot 1 must be evicted
    const auto s0 = atlas.acquire_glyph(0x41u, 24u, 24u);
    const auto s1 = atlas.acquire_glyph(0x42u, 24u, 24u);
    (void)atlas.acquire_glyph(0x43u, 24u, 24u);
    (void)atlas.acquire_glyph(0x44u, 24u, 24u);
    assert(s0.padded_w == 30u); // 24 + 2*2 outline + 2 shadow
    (void)atlas.acquire_glyph(0x41u, 24u, 24u); // refresh 'A'
    const auto s5 = atlas.acquire_glyph(0x53D8u, 28u, 28u);
    assert(atlas.eviction_count() == 1u);
    assert(s5.slot_index == s1.slot_index);

    // Strict palette fidelity (>= 4.5:1 WCAG AA contrast on dark comic plaque)
    const auto pal = VjV8ComicBubbleAtlas::verify_palette_fidelity();
    assert(pal.all_tokens_pass);
    assert(pal.min_contrast_ratio >= 4.5);

    std::cout << "[PASS] test_v8_comic_bubble_atlas (LRU + UTF-8/SJIS + WCAG AA palette OK)\n";
    return 0;
}
