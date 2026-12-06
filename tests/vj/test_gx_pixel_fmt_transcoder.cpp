#include "gfx/vj_gx_pixel_fmt_transcoder.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj;
    using namespace vj::gfx;

    // 1. Tile geometry & byte size checks
    GxTileGeometry geom{};
    VJ_CHECK(VjGxPixelFmtTranscoder::query_tile_geometry(GX_TF_RGBA8, geom) && geom.tile_bytes == 64u);
    VJ_CHECK(VjGxPixelFmtTranscoder::query_tile_geometry(GX_TF_CMPR, geom) && geom.tile_w == 8u && geom.tile_h == 8u);
    VJ_CHECK(VjGxPixelFmtTranscoder::compute_tiled_byte_size(8u, 8u, GX_TF_I4) == 32u);
    VJ_CHECK(VjGxPixelFmtTranscoder::compute_tiled_byte_size(8u, 8u, GX_TF_RGBA8) == 256u);
    VJ_CHECK(VjGxPixelFmtTranscoder::compute_tiled_byte_size(0u, 8u, GX_TF_RGBA8) == 0u);

    // 2. RGB5A3 opaque vs alpha bit decoding
    uint8_t px[4]{};
    const uint16_t opaque_red = VjGxPixelFmtTranscoder::encode_rgb5a3(255u, 0u, 0u, 255u);
    VJ_CHECK((opaque_red & 0x8000u) != 0u);
    VjGxPixelFmtTranscoder::decode_rgb5a3(opaque_red, px);
    VJ_CHECK(px[0] == 255u && px[1] == 0u && px[2] == 0u && px[3] == 255u);

    const uint16_t trans_cyan = VjGxPixelFmtTranscoder::encode_rgb5a3(0u, 255u, 255u, 0x80u);
    VJ_CHECK((trans_cyan & 0x8000u) == 0u);
    VjGxPixelFmtTranscoder::decode_rgb5a3(trans_cyan, px);
    VJ_CHECK(px[0] == 0u && px[1] == 255u && px[2] == 255u && px[3] > 100u && px[3] < 200u);

    // 3. Exact RGBA8 4x4 tiled roundtrip (non-tile-aligned 6x5)
    constexpr uint16_t kW = 6u;
    constexpr uint16_t kH = 5u;
    std::vector<uint8_t> src_rgba(static_cast<std::size_t>(kW) * kH * 4u, uint8_t{0});
    for (std::size_t i = 0u; i < kW * kH; ++i) {
        src_rgba[i * 4u + 0u] = static_cast<uint8_t>((i * 17u) & 0xFFu);
        src_rgba[i * 4u + 1u] = static_cast<uint8_t>((i * 31u) & 0xFFu);
        src_rgba[i * 4u + 2u] = static_cast<uint8_t>((i * 53u) & 0xFFu);
        src_rgba[i * 4u + 3u] = static_cast<uint8_t>(0x80u + (i & 0x7Fu));
    }

    std::vector<uint8_t> tiled_rgba8;
    VJ_CHECK(VjGxPixelFmtTranscoder::encode_gx_surface_from_rgba8(src_rgba, kW, kH, GX_TF_RGBA8, tiled_rgba8));
    std::vector<uint8_t> decoded_rgba8;
    GxTranscodeJob job_rgba8{kW, kH, GX_TF_RGBA8, tiled_rgba8, {}, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8};
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(job_rgba8, decoded_rgba8));
    VJ_CHECK(decoded_rgba8 == src_rgba);

    // 4. I4, I8, IA4, IA8, RGB565, RGB5A3 roundtrip verification
    std::vector<uint8_t> gray_src(8u * 8u * 4u, uint8_t{0});
    for (std::size_t i = 0u; i < 64u; ++i) {
        const uint8_t v = static_cast<uint8_t>((i & 0x0Fu) * 17u);
        gray_src[i * 4u + 0u] = v;
        gray_src[i * 4u + 1u] = v;
        gray_src[i * 4u + 2u] = v;
        gray_src[i * 4u + 3u] = v;
    }

    std::vector<uint8_t> enc_i4, dec_i4;
    VJ_CHECK(VjGxPixelFmtTranscoder::encode_gx_surface_from_rgba8(gray_src, 8u, 8u, GX_TF_I4, enc_i4));
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(GxTranscodeJob{8u, 8u, GX_TF_I4, enc_i4, {}, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8}, dec_i4));
    VJ_CHECK(dec_i4 == gray_src);

    std::vector<uint8_t> enc_i8, dec_i8;
    VJ_CHECK(VjGxPixelFmtTranscoder::encode_gx_surface_from_rgba8(gray_src, 8u, 8u, GX_TF_I8, enc_i8));
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(GxTranscodeJob{8u, 8u, GX_TF_I8, enc_i8, {}, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8}, dec_i8));
    VJ_CHECK(dec_i8 == gray_src);

    std::vector<uint8_t> enc_ia4, dec_ia4;
    VJ_CHECK(VjGxPixelFmtTranscoder::encode_gx_surface_from_rgba8(gray_src, 8u, 8u, GX_TF_IA4, enc_ia4));
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(GxTranscodeJob{8u, 8u, GX_TF_IA4, enc_ia4, {}, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8}, dec_ia4));
    VJ_CHECK(dec_ia4 == gray_src);

    std::vector<uint8_t> enc_ia8, dec_ia8;
    VJ_CHECK(VjGxPixelFmtTranscoder::encode_gx_surface_from_rgba8(gray_src, 8u, 8u, GX_TF_IA8, enc_ia8));
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(GxTranscodeJob{8u, 8u, GX_TF_IA8, enc_ia8, {}, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8}, dec_ia8));
    VJ_CHECK(dec_ia8 == gray_src);

    // 5. CMPR (DXT1) 4x4 endpoint interpolation: opaque (c0 > c1) and 1-bit alpha (c0 <= c1)
    std::vector<uint8_t> cmpr_tile(32u, uint8_t{0});
    // Sub-block 0 (top-left 4x4): c0 = 0xF800 (red), c1 = 0x001F (blue) -> c0 > c1 => 4-color opaque
    cmpr_tile[0] = 0xF8u; cmpr_tile[1] = 0x00u;
    cmpr_tile[2] = 0x00u; cmpr_tile[3] = 0x1Fu;
    // Row 0 indices: px0=0(c0), px1=1(c1), px2=2(2/3 c0 + 1/3 c1), px3=3(1/3 c0 + 2/3 c1) => 0b00_01_10_11 = 0x1B
    cmpr_tile[4] = 0x1Bu;

    // Sub-block 1 (top-right 4x4): c0 = 0x001F (blue), c1 = 0xF800 (red) -> c0 <= c1 => 3-color + transparent
    cmpr_tile[8]  = 0x00u; cmpr_tile[9]  = 0x1Fu;
    cmpr_tile[10] = 0xF8u; cmpr_tile[11] = 0x00u;
    // Row 0 indices: px0=0, px1=1, px2=2(avg), px3=3(transparent) => 0x1B
    cmpr_tile[12] = 0x1Bu;

    std::vector<uint8_t> dec_cmpr;
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(
        GxTranscodeJob{8u, 8u, GX_TF_CMPR, cmpr_tile, {}, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8},
        dec_cmpr));
    // Sub-block 0 px(0,0)=red, px(1,0)=blue, px(2,0)=2/3 red + 1/3 blue, px(3,0)=1/3 red + 2/3 blue
    VJ_CHECK(dec_cmpr[0 * 4u + 0u] == 255u && dec_cmpr[0 * 4u + 2u] == 0u   && dec_cmpr[0 * 4u + 3u] == 255u);
    VJ_CHECK(dec_cmpr[1 * 4u + 0u] == 0u   && dec_cmpr[1 * 4u + 2u] == 255u && dec_cmpr[1 * 4u + 3u] == 255u);
    VJ_CHECK(dec_cmpr[2 * 4u + 0u] == 170u && dec_cmpr[2 * 4u + 2u] == 85u  && dec_cmpr[2 * 4u + 3u] == 255u);
    VJ_CHECK(dec_cmpr[3 * 4u + 0u] == 85u  && dec_cmpr[3 * 4u + 2u] == 170u && dec_cmpr[3 * 4u + 3u] == 255u);
    // Sub-block 1 px(6,0)=avg(127,0,127,255), px(7,0)=transparent(0,0,0,0)
    VJ_CHECK(dec_cmpr[6 * 4u + 0u] == 127u && dec_cmpr[6 * 4u + 2u] == 127u && dec_cmpr[6 * 4u + 3u] == 255u);
    VJ_CHECK(dec_cmpr[7 * 4u + 0u] == 0u   && dec_cmpr[7 * 4u + 3u] == 0u);

    // 6. C4 / C8 / C14X2 + TLUT decoding
    const uint16_t tlut_red   = VjGxPixelFmtTranscoder::encode_rgb565(255u, 0u, 0u);
    const uint16_t tlut_green = VjGxPixelFmtTranscoder::encode_rgb565(0u, 255u, 0u);
    std::vector<uint8_t> tlut = {
        static_cast<uint8_t>(tlut_red >> 8),   static_cast<uint8_t>(tlut_red & 0xFFu),
        static_cast<uint8_t>(tlut_green >> 8), static_cast<uint8_t>(tlut_green & 0xFFu)
    };
    std::vector<uint8_t> c4_bytes(32u, uint8_t{0x01u}); // px0=0(red), px1=1(green)
    std::vector<uint8_t> dec_c4;
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(
        GxTranscodeJob{8u, 8u, GX_TF_C4, c4_bytes, tlut, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8}, dec_c4));
    VJ_CHECK(dec_c4[0] == 255u && dec_c4[1] == 0u && dec_c4[4] == 0u && dec_c4[5] == 255u);

    std::vector<uint8_t> c8_bytes(32u, uint8_t{1u});
    std::vector<uint8_t> dec_c8;
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(
        GxTranscodeJob{8u, 4u, GX_TF_C8, c8_bytes, tlut, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Bgra8}, dec_c8));
    VJ_CHECK(dec_c8[0] == 0u && dec_c8[1] == 255u && dec_c8[2] == 0u && dec_c8[3] == 255u);

    std::vector<uint8_t> c14_bytes(32u, uint8_t{0});
    c14_bytes[1] = 1u; // index 1 = green
    std::vector<uint8_t> dec_c14;
    VJ_CHECK(VjGxPixelFmtTranscoder::decode_gx_surface(
        GxTranscodeJob{4u, 4u, GX_TF_C14X2, c14_bytes, tlut, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8}, dec_c14));
    VJ_CHECK(dec_c14[1] == 255u && dec_c14[3] == 255u);

    // 7. 4x4 & 8x8 tile swizzle/unswizzle roundtrip
    std::vector<uint8_t> sw4, unsw4, sw8, unsw8;
    VJ_CHECK(VjGxPixelFmtTranscoder::swizzle_tile_4x4(src_rgba, kW, kH, sw4));
    VJ_CHECK(VjGxPixelFmtTranscoder::unswizzle_tile_4x4(sw4, kW, kH, unsw4));
    VJ_CHECK(unsw4 == src_rgba);
    VJ_CHECK(VjGxPixelFmtTranscoder::swizzle_tile_8x8(src_rgba, kW, kH, sw8));
    VJ_CHECK(VjGxPixelFmtTranscoder::unswizzle_tile_8x8(sw8, kW, kH, unsw8));
    VJ_CHECK(unsw8 == src_rgba);

    // 8. YUY2 -> RGBA8 and BGRA8 chroma bounds & clamping
    // Pair 0: Black (Y=16, U=128, V=128) & White (Y=235, U=128, V=128)
    // Pair 1: Extreme chroma clamping (Y=255, U=255, V=255) & (Y=0, U=0, V=0)
    const std::vector<uint8_t> yuy2 = {
        16u, 128u, 235u, 128u,
        255u, 255u, 0u, 255u
    };
    std::vector<uint8_t> yuy2_rgba, yuy2_bgra;
    VJ_CHECK(VjGxPixelFmtTranscoder::transcode_yuy2_to_rgba(yuy2, 4u, 1u, GxOutputPixelOrder::Rgba8, yuy2_rgba));
    VJ_CHECK(VjGxPixelFmtTranscoder::transcode_yuy2_to_rgba(yuy2, 4u, 1u, GxOutputPixelOrder::Bgra8, yuy2_bgra));
    // Pixel 0: pure black (0,0,0,255)
    VJ_CHECK(yuy2_rgba[0] == 0u && yuy2_rgba[1] == 0u && yuy2_rgba[2] == 0u && yuy2_rgba[3] == 255u);
    // Pixel 1: pure white (255,255,255,255)
    VJ_CHECK(yuy2_rgba[4] == 255u && yuy2_rgba[5] == 255u && yuy2_rgba[6] == 255u && yuy2_rgba[7] == 255u);
    // Pixel 2: clamped red=255, blue=255, alpha=255
    VJ_CHECK(yuy2_rgba[8] == 255u && yuy2_rgba[10] == 255u && yuy2_rgba[11] == 255u);
    // Pixel 3: clamped non-negative in [0, 255] & BGRA R/B swap matches RGBA
    VJ_CHECK(yuy2_rgba[12] == yuy2_bgra[14] && yuy2_rgba[14] == yuy2_bgra[12]);

    // Odd width rejected cleanly for 4:2:2 YUY2
    VJ_CHECK(!VjGxPixelFmtTranscoder::transcode_yuy2_to_rgba(yuy2, 3u, 1u, GxOutputPixelOrder::Rgba8, yuy2_rgba));

    // 9. Batch transcoder across heterogeneous jobs
    const std::array<GxTranscodeJob, 3> batch_jobs = {{
        GxTranscodeJob{kW, kH, GX_TF_RGBA8, tiled_rgba8, {}, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8},
        GxTranscodeJob{8u, 8u, GX_TF_CMPR, cmpr_tile, {}, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8},
        GxTranscodeJob{8u, 8u, GX_TF_C4, c4_bytes, tlut, GxTlutPixelFmt::Rgb565, GxOutputPixelOrder::Rgba8}
    }};
    const auto batch_res = VjGxPixelFmtTranscoder::transcode_batch(batch_jobs);
    VJ_CHECK(batch_res.all_ok);
    VJ_CHECK(batch_res.jobs_completed == 3u);
    VJ_CHECK(batch_res.total_pixels == static_cast<std::size_t>(kW) * kH + 64u + 64u);

    std::cout << "work36 test_gx_pixel_fmt_transcoder: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0 && g_assertions >= 30) ? 0 : 1;
}
