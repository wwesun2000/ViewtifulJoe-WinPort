#include "vj_gc_texture.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", name);
    }
}

void test_intensity_and_color_formats() {
    using namespace vj;
    using namespace vj::runtime;

    // 1. I4 (8x8 tile = 32B): nibble 0xF -> 255, nibble 0x0 -> 0
    std::vector<uint8_t> i4_data(32u, 0x00u);
    i4_data[0] = 0xF0u; // px(0,0)=255, px(1,0)=0
    const auto i4 = decode_gc_texture_rgba8({8u, 8u, GX_TF_I4, i4_data, {}, 0u});
    check(i4.size() == 8u * 8u * 4u && i4[0] == 255u && i4[3] == 255u && i4[4] == 0u,
          "I4 decodes 4-bit nibbles into RGBA intensity");

    // 2. I8 (8x4 tile = 32B)
    std::vector<uint8_t> i8_data(32u, 0x80u);
    const auto i8 = decode_gc_texture_rgba8({8u, 4u, GX_TF_I8, i8_data, {}, 0u});
    check(i8.size() == 8u * 4u * 4u && i8[0] == 0x80u && i8[3] == 0x80u,
          "I8 decodes 8-bit intensity");

    // 3. IA4 (8x4 tile = 32B): hi nibble=alpha(0xA->0xAA), lo nibble=intensity(0x5->0x55)
    std::vector<uint8_t> ia4_data(32u, 0xA5u);
    const auto ia4 = decode_gc_texture_rgba8({8u, 4u, GX_TF_IA4, ia4_data, {}, 0u});
    check(ia4.size() == 8u * 4u * 4u && ia4[0] == 0x55u && ia4[3] == 0xAAu,
          "IA4 decodes alpha/intensity nibbles");

    // 4. IA8 (4x4 tile = 32B): byte0=alpha(0xCC), byte1=intensity(0x33)
    std::vector<uint8_t> ia8_data(32u, 0u);
    ia8_data[0] = 0xCCu;
    ia8_data[1] = 0x33u;
    const auto ia8 = decode_gc_texture_rgba8({4u, 4u, GX_TF_IA8, ia8_data, {}, 0u});
    check(ia8.size() == 4u * 4u * 4u && ia8[0] == 0x33u && ia8[3] == 0xCCu,
          "IA8 decodes 16-bit alpha/intensity pair");

    // 5. RGB565 (4x4 tile = 32B): pure red 0xF800
    std::vector<uint8_t> r565_data(32u, 0u);
    r565_data[0] = 0xF8u;
    r565_data[1] = 0x00u;
    const auto r565 = decode_gc_texture_rgba8({4u, 4u, GX_TF_RGB565, r565_data, {}, 0u});
    check(r565[0] == 255u && r565[1] == 0u && r565[2] == 0u && r565[3] == 255u,
          "RGB565 decodes pure red 0xF800");

    // 6. RGB5A3 (4x4 tile = 32B): pixel 0 opaque green (0x83E0), pixel 1 translucent blue (0x400F -> A=4->146, B=15->255)
    std::vector<uint8_t> r5a3_data(32u, 0u);
    r5a3_data[0] = 0x83u; r5a3_data[1] = 0xE0u;
    r5a3_data[2] = 0x40u; r5a3_data[3] = 0x0Fu;
    const auto r5a3 = decode_gc_texture_rgba8({4u, 4u, GX_TF_RGB5A3, r5a3_data, {}, 0u});
    check(r5a3[0] == 0u && r5a3[1] == 255u && r5a3[2] == 0u && r5a3[3] == 255u,
          "RGB5A3 decodes opaque RGB555 mode");
    check(r5a3[4] == 0u && r5a3[5] == 0u && r5a3[6] == 255u && r5a3[7] > 120u && r5a3[7] < 180u,
          "RGB5A3 decodes translucent ARGB3444 mode");

    // 7. RGBA8 (4x4 tile = 64B): AR block at +0, GB block at +32
    std::vector<uint8_t> rgba8_data(64u, 0u);
    rgba8_data[0]  = 0xEEu; // A
    rgba8_data[1]  = 0x11u; // R
    rgba8_data[32] = 0x22u; // G
    rgba8_data[33] = 0x33u; // B
    const auto rgba8 = decode_gc_texture_rgba8({4u, 4u, GX_TF_RGBA8, rgba8_data, {}, 0u});
    check(rgba8[0] == 0x11u && rgba8[1] == 0x22u && rgba8[2] == 0x33u && rgba8[3] == 0xEEu,
          "RGBA8 decodes split AR/GB 64-byte tile");
}

