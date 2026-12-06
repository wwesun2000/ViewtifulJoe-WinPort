#include "../../src/gfx/vj_display_hdr_tonemap.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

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

} // namespace

int main() {
    using namespace vj::gfx;

    // 1. sRGB <-> Linear roundtrip accuracy
    for (float v : {0.0f, 0.02f, 0.25f, 0.5f, 0.85f, 1.0f}) {
        const float lin = VjDisplayHdrTonemap::srgb_to_linear(v);
        const float rt  = VjDisplayHdrTonemap::linear_to_srgb(lin);
        VJ_CHECK(std::fabs(rt - v) < 1e-4f);
    }

    // 2. Black-ink anchor stability (#101014 -> 16/255, 16/255, 20/255)
    const HdrToneRgb comic_ink{16.0f / 255.0f, 16.0f / 255.0f, 20.0f / 255.0f};
    HdrToneCalibration bright_sdr{};
    bright_sdr.requested_space  = HdrToneOutputSpace::SdrSrgb;
    bright_sdr.brightness_bias  = 0.20f;
    bright_sdr.gamma            = 2.6f;
    bright_sdr.black_ink_floor  = 0.08f; // 20/255 = 0.0784 < 0.08 -> anchored!

    VjDisplayHdrTonemap tm(bright_sdr);
    const auto ink_out = tm.map_srgb_pixel(comic_ink);
    VJ_CHECK(std::fabs(ink_out.r - comic_ink.r) < 1e-4f);
    VJ_CHECK(std::fabs(ink_out.g - comic_ink.g) < 1e-4f);
    VJ_CHECK(std::fabs(ink_out.b - comic_ink.b) < 1e-4f);

    // Midtones DO respond to brightness boost
    const HdrToneRgb mid{0.5f, 0.5f, 0.5f};
    const auto mid_out = tm.map_srgb_pixel(mid);
    VJ_CHECK(mid_out.r > mid.r);

    // 3. HDR fallback clamping when display_hdr_ready == false
    HdrToneCalibration hdr_req{};
    hdr_req.requested_space   = HdrToneOutputSpace::Hdr10Pq;
    hdr_req.display_hdr_ready = false;
    hdr_req.paper_white_nits  = 300.0f;
    hdr_req.peak_display_nits = 1000.0f;
    tm.set_calibration(hdr_req);
    VJ_CHECK(tm.active_output_space() == HdrToneOutputSpace::SdrSrgb);
    VJ_CHECK(tm.is_hdr_fallback_active());
    const auto ubo_fb = tm.pack_gpu_ubo();
    VJ_CHECK(ubo_fb.hdr_fallback_used == 1u);
    VJ_CHECK(ubo_fb.active_space == 0u);
    const auto fb_white = tm.map_srgb_pixel({1.0f, 1.0f, 1.0f});
    VJ_CHECK(fb_white.r <= 1.0f && fb_white.g <= 1.0f && fb_white.b <= 1.0f);

    // 4. HDR10 PQ & scRGB active modes + highlight roll-off monotonicity
    hdr_req.display_hdr_ready = true;
    tm.set_calibration(hdr_req);
    VJ_CHECK(tm.active_output_space() == HdrToneOutputSpace::Hdr10Pq);
    VJ_CHECK(!tm.is_hdr_fallback_active());

    float prev_pq = -1.0f;
    for (float x : {0.0f, 0.1f, 0.3f, 0.6f, 0.9f, 1.0f}) {
        const auto pq = tm.map_srgb_pixel({x, x, x});
        VJ_CHECK(pq.r >= prev_pq);
        VJ_CHECK(pq.r <= 1.0f);
        prev_pq = pq.r;
    }

    // scRGB linear output scales above 1.0 (80 nits) for paper white = 300 nits
    hdr_req.requested_space = HdrToneOutputSpace::ScRgbLinear;
    tm.set_calibration(hdr_req);
    const auto sc_white = tm.map_srgb_pixel({1.0f, 1.0f, 1.0f});
    VJ_CHECK(sc_white.r > 1.0f);
    VJ_CHECK(sc_white.r < (hdr_req.peak_display_nits / 80.0f));
    VJ_CHECK(VjDisplayHdrTonemap::space_to_string(HdrToneOutputSpace::Hdr10Pq) == "Hdr10Pq");

    std::cout << "VjDisplayHdrTonemap tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
