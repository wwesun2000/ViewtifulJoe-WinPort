#include "runtime/vj_tpl_mip_atlas_unpacker.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void push_be16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void push_be32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void write_be32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    b[off + 2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
}

void test_synthetic_cmpr_ci8_rgba8_tpl_and_mipmaps() {
    using namespace vj::runtime;

    // Build a 3-texture synthetic TPL:
    // Tex 0: 8x8 RGBA8 with 2 mip levels (8x8 + 4x4)
    // Tex 1: 8x4 CI8 with RGB565 palette (2 entries: red, blue)
    // Tex 2: 8x8 CMPR (single 8x8 macro-tile = 32 bytes, all solid green)
    std::vector<uint8_t> tpl;
    push_be32(tpl, kTplMipMagic);
    push_be32(tpl, 3u);   // 3 textures
    push_be32(tpl, 12u);  // image table offset

    const size_t table_pos = tpl.size();
    for (int i = 0; i < 6; ++i) push_be32(tpl, 0u); // 3 * (tex_hdr, pal_hdr)

    // --- Tex 0 Header (RGBA8, 8x8, max_lod=1 -> 2 mips) ---
    const uint32_t th0 = static_cast<uint32_t>(tpl.size());
    push_be16(tpl, 8u); // height
    push_be16(tpl, 8u); // width
    push_be32(tpl, static_cast<uint32_t>(TplMipTexFormat::Rgba8));
    const size_t th0_data_patch = tpl.size();
    push_be32(tpl, 0u); // data_off
    for (int i = 0; i < 5; ++i) push_be32(tpl, 0u);
    tpl.push_back(0u); // edge_lod
    tpl.push_back(0u); // min_lod
    tpl.push_back(1u); // max_lod -> 2 mips (8x8, 4x4)
    tpl.push_back(0u);

    // --- Tex 1 Header (CI8, 8x4, 1 mip) + Palette Header ---
    const uint32_t th1 = static_cast<uint32_t>(tpl.size());
    push_be16(tpl, 4u); // height
    push_be16(tpl, 8u); // width
    push_be32(tpl, static_cast<uint32_t>(TplMipTexFormat::Ci8));
    const size_t th1_data_patch = tpl.size();
    push_be32(tpl, 0u);
    for (int i = 0; i < 5; ++i) push_be32(tpl, 0u);
    tpl.push_back(0u); tpl.push_back(0u); tpl.push_back(0u); tpl.push_back(0u);

    const uint32_t ph1 = static_cast<uint32_t>(tpl.size());
    push_be16(tpl, 2u); // 2 palette entries
    tpl.push_back(0u); tpl.push_back(0u);
    push_be32(tpl, static_cast<uint32_t>(TplMipPalFormat::Rgb565));
    const size_t ph1_data_patch = tpl.size();
    push_be32(tpl, 0u);

    // --- Tex 2 Header (CMPR, 8x8, 1 mip) ---
    const uint32_t th2 = static_cast<uint32_t>(tpl.size());
    push_be16(tpl, 8u);
    push_be16(tpl, 8u);
    push_be32(tpl, static_cast<uint32_t>(TplMipTexFormat::Cmpr));
    const size_t th2_data_patch = tpl.size();
    push_be32(tpl, 0u);
    for (int i = 0; i < 5; ++i) push_be32(tpl, 0u);
    tpl.push_back(0u); tpl.push_back(0u); tpl.push_back(0u); tpl.push_back(0u);

    // Patch table
    write_be32(tpl, table_pos + 0u, th0);
    write_be32(tpl, table_pos + 4u, 0u);
    write_be32(tpl, table_pos + 8u, th1);
    write_be32(tpl, table_pos + 12u, ph1);
    write_be32(tpl, table_pos + 16u, th2);
    write_be32(tpl, table_pos + 20u, 0u);

    // Tex 0 data: 8x8 RGBA8 (4 tiles * 64B = 256B) + 4x4 RGBA8 (1 tile * 64B = 64B)
    write_be32(tpl, th0_data_patch, static_cast<uint32_t>(tpl.size()));
    const size_t tex0_mip0_start = tpl.size();
    tpl.resize(tpl.size() + 256u + 64u, uint8_t{0u});
    // Set pixel (0,0) in mip0 tile 0: A=0xFF, R=0xAA, G=0xBB, B=0xCC
    tpl[tex0_mip0_start + 0u] = 0xFFu;
    tpl[tex0_mip0_start + 1u] = 0xAAu;
    tpl[tex0_mip0_start + 32u] = 0xBBu;
    tpl[tex0_mip0_start + 33u] = 0xCCu;
    // Set pixel (0,0) in mip1 tile 0: A=0x80, R=0x11, G=0x22, B=0x33
    tpl[tex0_mip0_start + 256u + 0u] = 0x80u;
    tpl[tex0_mip0_start + 256u + 1u] = 0x11u;
    tpl[tex0_mip0_start + 256u + 32u] = 0x22u;
    tpl[tex0_mip0_start + 256u + 33u] = 0x33u;

    // Tex 1 palette data: entry 0 = RGB565 red (0xF800), entry 1 = RGB565 blue (0x001F)
    write_be32(tpl, ph1_data_patch, static_cast<uint32_t>(tpl.size()));
    push_be16(tpl, 0xF800u);
    push_be16(tpl, 0x001Fu);

    // Tex 1 pixel data (8x4 = 32 bytes): alternating 0 and 1
    write_be32(tpl, th1_data_patch, static_cast<uint32_t>(tpl.size()));
    for (int i = 0; i < 32; ++i) {
        tpl.push_back(static_cast<uint8_t>(i & 1));
    }

    // Tex 2 CMPR data (8x8 = 4 sub-blocks * 8B = 32B): c0 = green (0x07E0), c1 = black (0x0000), indices = 0 (all c0)
    write_be32(tpl, th2_data_patch, static_cast<uint32_t>(tpl.size()));
    for (int sub = 0; sub < 4; ++sub) {
        push_be16(tpl, 0x07E0u);
        push_be16(tpl, 0x0000u);
        push_be32(tpl, 0x00000000u);
    }

    const auto res = VjTplMipAtlasUnpacker::unpack(tpl);
    CHECK(res.status == TplMipStatus::Ok);
    CHECK(res.texture_count == 3u && res.textures.size() == 3u);

    // Verify Tex 0 (RGBA8 + mipmap dimension halving)
    const auto& t0 = res.textures[0];
    CHECK(t0.width == 8u && t0.height == 8u);
    CHECK(t0.mips.size() == 2u);
    CHECK(t0.mips[0].width == 8u && t0.mips[0].height == 8u && t0.mips[0].source_bytes == 256u);
    CHECK(t0.mips[1].width == 4u && t0.mips[1].height == 4u && t0.mips[1].source_bytes == 64u);
    CHECK(t0.mips[0].rgba8[0] == 0xAAu && t0.mips[0].rgba8[1] == 0xBBu &&
          t0.mips[0].rgba8[2] == 0xCCu && t0.mips[0].rgba8[3] == 0xFFu);
    CHECK(t0.mips[1].rgba8[0] == 0x11u && t0.mips[1].rgba8[1] == 0x22u &&
          t0.mips[1].rgba8[2] == 0x33u && t0.mips[1].rgba8[3] == 0x80u);

    // Verify Tex 1 (CI8 + TLUT)
    const auto& t1 = res.textures[1];
    CHECK(t1.has_palette && t1.palette_entries == 2u);
    CHECK(t1.mips.size() == 1u);
    CHECK(t1.mips[0].rgba8[0] == 255u && t1.mips[0].rgba8[1] == 0u && t1.mips[0].rgba8[2] == 0u); // pixel 0 = red
    CHECK(t1.mips[0].rgba8[4] == 0u && t1.mips[0].rgba8[5] == 0u && t1.mips[0].rgba8[6] == 255u); // pixel 1 = blue

    // Verify Tex 2 (CMPR)
    const auto& t2 = res.textures[2];
    CHECK(t2.mips.size() == 1u && t2.mips[0].source_bytes == 32u);
    CHECK(t2.mips[0].rgba8[0] == 0u && t2.mips[0].rgba8[1] == 255u &&
          t2.mips[0].rgba8[2] == 0u && t2.mips[0].rgba8[3] == 255u);


    // Additional mip-size & missing-palette checks
    CHECK(VjTplMipAtlasUnpacker::compute_mip_byte_size(static_cast<uint32_t>(TplMipTexFormat::Rgba8), 8u, 8u) == 256u);
    CHECK(VjTplMipAtlasUnpacker::compute_mip_byte_size(static_cast<uint32_t>(TplMipTexFormat::Rgba8), 4u, 4u) == 64u);
    CHECK(VjTplMipAtlasUnpacker::compute_mip_byte_size(static_cast<uint32_t>(TplMipTexFormat::Ci8), 8u, 4u) == 32u);
    CHECK(VjTplMipAtlasUnpacker::compute_mip_byte_size(static_cast<uint32_t>(TplMipTexFormat::Cmpr), 8u, 8u) == 32u);
    CHECK(VjTplMipAtlasUnpacker::compute_mip_byte_size(static_cast<uint32_t>(TplMipTexFormat::Rgb565), 4u, 4u) == 32u);
    CHECK(VjTplMipAtlasUnpacker::compute_mip_byte_size(static_cast<uint32_t>(TplMipTexFormat::Rgb5a3), 4u, 4u) == 32u);
    CHECK(VjTplMipAtlasUnpacker::compute_mip_byte_size(static_cast<uint32_t>(TplMipTexFormat::Cmpr), 0u, 8u) == 0u);
    CHECK(t0.format == static_cast<uint32_t>(TplMipTexFormat::Rgba8));
    CHECK(t1.format == static_cast<uint32_t>(TplMipTexFormat::Ci8));
    CHECK(t2.format == static_cast<uint32_t>(TplMipTexFormat::Cmpr));
    CHECK(t2.mips[0].rgba8.size() == 8u * 8u * 4u);
    CHECK(t1.mips[0].rgba8.size() == 8u * 4u * 4u);

    // Bad magic & truncated buffer guards
    std::vector<uint8_t> bad = tpl;
    bad[0] = 0xFFu;
    CHECK(VjTplMipAtlasUnpacker::unpack(bad).status == TplMipStatus::InvalidMagic);
    CHECK(VjTplMipAtlasUnpacker::unpack(std::span<const uint8_t>(tpl.data(), 8u)).status ==
          TplMipStatus::BufferTooSmall);
    CHECK(VjTplMipAtlasUnpacker::unpack(std::span<const uint8_t>(tpl.data(), tpl.size() - 10u)).status ==
          TplMipStatus::OutOfBoundsOffset);
}

} // namespace

int main() {
    test_synthetic_cmpr_ci8_rgba8_tpl_and_mipmaps();

    std::cout << "VjTplMipAtlasUnpacker tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