void test_paletted_and_cmpr_formats() {
    using namespace vj;
    using namespace vj::runtime;

    // 8. CI4 with all 3 TLUT formats (IA8=0, RGB565=1, RGB5A3=2)
    const std::array<uint8_t, 4> tlut_ia8 = {0x00u, 0x00u, 0xFFu, 0x77u}; // idx 1 -> (0x77, 0x77, 0x77, 0xFF)
    std::vector<uint8_t> ci4_data(32u, 0x10u); // px0=idx1, px1=idx0
    const auto ci4 = decode_gc_texture_rgba8({8u, 8u, GX_TF_C4, ci4_data, tlut_ia8, 0u});
    check(ci4[0] == 0x77u && ci4[3] == 0xFFu && ci4[4] == 0u && ci4[7] == 0u,
          "CI4 resolves IA8 TLUT entries accurately");

    const std::array<uint8_t, 4> tlut_ci4_565 = {0x00u, 0x00u, 0x07u, 0xE0u}; // idx 1 -> pure green
    const auto ci4_565 = decode_gc_texture_rgba8({8u, 8u, GX_TF_C4, ci4_data, tlut_ci4_565, 1u});
    check(ci4_565[0] == 0u && ci4_565[1] == 255u && ci4_565[2] == 0u && ci4_565[3] == 255u,
          "CI4 resolves RGB565 TLUT entries accurately");

    const std::array<uint8_t, 4> tlut_ci4_5a3 = {0x00u, 0x00u, 0x4Fu, 0x00u}; // idx 1 -> translucent red (A=4, R=15)
    const auto ci4_5a3 = decode_gc_texture_rgba8({8u, 8u, GX_TF_C4, ci4_data, tlut_ci4_5a3, 2u});
    check(ci4_5a3[0] == 255u && ci4_5a3[1] == 0u && ci4_5a3[2] == 0u && ci4_5a3[3] == 146u,
          "CI4 resolves RGB5A3 translucent TLUT entries accurately");

    // 9. CI8 with IA8 / RGB565 / RGB5A3 TLUTs
    const std::array<uint8_t, 4> tlut_565 = {0x00u, 0x00u, 0x00u, 0x1Fu}; // idx 1 -> pure blue
    std::vector<uint8_t> ci8_data(32u, 1u);
    const auto ci8 = decode_gc_texture_rgba8({8u, 4u, GX_TF_C8, ci8_data, tlut_565, 1u});
    check(ci8[0] == 0u && ci8[1] == 0u && ci8[2] == 255u && ci8[3] == 255u,
          "CI8 resolves RGB565 TLUT entries accurately");

    const auto ci8_ia8 = decode_gc_texture_rgba8({8u, 4u, GX_TF_C8, ci8_data, tlut_ia8, 0u});
    check(ci8_ia8[0] == 0x77u && ci8_ia8[3] == 0xFFu,
          "CI8 resolves IA8 TLUT entries accurately");

    const auto ci8_5a3 = decode_gc_texture_rgba8({8u, 4u, GX_TF_C8, ci8_data, tlut_ci4_5a3, 2u});
    check(ci8_5a3[0] == 255u && ci8_5a3[3] == 146u,
          "CI8 resolves RGB5A3 TLUT entries accurately");

    // 10. CI14X2 with RGB5A3 / IA8 / RGB565 TLUT
    std::vector<uint8_t> tlut_5a3(600u, 0u);
    // Index 260 (0x0104) -> opaque red 0xFC00
    tlut_5a3[260u * 2u + 0u] = 0xFCu;
    tlut_5a3[260u * 2u + 1u] = 0x00u;
    std::vector<uint8_t> ci14_data(32u, 0u);
    ci14_data[0] = 0xC1u; // top 2 bits masked off -> 0x0104 = 260
    ci14_data[1] = 0x04u;
    const auto ci14 = decode_gc_texture_rgba8({4u, 4u, GX_TF_C14X2, ci14_data, tlut_5a3, 2u});
    check(ci14[0] == 255u && ci14[1] == 0u && ci14[2] == 0u && ci14[3] == 255u,
          "CI14X2 masks 14-bit index and resolves RGB5A3 TLUT");

    // CI14X2 out-of-bounds TLUT fallback (grayscale idx & 0xFF = 4, alpha = 255)
    const auto ci14_oob = decode_gc_texture_rgba8({4u, 4u, GX_TF_C14X2, ci14_data, {}, 1u});
    check(ci14_oob[0] == 4u && ci14_oob[1] == 4u && ci14_oob[2] == 4u && ci14_oob[3] == 255u,
          "CI14X2 empty TLUT safely falls back to grayscale");

    // 11. CMPR (DXT1 8x8 tile = 4 sub-blocks of 8B):
    // Sub-block 0 (c0=0xF800 > c1=0x001F): 4-color opaque interpolation
    // Sub-block 1 (c0=0x001F <= c1=0xF800): 3-color + index 3 = full transparent (0,0,0,0)
    // Sub-block 2 (c0 == c1 == 0xFFFF): c0 <= c1 branch -> code 3 MUST still be (0,0,0,0)
    std::vector<uint8_t> cmpr_data(32u, 0u);
    // Sub-block 0 (x=0..3, y=0..3): c0=red, c1=blue, row0 = 0b00_01_10_11 = 0x1B
    cmpr_data[0] = 0xF8u; cmpr_data[1] = 0x00u;
    cmpr_data[2] = 0x00u; cmpr_data[3] = 0x1Fu;
    cmpr_data[4] = 0x1Bu;
    // Sub-block 1 (x=4..7, y=0..3): c0=blue <= c1=red, row0 = 0b11_10_01_00 = 0xE4 (px4=transparent!)
    cmpr_data[8]  = 0x00u; cmpr_data[9]  = 0x1Fu;
    cmpr_data[10] = 0xF8u; cmpr_data[11] = 0x00u;
    cmpr_data[12] = 0xE4u;
    // Sub-block 2 (x=0..3, y=4..7): c0==c1==0xFFFF (white), row0 = 0b11_10_01_00 = 0xE4
    cmpr_data[16] = 0xFFu; cmpr_data[17] = 0xFFu;
    cmpr_data[18] = 0xFFu; cmpr_data[19] = 0xFFu;
    cmpr_data[20] = 0xE4u;

    const auto cmpr = decode_gc_texture_rgba8({8u, 8u, GX_TF_CMPR, cmpr_data, {}, 0u});
    check(cmpr[0] == 255u && cmpr[2] == 0u && cmpr[3] == 255u, "CMPR c0>c1 code 0 is opaque red");
    check(cmpr[4] == 0u && cmpr[6] == 255u && cmpr[7] == 255u, "CMPR c0>c1 code 1 is opaque blue");
    check(cmpr[8] > 150u && cmpr[10] > 70u && cmpr[11] == 255u, "CMPR c0>c1 code 2 interpolates 2/3 c0 + 1/3 c1");
    // Pixel (4, 0) in sub-block 1 has code 3 -> fully transparent (0, 0, 0, 0)
    const size_t px4 = 4u * 4u;
    check(cmpr[px4 + 0u] == 0u && cmpr[px4 + 1u] == 0u && cmpr[px4 + 2u] == 0u && cmpr[px4 + 3u] == 0u,
          "CMPR c0<c1 code 3 decodes to fully transparent RGBA(0,0,0,0)");
    // Pixel (0, 4) in sub-block 2 has c0==c1 and code 3 -> fully transparent (0, 0, 0, 0)
    const size_t px04 = (4u * 8u + 0u) * 4u;
    check(cmpr[px04 + 0u] == 0u && cmpr[px04 + 1u] == 0u && cmpr[px04 + 2u] == 0u && cmpr[px04 + 3u] == 0u,
          "CMPR c0==c1 code 3 decodes to fully transparent RGBA(0,0,0,0)");
    // Pixel (1, 4) in sub-block 2 has c0==c1 and code 2 -> opaque white (255,255,255,255)
    const size_t px14 = (4u * 8u + 1u) * 4u;
    check(cmpr[px14 + 0u] == 255u && cmpr[px14 + 1u] == 255u && cmpr[px14 + 2u] == 255u && cmpr[px14 + 3u] == 255u,
          "CMPR c0==c1 code 2 averages to opaque white");
}

