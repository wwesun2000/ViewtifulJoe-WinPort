#include "vj_hd_texture_pack.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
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
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

void test_dolphin_naming_fingerprint_and_directory_scanner() {
    using namespace vj::gfx;

    // Non-paletted PNG
    const auto n1 = VjHdTexturePack::parse_dolphin_filename("tex1_128x64_0123456789abcdef_14.png");
    VJ_CHECK(n1.valid && n1.width == 128u && n1.height == 64u);
    VJ_CHECK(n1.tex_hash == 0x0123456789ABCDEFull && !n1.has_tlut && n1.gx_format == 14u);
    VJ_CHECK(n1.extension == "png");

    // Paletted DDS with mip level
    const auto n2 = VjHdTexturePack::parse_dolphin_filename("tex1_64x64_abcdef0123456789_1122334455667788_9_mip2.dds");
    VJ_CHECK(n2.valid && n2.has_tlut && n2.tlut_hash == 0x1122334455667788ull);
    VJ_CHECK(n2.gx_format == 9u && n2.mip_level == 2u && n2.extension == "dds");

    // Invalid filenames rejected cleanly
    VJ_CHECK(!VjHdTexturePack::parse_dolphin_filename("readme.txt").valid);
    VJ_CHECK(!VjHdTexturePack::parse_dolphin_filename("tex2_64x64_abcd_6.png").valid);
    VJ_CHECK(!VjHdTexturePack::parse_dolphin_filename("tex1_0x64_abcd_6.png").valid);

    // Fingerprint -> format filename -> create synthetic pack dir -> scan & lookup
    const std::vector<uint8_t> raw_tex  = { 0x10u, 0x20u, 0x30u, 0x40u, 0x55u, 0x66u, 0x77u, 0x88u };
    const std::vector<uint8_t> raw_tlut = { 0xAAu, 0xBBu, 0xCCu, 0xDDu };
    const auto fp = VjHdTexturePack::fingerprint_gc_texture(64u, 64u, 9u, raw_tex, raw_tlut);
    VJ_CHECK(fp.has_tlut && fp.tex_hash != 0u && fp.tlut_hash != 0u);

    DolphinTexNameInfo fmt_info{};
    fmt_info.valid     = true;
    fmt_info.width     = fp.width;
    fmt_info.height    = fp.height;
    fmt_info.tex_hash  = fp.tex_hash;
    fmt_info.tlut_hash = fp.tlut_hash;
    fmt_info.has_tlut  = fp.has_tlut;
    fmt_info.gx_format = fp.gx_format;
    fmt_info.extension = "png";
    const std::string fname = VjHdTexturePack::format_dolphin_filename(fmt_info);

    const auto tmp_dir = std::filesystem::current_path() / "build" / "w72_tmp_pack";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    std::filesystem::create_directories(tmp_dir / "stage1");
    {
        std::ofstream ofs(tmp_dir / "stage1" / fname, std::ios::binary);
        ofs << "PNG_SYNTHETIC_STUB";
        std::ofstream bad(tmp_dir / "stage1" / "notes.txt");
        bad << "ignore me";
    }

    VjHdTexturePack pack;
    const auto rep = pack.scan_directory(tmp_dir);
    VJ_CHECK(rep.ok && rep.indexed_count == 1u && rep.skipped_count == 1u);

    const auto* hit = pack.find_replacement(fp);
    VJ_CHECK(hit != nullptr && hit->info.gx_format == 9u && hit->info.tex_hash == fp.tex_hash);

    std::filesystem::remove_all(tmp_dir, ec);
}

void test_bounded_lru_texture_cache() {
    using namespace vj::gfx;

    // 4 KiB byte budget: fits two 2 KiB RGBA8 textures (32x16x4 = 2048 bytes each)
    VjHdTextureCache cache(4096u);

    auto make_tex = [](uint64_t key, uint32_t w, uint32_t h, uint8_t fill) {
        HdTextureSurface s{};
        s.lookup_key = key;
        s.width      = w;
        s.height     = h;
        s.rgba8.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, fill);
        return s;
    };

    VJ_CHECK(cache.put(make_tex(1u, 32u, 16u, 0x11u)));
    VJ_CHECK(cache.put(make_tex(2u, 32u, 16u, 0x22u)));
    VJ_CHECK(cache.stats().used_bytes == 4096u && cache.stats().evictions == 0u);

    // Touch key 1 so key 2 becomes LRU
    const auto* s1 = cache.get(1u);
    VJ_CHECK(s1 != nullptr && s1->rgba8[0] == 0x11u);

    // Insert key 3 -> must evict key 2, keeping key 1 and key 3 within 4096-byte budget
    VJ_CHECK(cache.put(make_tex(3u, 32u, 16u, 0x33u)));
    VJ_CHECK(cache.stats().used_bytes == 4096u && cache.stats().evictions == 1u);
    VJ_CHECK(cache.get(2u) == nullptr);
    VJ_CHECK(cache.get(1u) != nullptr);
    VJ_CHECK(cache.get(3u) != nullptr);

    // Oversized single texture (8 KiB > 4 KiB budget) rejected cleanly
    VJ_CHECK(!cache.put(make_tex(99u, 64u, 32u, 0x99u)));
    VJ_CHECK(cache.stats().rejected == 1u);
}

} // namespace

int main() {
    test_dolphin_naming_fingerprint_and_directory_scanner();
    test_bounded_lru_texture_cache();

    std::cout << "test_hd_texture_pack: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
