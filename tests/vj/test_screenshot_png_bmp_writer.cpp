#include "../../src/gfx/vj_screenshot_png_bmp_writer.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

std::vector<uint8_t> read_all_bytes(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) {
        return {};
    }
    std::vector<uint8_t> data(
        (std::istreambuf_iterator<char>(ifs)),
        std::istreambuf_iterator<char>()
    );
    ifs.close();
    return data;
}

} // namespace

int main() {
    using namespace vj::gfx;

    // 3x2 RGBA8 synthetic image (odd width tests 24-bit BMP 4-byte row padding!)
    const uint32_t w = 3u;
    const uint32_t h = 2u;
    const std::vector<uint8_t> rgba{
        255u,   0u,   0u, 255u,   0u, 255u,   0u, 255u,   0u,   0u, 255u, 255u,
        255u, 255u,   0u, 255u,   0u, 255u, 255u, 255u, 255u,   0u, 255u, 255u
    };
    const std::vector<uint8_t> bgra{
          0u,   0u, 255u, 255u,   0u, 255u,   0u, 255u, 255u,   0u,   0u, 255u,
          0u, 255u, 255u, 255u, 255u, 255u,   0u, 255u, 255u,   0u, 255u, 255u
    };

    std::string err;

    // 1. Validation rejections
    std::vector<uint8_t> dummy;
    VJ_CHECK(!VjScreenshotPngBmpWriter::encode_png(0u, 2u, ShotWriterPixelFormat::Rgba8, rgba, dummy, err));
    VJ_CHECK(!err.empty());
    VJ_CHECK(!VjScreenshotPngBmpWriter::encode_bmp(3u, 2u, ShotWriterPixelFormat::Rgba8, ShotWriterBmpDepth::Bpp24, {}, dummy, err));

    // 2. PNG encoding & CRC32 verification (RGBA8 and BGRA8 must produce identical PNGs!)
    std::vector<uint8_t> png_from_rgba;
    std::vector<uint8_t> png_from_bgra;
    VJ_CHECK(VjScreenshotPngBmpWriter::encode_png(w, h, ShotWriterPixelFormat::Rgba8, rgba, png_from_rgba, err));
    VJ_CHECK(VjScreenshotPngBmpWriter::encode_png(w, h, ShotWriterPixelFormat::Bgra8, bgra, png_from_bgra, err));
    VJ_CHECK(png_from_rgba == png_from_bgra);

    uint32_t dec_w = 0u, dec_h = 0u;
    VJ_CHECK(VjScreenshotPngBmpWriter::verify_png_stream(png_from_rgba, &dec_w, &dec_h));
    VJ_CHECK(dec_w == w);
    VJ_CHECK(dec_h == h);
    VJ_CHECK(png_from_rgba[0u] == 0x89u && png_from_rgba[1u] == 'P' && png_from_rgba[2u] == 'N' && png_from_rgba[3u] == 'G');

    // Corrupting any byte breaks PNG CRC32 check
    std::vector<uint8_t> bad_png = png_from_rgba;
    bad_png[20u] ^= 0x01u;
    VJ_CHECK(!VjScreenshotPngBmpWriter::verify_png_stream(bad_png));

    // 3. BMP 24-bit (row stride = 12 bytes) & 32-bit (row stride = 12 bytes) headers
    std::vector<uint8_t> bmp24_rgba, bmp24_bgra, bmp32;
    VJ_CHECK(VjScreenshotPngBmpWriter::encode_bmp(w, h, ShotWriterPixelFormat::Rgba8, ShotWriterBmpDepth::Bpp24, rgba, bmp24_rgba, err));
    VJ_CHECK(VjScreenshotPngBmpWriter::encode_bmp(w, h, ShotWriterPixelFormat::Bgra8, ShotWriterBmpDepth::Bpp24, bgra, bmp24_bgra, err));
    VJ_CHECK(bmp24_rgba == bmp24_bgra);
    VJ_CHECK(bmp24_rgba.size() == 54u + 12u * 2u);
    VJ_CHECK(bmp24_rgba[0u] == 'B' && bmp24_rgba[1u] == 'M');
    VJ_CHECK(bmp24_rgba[28u] == 24u); // biBitCount = 24
    // Bottom-up row 0 pixel 0 is bottom-left (255,255,0 -> BGR = 0,255,255)
    VJ_CHECK(bmp24_rgba[54u] == 0u && bmp24_rgba[55u] == 255u && bmp24_rgba[56u] == 255u);

    VJ_CHECK(VjScreenshotPngBmpWriter::encode_bmp(w, h, ShotWriterPixelFormat::Rgba8, ShotWriterBmpDepth::Bpp32, rgba, bmp32, err));
    VJ_CHECK(bmp32.size() == 54u + 12u * 2u);
    VJ_CHECK(bmp32[28u] == 32u); // biBitCount = 32
    VJ_CHECK(bmp32[57u] == 255u); // alpha channel preserved

    // 4. Disk file roundtrip in temp_directory_path & clean removal
    const auto png_path = std::filesystem::temp_directory_path() / "vj_test_shot_writer.png";
    const auto bmp_path = std::filesystem::temp_directory_path() / "vj_test_shot_writer.bmp";
    std::error_code ec;
    std::filesystem::remove(png_path, ec);
    std::filesystem::remove(bmp_path, ec);

    VJ_CHECK(VjScreenshotPngBmpWriter::write_png_file(png_path, w, h, ShotWriterPixelFormat::Rgba8, rgba, err));
    VJ_CHECK(VjScreenshotPngBmpWriter::write_bmp_file(bmp_path, w, h, ShotWriterPixelFormat::Bgra8, ShotWriterBmpDepth::Bpp24, bgra, err));

    const auto disk_png = read_all_bytes(png_path);
    const auto disk_bmp = read_all_bytes(bmp_path);
    VJ_CHECK(disk_png == png_from_rgba);
    VJ_CHECK(disk_bmp == bmp24_bgra);
    VJ_CHECK(VjScreenshotPngBmpWriter::verify_png_stream(disk_png));

    std::filesystem::remove(png_path, ec);
    std::filesystem::remove(bmp_path, ec);
    VJ_CHECK(!std::filesystem::exists(png_path, ec));
    VJ_CHECK(!std::filesystem::exists(bmp_path, ec));

    std::cout << "VjScreenshotPngBmpWriter tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