void test_non_aligned_dimensions_and_mes_eff() {
    using namespace vj;
    using namespace vj::runtime;

    // 1. 44x368 (*mes.eff dialogue bitmap dimensions: 44 is NOT multiple of 8, 368 = 46*8)
    const size_t mes_i4_sz = gc_texture_byte_size(44u, 368u, GX_TF_I4);
    check(mes_i4_sz == 6u * 46u * 32u, "44x368 I4 byte size aligns to 6x46 tiles (8832 bytes)");
    std::vector<uint8_t> mes_i4(mes_i4_sz, 0x00u);
    // Write bright pixel at (43, 367) = last valid pixel in rightmost/bottommost partial tile (tc=5, tr=45, px=3, py=7)
    const size_t last_tile_off = (45u * 6u + 5u) * 32u + 7u * 4u + 1u; // px=2..3 byte
    mes_i4[last_tile_off] = 0x0Fu; // px=3 -> 0xFF
    const auto mes_out = decode_gc_texture_rgba8({44u, 368u, GX_TF_I4, mes_i4, {}, 0u});
    const size_t last_px = (367u * 44u + 43u) * 4u;
    check(mes_out.size() == 44u * 368u * 4u && mes_out[last_px + 0u] == 255u && mes_out[last_px + 3u] == 255u,
          "44x368 *mes.eff I4 decodes rightmost partial tile (43,367) accurately");

    // 2. 24x24 CMPR (3x3 tiles of 8x8) and 24x24 CI8 (3x6 tiles of 8x4)
    check(gc_texture_byte_size(24u, 24u, GX_TF_CMPR) == 9u * 32u, "24x24 CMPR byte size == 288 bytes");
    std::vector<uint8_t> cmpr24(288u, 0u);
    const auto cmpr24_out = decode_gc_texture_rgba8({24u, 24u, GX_TF_CMPR, cmpr24, {}, 0u});
    check(cmpr24_out.size() == 24u * 24u * 4u, "24x24 CMPR decodes cleanly");

    // 3. Odd dimensions (7x5, 13x9, 1x1) across ALL 11 GX formats
    const uint32_t all_formats[11] = {
        GX_TF_I4, GX_TF_I8, GX_TF_IA4, GX_TF_IA8,
        GX_TF_RGB565, GX_TF_RGB5A3, GX_TF_RGBA8,
        GX_TF_C4, GX_TF_C8, GX_TF_C14X2, GX_TF_CMPR
    };
    const std::array<uint8_t, 6> odd_tlut = {0x80u, 0x00u, 0xFFu, 0xFFu, 0x7Cu, 0x00u};
    const uint16_t dims[3][2] = {{1u, 1u}, {7u, 5u}, {13u, 9u}};
    bool all_odd_ok = true;
    for (const auto& d : dims) {
        for (uint32_t fmt : all_formats) {
            const size_t sz = gc_texture_byte_size(d[0], d[1], fmt);
            if (sz == 0u) { all_odd_ok = false; break; }
            std::vector<uint8_t> raw(sz, 0x5Au);
            const auto out = decode_gc_texture_rgba8({d[0], d[1], fmt, raw, odd_tlut, 2u});
            if (out.size() != static_cast<size_t>(d[0]) * static_cast<size_t>(d[1]) * 4u) {
                all_odd_ok = false;
                break;
            }
        }
    }
    check(all_odd_ok, "All 11 GX formats decode odd dimensions (1x1, 7x5, 13x9) safely with exact output size");

    // 4. Odd-width CMPR (5x5 -> tile 0x0 spans sub-block 0..3 partially)
    std::vector<uint8_t> cmpr5(32u, 0u);
    // Sub-block 3 (x=4..7, y=4..7 -> only pixel (4,4) is inside 5x5): c0=green 0x07E0 > c1=0x0000, all code 0
    cmpr5[24] = 0x07u; cmpr5[25] = 0xE0u;
    const auto cmpr5_out = decode_gc_texture_rgba8({5u, 5u, GX_TF_CMPR, cmpr5, {}, 0u});
    const size_t px44 = (4u * 5u + 4u) * 4u;
    check(cmpr5_out.size() == 5u * 5u * 4u && cmpr5_out[px44 + 1u] == 255u && cmpr5_out[px44 + 3u] == 255u,
          "5x5 odd CMPR decodes clipped bottom-right sub-block pixel (4,4) accurately");
}

