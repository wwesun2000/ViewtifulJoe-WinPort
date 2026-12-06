#include "../../src/decompiled/vj_recomp_v11_hot_hvqm4_yuv.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

bool near_u8(uint8_t a, uint8_t b, int tol = 4) {
    return std::abs(static_cast<int>(a) - static_cast<int>(b)) <= tol;
}

void test_idct_dc_and_ac() {
    // Pure DC = 400 -> 400 / 8 + 128 = 178 everywhere
    int16_t coeffs[64]{};
    coeffs[0] = 400;
    uint8_t px[64]{};
    vj::VjV11HotHvqm4Yuv::idct_8x8_block(coeffs, px);
    for (int i = 0; i < 64; ++i) {
        assert(near_u8(px[i], 178u, 1));
    }

    // Add horizontal AC gradient (u=1) -> left side brighter than right side
    coeffs[1] = 200;
    vj::VjV11HotHvqm4Yuv::idct_8x8_block(coeffs, px);
    assert(px[0] > px[7]);
    assert(px[0] == px[56]); // uniform vertically
}

void test_bt601_colors_and_odd_dimensions() {
    vj::VjV11HotHvqm4Yuv conv;
    struct ColorCase { uint8_t y, u, v, r, g, b; };
    const ColorCase cases[] = {
        { 16, 128, 128,   0,   0,   0}, // black
        {235, 128, 128, 255, 255, 255}, // white
        { 81,  90, 240, 255,   0,   0}, // red
        {145,  54,  34,   0, 255,   0}, // green
        { 41, 240, 110,   0,   0, 255}, // blue
        {126, 128, 128, 128, 128, 128}, // gray
    };
    for (const auto& c : cases) {
        const uint8_t y_p[4] = {c.y, c.y, c.y, c.y};
        const uint8_t u_p[1] = {c.u};
        const uint8_t v_p[1] = {c.v};
        uint8_t rgba[16]{};
        assert(conv.convert_yuv420_to_rgba8(y_p, 2u, u_p, 1u, v_p, 1u, 2u, 2u, rgba, 8u));
        assert(near_u8(rgba[0], c.r, 5));
        assert(near_u8(rgba[1], c.g, 5));
        assert(near_u8(rgba[2], c.b, 5));
        assert(rgba[3] == 255u);
    }

    // Odd non-multiple-of-8 dimensions (63x45)
    constexpr uint32_t w = 63u, h = 45u;
    constexpr uint32_t cw = (w + 1u) / 2u, ch = (h + 1u) / 2u;
    std::vector<uint8_t> y_buf(w * h, 126u);
    std::vector<uint8_t> u_buf(cw * ch, 128u);
    std::vector<uint8_t> v_buf(cw * ch, 128u);
    std::vector<uint8_t> rgba(w * h * 4u, 0u);
    assert(conv.convert_yuv420_to_rgba8(y_buf.data(), w, u_buf.data(), cw, v_buf.data(), cw, w, h, rgba.data(), w * 4u));
    assert(near_u8(rgba[(h - 1u) * w * 4u + (w - 1u) * 4u], 128u, 3));

    // YUV422 check
    std::vector<uint8_t> u422(cw * h, 128u);
    std::vector<uint8_t> v422(cw * h, 128u);
    assert(conv.convert_yuv422_to_rgba8(y_buf.data(), w, u422.data(), cw, v422.data(), cw, w, h, rgba.data(), w * 4u));
}

void test_640x480_speed_over_200fps_and_pacer() {
    vj::VjV11HotHvqm4Yuv conv;
    constexpr uint32_t w = 640u, h = 480u;
    std::vector<uint8_t> y_buf(w * h, 140u);
    std::vector<uint8_t> u_buf((w / 2u) * (h / 2u), 110u);
    std::vector<uint8_t> v_buf((w / 2u) * (h / 2u), 150u);
    std::vector<uint8_t> rgba(w * h * 4u, 0u);

    constexpr int kFrames = 50;
    const auto t0 = std::chrono::steady_clock::now();
    for (int f = 0; f < kFrames; ++f) {
        assert(conv.convert_yuv420_to_rgba8(y_buf.data(), w, u_buf.data(), w / 2u, v_buf.data(), w / 2u, w, h, rgba.data(), w * 4u));
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double sec = std::chrono::duration<double>(t1 - t0).count();
    const double fps = static_cast<double>(kFrames) / (sec > 1.0e-9 ? sec : 1.0e-9);
    assert(fps > 200.0);

    // Pacer single-Present guard
    vj::VjV11Hvqm4FramePacer pacer(30.0);
    const auto d1 = pacer.step_vi_field(10ull, 34.0);
    assert(d1.should_decode_next_frame && d1.should_present_now);
    const auto d_dup = pacer.step_vi_field(10ull, 34.0);
    assert(!d_dup.should_present_now);
}

} // namespace

int main() {
    test_idct_dc_and_ac();
    test_bt601_colors_and_odd_dimensions();
    test_640x480_speed_over_200fps_and_pacer();
    std::cout << "[PASS] test_recomp_v11_hot_hvqm4_yuv (all 3 suites passed)\n";
    return 0;
}
