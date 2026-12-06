#include "runtime/vj_h4m_yuv_planar_decoder.hpp"

#include <cstdlib>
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

void test_bt601_color_accuracy() {
    using namespace vj::runtime;
    uint8_t rgba[4]{};

    // BT.601 Limited Black: Y=16, U=128, V=128 -> (0,0,0,255)
    VjH4mYuvPlanarDecoder::yuv_to_rgba8(16u, 128u, 128u, H4mYuvRange::Bt601Limited, rgba);
    CHECK(rgba[0] == 0u && rgba[1] == 0u && rgba[2] == 0u && rgba[3] == 255u);

    // BT.601 Limited White: Y=235, U=128, V=128 -> (255,255,255,255)
    VjH4mYuvPlanarDecoder::yuv_to_rgba8(235u, 128u, 128u, H4mYuvRange::Bt601Limited, rgba);
    CHECK(rgba[0] == 255u && rgba[1] == 255u && rgba[2] == 255u && rgba[3] == 255u);

    // BT.601 Limited Pure Red: Y=81, U=90, V=240 -> (~255, ~0, ~0, 255)
    VjH4mYuvPlanarDecoder::yuv_to_rgba8(81u, 90u, 240u, H4mYuvRange::Bt601Limited, rgba);
    CHECK(rgba[0] >= 252u);
    CHECK(rgba[1] <= 3u);
    CHECK(rgba[2] <= 3u);
    CHECK(rgba[3] == 255u);

    // BT.601 Full Black (0,128,128) & White (255,128,128)
    VjH4mYuvPlanarDecoder::yuv_to_rgba8(0u, 128u, 128u, H4mYuvRange::Bt601Full, rgba);
    CHECK(rgba[0] == 0u && rgba[1] == 0u && rgba[2] == 0u);
    VjH4mYuvPlanarDecoder::yuv_to_rgba8(255u, 128u, 128u, H4mYuvRange::Bt601Full, rgba);
    CHECK(rgba[0] == 255u && rgba[1] == 255u && rgba[2] == 255u);
}

void test_odd_dimensions_yuy2_and_4x3_mask() {
    using namespace vj::runtime;

    // Odd-dimension 5x3 planar YUV420 (chroma plane is 3x2 = 6 bytes)
    std::vector<uint8_t> y_plane(15u, uint8_t{235u});
    std::vector<uint8_t> u_plane(6u, uint8_t{128u});
    std::vector<uint8_t> v_plane(6u, uint8_t{128u});
    y_plane[0] = 16u; // top-left black

    H4mYuvPlanarFrame f{5u, 3u, H4mYuvRange::Bt601Limited, y_plane, u_plane, v_plane};

    std::vector<uint8_t> rgba8;
    const auto r_rgba = VjH4mYuvPlanarDecoder::convert_to_rgba8(f, rgba8, 1920u, 1080u);
    CHECK(r_rgba.ok);
    CHECK(r_rgba.width == 5u && r_rgba.height == 3u);
    CHECK(rgba8.size() == 5u * 3u * 4u);
    CHECK(rgba8[0] == 0u && rgba8[1] == 0u && rgba8[2] == 0u && rgba8[3] == 255u);
    CHECK(rgba8[4] == 255u && rgba8[5] == 255u && rgba8[6] == 255u);

    // Strict 4:3 pillarbox on 1920x1080 -> 1440x1080 centered at x=240
    CHECK(r_rgba.fmv_mask.strict_4x3_pillarboxed);
    CHECK(!r_rgba.fmv_mask.strict_4x3_letterboxed);
    CHECK(r_rgba.fmv_mask.viewport_w == 1440u);
    CHECK(r_rgba.fmv_mask.viewport_h == 1080u);
    CHECK(r_rgba.fmv_mask.viewport_x == 240u && r_rgba.fmv_mask.viewport_y == 0u);

    // YUY2 packing rounds odd width 5 up to 6 (stride = 12 bytes, 4-byte aligned)
    std::vector<uint8_t> yuy2;
    const auto r_yuy2 = VjH4mYuvPlanarDecoder::convert_to_yuy2_xfb(f, yuy2, 1280u, 960u);
    CHECK(r_yuy2.ok);
    CHECK(r_yuy2.width == 6u && r_yuy2.height == 3u);
    CHECK(r_yuy2.yuy2_stride_bytes == 12u);
    CHECK((r_yuy2.yuy2_stride_bytes % 4u) == 0u);
    CHECK(yuy2.size() == 36u);
    CHECK(yuy2[0] == 16u && yuy2[1] == 128u && yuy2[2] == 235u && yuy2[3] == 128u);
    // Exact 4:3 target needs no pillarbox or letterbox
    CHECK(!r_yuy2.fmv_mask.strict_4x3_pillarboxed && !r_yuy2.fmv_mask.strict_4x3_letterboxed);

    // Undersized chroma plane rejected cleanly
    H4mYuvPlanarFrame bad{5u, 3u, H4mYuvRange::Bt601Limited, y_plane, std::span<const uint8_t>(u_plane.data(), 2u), v_plane};
    CHECK(!VjH4mYuvPlanarDecoder::convert_to_rgba8(bad, rgba8).ok);
    CHECK(!VjH4mYuvPlanarDecoder::convert_to_yuy2_xfb(bad, yuy2).ok);
}

} // namespace

int main() {
    test_bt601_color_accuracy();
    test_odd_dimensions_yuy2_and_4x3_mask();

    std::cout << "VjH4mYuvPlanarDecoder tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
