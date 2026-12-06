#include "vj_vfx_film_overlay.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>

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

void test_widescreen_full_coverage_and_sprocket_uv_scaling() {
    using namespace vj::gfx;

    const std::array<VfxViewport, 3u> viewports = {
        VfxViewport{ 640u,  480u,  VfxAspectMode::Ratio4x3 },
        VfxViewport{ 1920u, 1080u, VfxAspectMode::Ratio16x9 },
        VfxViewport{ 2560u, 1080u, VfxAspectMode::Ratio21x9 }
    };

    float prev_sprocket_u = 0.0f;
    for (const auto& vp : viewports) {
        VfxOverlayInput in{};
        in.vfx_bitmask    = kVfxBitSlow;
        in.viewport       = vp;
        in.slow_intensity = 1.0f;
        in.frame_counter  = 10u;

        const auto plan = VjVfxFilmOverlayComposer::compose(in);
        // Zero exposed side gaps beyond 4:3 bounds on every aspect ratio
        VJ_CHECK(plan.covers_full_ndc_width);
        VJ_CHECK(plan.min_covered_ndc_x <= -1.0f);
        VJ_CHECK(plan.max_covered_ndc_x >= 1.0f);
        VJ_CHECK(plan.quads.size() == 3u); // Tint + Top Sprocket + Bottom Sprocket

        for (const auto& q : plan.quads) {
            VJ_CHECK(std::abs(q.verts[0].ndc_x - (-1.0f)) < 1e-5f);
            VJ_CHECK(std::abs(q.verts[1].ndc_x - 1.0f) < 1e-5f);
        }

        // Sprocket UV repeat scales monotonically with aspect ratio so holes never stretch
        VJ_CHECK(plan.grade.sprocket_uv_repeat_x > prev_sprocket_u);
        prev_sprocket_u = plan.grade.sprocket_uv_repeat_x;

        // Golden pixel assertion at far-left ultrawide edge (sx = 0.01) inside top sprocket band (sy = 0.02)
        const auto edge_px = VjVfxFilmOverlayComposer::evaluate_pixel_rgba(plan, 0.01f, 0.02f, { 0.8f, 0.8f, 0.8f });
        VJ_CHECK(edge_px[0] < 0.15f && edge_px[1] < 0.15f && edge_px[2] < 0.15f);

        // Center pixel receives warm sepia shift (R > B)
        const auto center_px = VjVfxFilmOverlayComposer::evaluate_pixel_rgba(plan, 0.5f, 0.5f, { 0.5f, 0.5f, 0.5f });
        VJ_CHECK(center_px[0] > center_px[2]);
    }
}

void test_mach_speed_and_zoom_circular_spotlight() {
    using namespace vj::gfx;

    // Mach Speed + Zoom combined on 21:9 ultrawide
    VfxOverlayInput in{};
    in.vfx_bitmask    = kVfxBitMachSpeed | kVfxBitZoom;
    in.viewport       = VfxViewport{ 3440u, 1440u, VfxAspectMode::Ratio21x9 };
    in.mach_intensity = 0.9f;
    in.zoom_intensity = 1.0f;
    in.zoom_focus_x   = 0.5f;
    in.zoom_focus_y   = 0.5f;

    const auto plan = VjVfxFilmOverlayComposer::compose(in);
    VJ_CHECK(plan.covers_full_ndc_width);
    VJ_CHECK(plan.quads.size() == 2u);
    VJ_CHECK(plan.quads[0].layer == VfxQuadLayer::MachSpeedLines && plan.quads[0].additive_blend);
    VJ_CHECK(plan.quads[1].layer == VfxQuadLayer::ZoomSpotlightMask && !plan.quads[1].additive_blend);

    // Aspect-compensated spotlight radius: radius_x * aspect == radius_y
    VJ_CHECK(std::abs(plan.grade.spotlight_radius_x * kBaseAspect21x9 - plan.grade.spotlight_radius_y) < 1e-5f);

    // Center pixel is warm-boosted and brighter than far ultrawide edge pixel
    const std::array<float, 3> neutral = { 0.4f, 0.4f, 0.4f };
    const auto center_px = VjVfxFilmOverlayComposer::evaluate_pixel_rgba(plan, 0.5f, 0.5f, neutral);
    const auto edge_px   = VjVfxFilmOverlayComposer::evaluate_pixel_rgba(plan, 0.02f, 0.5f, neutral);
    VJ_CHECK(center_px[0] > neutral[0]);
    VJ_CHECK(center_px[0] > edge_px[0]);
    VJ_CHECK(edge_px[0] < center_px[0] * 0.65f);

    // Inactive VFX produces zero quads and identity passthrough
    VfxOverlayInput off{};
    off.vfx_bitmask = kVfxBitNone;
    const auto off_plan = VjVfxFilmOverlayComposer::compose(off);
    VJ_CHECK(off_plan.quads.empty());
    const auto pass_px = VjVfxFilmOverlayComposer::evaluate_pixel_rgba(off_plan, 0.25f, 0.75f, { 0.3f, 0.6f, 0.9f });
    VJ_CHECK(std::abs(pass_px[0] - 0.3f) < 1e-6f && std::abs(pass_px[2] - 0.9f) < 1e-6f);
}

} // namespace

int main() {
    test_widescreen_full_coverage_and_sprocket_uv_scaling();
    test_mach_speed_and_zoom_circular_spotlight();

    std::cout << "test_vfx_film_overlay: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