void test_bounds_safety_and_lru_cache() {
    using namespace vj;
    using namespace vj::runtime;

    // Invalid dimensions & unsupported format return empty cleanly
    check(decode_gc_texture_rgba8({0u, 8u, GX_TF_I8, {}, {}, 0u}).empty(), "Zero width safely rejected");
    check(decode_gc_texture_rgba8({2048u, 8u, GX_TF_I8, {}, {}, 0u}).empty(), "Oversized width > 1024 safely rejected");
    check(decode_gc_texture_rgba8({8u, 8u, 0xFFu, {}, {}, 0u}).empty(), "Unknown GX format safely rejected");

    // Empty / 1-byte truncated input buffers must decode safely without out-of-bounds reads
    const auto safe_empty = decode_gc_texture_rgba8({13u, 9u, GX_TF_RGBA8, {}, {}, 0u});
    check(safe_empty.size() == 13u * 9u * 4u && safe_empty[0] == 0u,
          "Empty texture span decodes safely to zeroed RGBA8");
    const std::array<uint8_t, 2> short_buf = {0xFFu, 0x00u};
    const auto safe_short = decode_gc_texture_rgba8({8u, 8u, GX_TF_I4, short_buf, {}, 0u});
    check(safe_short.size() == 8u * 8u * 4u && safe_short[0] == 255u,
          "Truncated texture span decodes safely with zero-fill");

    // Odd-byte TLUT span (3 bytes -> only entry 0 is valid, entry 1 triggers fallback)
    const std::array<uint8_t, 3> odd_len_tlut = {0xF8u, 0x00u, 0xAAu};
    std::vector<uint8_t> ci8_odd(32u, 1u);
    ci8_odd[0] = 0u;
    const auto ci8_odd_out = decode_gc_texture_rgba8({8u, 4u, GX_TF_C8, ci8_odd, odd_len_tlut, 1u});
    check(ci8_odd_out[0] == 255u && ci8_odd_out[1] == 0u && ci8_odd_out[4] == 1u && ci8_odd_out[7] == 255u,
          "Odd-length TLUT prevents 1-byte overread on partial tail entry");

    // Paletted helper & hash sensitivity checks
    check(gc_texture_is_paletted(GX_TF_C4) && gc_texture_is_paletted(GX_TF_C8) && gc_texture_is_paletted(GX_TF_C14X2),
          "gc_texture_is_paletted identifies C4/C8/C14X2");
    check(!gc_texture_is_paletted(GX_TF_CMPR) && gc_texture_max_tlut_bytes(GX_TF_C8) == 512u,
          "Non-paletted formats ignore TLUT and C8 max TLUT is 512 bytes");

    std::vector<uint8_t> d1(32u, 0x11u);
    const std::array<uint8_t, 4> dummy_tlut = {0x12u, 0x34u, 0x56u, 0x78u};
    const uint64_t h_nonpal_a = compute_gc_texture_content_hash({8u, 4u, GX_TF_I8, d1, {}, 0u});
    const uint64_t h_nonpal_b = compute_gc_texture_content_hash({8u, 4u, GX_TF_I8, d1, dummy_tlut, 2u});
    check(h_nonpal_a == h_nonpal_b, "Non-paletted content hash ignores irrelevant TLUT data/format");

    const uint64_t h_pal_a = compute_gc_texture_content_hash({8u, 4u, GX_TF_C8, d1, dummy_tlut, 1u});
    const uint64_t h_pal_b = compute_gc_texture_content_hash({8u, 4u, GX_TF_C8, d1, dummy_tlut, 2u});
    check(h_pal_a != h_pal_b, "Paletted content hash distinguishes TLUT format changes");

    // FNV-1a content-hash LRU cache hit / miss / eviction verification
    GcTextureDecodeCache cache(2u);
    std::vector<uint8_t> d2(32u, 0x22u);
    std::vector<uint8_t> d3(32u, 0x33u);

    uint64_t h1a = 0ull, h1b = 0ull;
    const auto* p1 = cache.get_or_decode({8u, 4u, GX_TF_I8, d1, {}, 0u}, &h1a);
    const auto* p1_hit = cache.get_or_decode({8u, 4u, GX_TF_I8, d1, {}, 0u}, &h1b);
    check(p1 != nullptr && p1 == p1_hit && h1a == h1b, "Content-hash cache hits on identical texture");

    (void)cache.get_or_decode({8u, 4u, GX_TF_I8, d2, {}, 0u});
    (void)cache.get_or_decode({8u, 4u, GX_TF_I8, d3, {}, 0u}); // Evicts oldest (d1)
    const GcTextureCacheStats st = cache.stats();
    check(st.entry_count == 2u && st.hits == 1ull && st.misses == 3ull && st.evictions == 1ull,
          "LRU cache enforces capacity limit and tracks hits/misses/evictions");
}

} // namespace

int main() {
    test_intensity_and_color_formats();
    test_paletted_and_cmpr_formats();
    test_non_aligned_dimensions_and_mes_eff();
    test_bounds_safety_and_lru_cache();

    std::printf("[test_gc_texture_decoders] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
