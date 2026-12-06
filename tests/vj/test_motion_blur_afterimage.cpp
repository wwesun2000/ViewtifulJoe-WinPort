#include "../../src/gfx/vj_motion_blur_afterimage.hpp"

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

    VjMotionBlurAfterimage fx;

    // 1. Mach Speed spawns crimson ghost trail & decays older slots
    fx.step_frame(MotionTrailVfxMode::MachSpeed, 10.0f, 5.0f);
    fx.step_frame(MotionTrailVfxMode::MachSpeed, 20.0f, 5.0f);
    fx.step_frame(MotionTrailVfxMode::MachSpeed, 30.0f, 5.0f);

    const auto ghosts = fx.active_ghosts();
    VJ_CHECK(ghosts.size() == 3u);
    VJ_CHECK(std::fabs(ghosts[0].world_x - 10.0f) < 1e-4f);
    VJ_CHECK(std::fabs(ghosts[2].world_x - 30.0f) < 1e-4f);
    VJ_CHECK(ghosts[2].alpha > ghosts[0].alpha);
    VJ_CHECK(ghosts[2].tint_r == 1.0f && ghosts[2].tint_g < 0.25f);

    // 2. Slow decays ghosts slower than Normal
    const float alpha_before_slow = ghosts[2].alpha;
    fx.step_frame(MotionTrailVfxMode::Slow, 35.0f, 5.0f);
    const auto after_slow = fx.active_ghosts();
    const float slow_drop = alpha_before_slow - after_slow.back().alpha;
    VJ_CHECK(std::fabs(slow_drop - VjMotionBlurAfterimage::kDecayRateSlow) < 1e-4f);

    const float alpha_before_norm = after_slow.back().alpha;
    fx.step_frame(MotionTrailVfxMode::Normal, 35.0f, 5.0f);
    const auto after_norm = fx.active_ghosts();
    const float norm_drop = alpha_before_norm - after_norm.back().alpha;
    VJ_CHECK(std::fabs(norm_drop - VjMotionBlurAfterimage::kDecayRateNormal) < 1e-4f);
    VJ_CHECK(slow_drop < norm_drop);

    // 3. Pause freeze retention
    const auto snap_before_pause = fx.active_ghosts();
    const float phase_before_pause = fx.stats().speedline_phase;
    fx.set_paused(true);
    VJ_CHECK(fx.is_paused());
    fx.step_frame(MotionTrailVfxMode::MachZoom, 99.0f, 99.0f);
    fx.step_frame(MotionTrailVfxMode::Normal, 99.0f, 99.0f);
    const auto snap_during_pause = fx.active_ghosts();
    VJ_CHECK(snap_during_pause.size() == snap_before_pause.size());
    VJ_CHECK(std::fabs(snap_during_pause.back().alpha - snap_before_pause.back().alpha) < 1e-6f);
    VJ_CHECK(std::fabs(fx.stats().speedline_phase - phase_before_pause) < 1e-6f);
    fx.set_paused(false);

    // 4. Radial comic speedlines aspect symmetry across 4:3, 16:9, 21:9
    VJ_CHECK(fx.build_zoom_speedlines(MotionTrailVfxMode::Normal, 1280u, 720u, 16u).empty());

    const auto rays_4x3  = fx.build_zoom_speedlines(MotionTrailVfxMode::ZoomIn, 640u,  480u,  16u);
    const auto rays_16x9 = fx.build_zoom_speedlines(MotionTrailVfxMode::ZoomIn, 1280u, 720u,  16u);
    const auto rays_21x9 = fx.build_zoom_speedlines(MotionTrailVfxMode::MachZoom, 2560u, 1080u, 16u);

    VJ_CHECK(rays_4x3.size() == 16u);
    VJ_CHECK(rays_16x9.size() == 16u);
    VJ_CHECK(rays_21x9.size() == 16u);

    // Opposite rays (i and i + N/2) must be perfectly symmetric around screen center (0, 0)
    VJ_CHECK(std::fabs(rays_16x9[0].outer_ndc_x + rays_16x9[8].outer_ndc_x) < 1e-4f);
    VJ_CHECK(std::fabs(rays_16x9[0].outer_ndc_y + rays_16x9[8].outer_ndc_y) < 1e-4f);
    VJ_CHECK(std::fabs(rays_21x9[2].inner_ndc_x + rays_21x9[10].inner_ndc_x) < 1e-4f);
    VJ_CHECK(std::fabs(rays_21x9[2].inner_ndc_y + rays_21x9[10].inner_ndc_y) < 1e-4f);

    // Pixel-space horizontal radius equals vertical radius (no horizontal stretching!)
    const float px_rx_16x9 = std::fabs(rays_16x9[0].outer_ndc_x) * (1280.0f * 0.5f);
    const float px_ry_16x9 = std::fabs(rays_16x9[4].outer_ndc_y) * (720.0f * 0.5f);
    VJ_CHECK(std::fabs(px_rx_16x9 - px_ry_16x9) < 0.5f);

    const float px_rx_21x9 = std::fabs(rays_21x9[0].outer_ndc_x) * (2560.0f * 0.5f);
    const float px_ry_21x9 = std::fabs(rays_21x9[4].outer_ndc_y) * (1080.0f * 0.5f);
    VJ_CHECK(std::fabs(px_rx_21x9 - px_ry_21x9) < 0.5f);

    VJ_CHECK(rays_21x9[0].alpha > rays_16x9[0].alpha);

    // Step enough Normal frames so all ghosts expire cleanly
    for (int i = 0; i < 10; ++i) {
        fx.step_frame(MotionTrailVfxMode::Normal, 0.0f, 0.0f);
    }
    VJ_CHECK(fx.stats().active_ghost_count == 0u);
    VJ_CHECK(fx.stats().ghosts_expired == 3ull);

    fx.reset();
    VJ_CHECK(fx.stats().ghosts_spawned == 0ull);

    std::cout << "VjMotionBlurAfterimage tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
