#include "runtime/vj_gc_banner_bnr_parser.hpp"

#include <cstring>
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

void write_be16_at(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
    buf[off] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
}

void write_str_at(std::vector<uint8_t>& buf, size_t off, const char* s) {
    const size_t n = std::strlen(s);
    std::memcpy(buf.data() + off, s, n);
}

void test_bnr1_and_rgb5a3_decode() {
    using namespace vj::runtime;

    // Pixel decode unit checks: opaque red (0xFC00) and translucent green (0x40F0 -> A=4, G=15)
    uint8_t rgba[4]{};
    VjGcBannerBnrParser::decode_rgb5a3_pixel(0xFC00u, rgba);
    CHECK(rgba[0] == 255u && rgba[1] == 0u && rgba[2] == 0u && rgba[3] == 255u);

    VjGcBannerBnrParser::decode_rgb5a3_pixel(0x40F0u, rgba);
    CHECK(rgba[0] == 0u && rgba[1] == 255u && rgba[2] == 0u && rgba[3] == 146u);

    // Construct synthetic BNR1 buffer
    std::vector<uint8_t> bnr1(kGcBnr1TotalBytes, uint8_t{0u});
    std::memcpy(bnr1.data(), "BNR1", 4u);

    // Tile (0,0), pixel (0,0) = opaque red (0xFC00)
    write_be16_at(bnr1, kGcBnrPixelOffset + 0u, 0xFC00u);
    // Tile (0,0), pixel (1,0) = translucent blue (0x000F -> A=0, B=255)
    write_be16_at(bnr1, kGcBnrPixelOffset + 2u, 0x000Fu);
    // Tile (1,0) starts at offset 32 (4x4x2); pixel (4,0) = opaque white (0xFFFF)
    write_be16_at(bnr1, kGcBnrPixelOffset + 32u, 0xFFFFu);

    write_str_at(bnr1, kGcBnrMetaOffset + 0x000u, "Synthetic Hero   ");
    write_str_at(bnr1, kGcBnrMetaOffset + 0x020u, "CleanRoom Dev");
    write_str_at(bnr1, kGcBnrMetaOffset + 0x040u, "Synthetic Hero DX");
    write_str_at(bnr1, kGcBnrMetaOffset + 0x080u, "CleanRoom Studio");
    write_str_at(bnr1, kGcBnrMetaOffset + 0x0C0u, "Test banner description.\n");

    const auto parsed = VjGcBannerBnrParser::parse(bnr1);
    CHECK(parsed.status == GcBnrParseStatus::Ok);
    CHECK(parsed.format == GcBnrFormat::Bnr1);
    CHECK(parsed.width == 96u && parsed.height == 32u);
    CHECK(parsed.rgba8_pixels.size() == 96u * 32u * 4u);
    CHECK(parsed.languages.size() == 1u);

    // Verify (0,0) red, (1,0) translucent blue, (4,0) white
    CHECK(parsed.rgba8_pixels[0] == 255u && parsed.rgba8_pixels[3] == 255u);
    CHECK(parsed.rgba8_pixels[6] == 255u && parsed.rgba8_pixels[7] == 0u);
    const size_t p4_off = 4u * 4u;
    CHECK(parsed.rgba8_pixels[p4_off] == 255u && parsed.rgba8_pixels[p4_off + 1u] == 255u &&
          parsed.rgba8_pixels[p4_off + 2u] == 255u && parsed.rgba8_pixels[p4_off + 3u] == 255u);

    const auto* meta = parsed.meta_for_language(GcBnrLanguage::English);
    CHECK(meta != nullptr);
    CHECK(meta->short_title == "Synthetic Hero");
    CHECK(meta->short_maker == "CleanRoom Dev");
    CHECK(meta->long_title == "Synthetic Hero DX");
    CHECK(meta->long_maker == "CleanRoom Studio");
    CHECK(meta->description == "Test banner description.");
    // Fallback for other language queries on BNR1 returns entry 0
    CHECK(parsed.meta_for_language(GcBnrLanguage::French) == meta);
}

void test_bnr2_languages_and_corrupt_guards() {
    using namespace vj::runtime;
    std::vector<uint8_t> bnr2(kGcBnr2TotalBytes, uint8_t{0u});
    std::memcpy(bnr2.data(), "BNR2", 4u);
    const char* titles[6] = {"Title EN", "Titel DE", "Titre FR", "Titulo ES", "Titolo IT", "Titel NL"};
    for (size_t i = 0u; i < 6u; ++i) {
        write_str_at(bnr2, kGcBnrMetaOffset + i * kGcBnrMetaEntryBytes, titles[i]);
    }

    const auto p2 = VjGcBannerBnrParser::parse(bnr2);
    CHECK(p2.status == GcBnrParseStatus::Ok);
    CHECK(p2.format == GcBnrFormat::Bnr2);
    CHECK(p2.languages.size() == 6u);
    CHECK(p2.meta_for_language(GcBnrLanguage::English)->short_title == "Title EN");
    CHECK(p2.meta_for_language(GcBnrLanguage::German)->short_title == "Titel DE");
    CHECK(p2.meta_for_language(GcBnrLanguage::French)->short_title == "Titre FR");
    CHECK(p2.meta_for_language(GcBnrLanguage::Dutch)->short_title == "Titel NL");

    // Corrupt magic
    std::vector<uint8_t> bad_magic = bnr2;
    bad_magic[0] = 'X';
    CHECK(VjGcBannerBnrParser::parse(bad_magic).status == GcBnrParseStatus::InvalidMagic);

    // Truncated BNR2 buffer (only BNR1 size)
    CHECK(VjGcBannerBnrParser::parse(std::span<const uint8_t>(bnr2.data(), kGcBnr1TotalBytes)).status ==
          GcBnrParseStatus::BufferTooSmall);

    // Empty buffer
    CHECK(VjGcBannerBnrParser::parse({}).status == GcBnrParseStatus::BufferTooSmall);
}

} // namespace

int main() {
    test_bnr1_and_rgb5a3_decode();
    test_bnr2_languages_and_corrupt_guards();

    std::cout << "VjGcBannerBnrParser tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
