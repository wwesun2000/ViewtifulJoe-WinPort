#include "vj_vfx_screentone_pass.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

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

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_slow_zoom_sprockets_and_widescreen_layout() {
    vj::gfx::VjVfxScreentonePass fx;
    vj::gfx::VfxToneInputFlags slow_zoom{};
    slow_zoom.slow_active = true;
    slow_zoom.zoom_active = true;

    for (int i = 0; i < 15; ++i) {
        fx.step_frame(slow_zoom, 1.0f / 60.0f);
    }
    const auto u = fx.uniforms();
    VJ_EXPECT(std::fabs(u.slow_weight - 1.0f) < 1e-4f);
    VJ_EXPECT(std::fabs(u.zoom_weight - 1.0f) < 1e-4f);
    VJ_EXPECT(u.vignette_strength > 0.6f);
    VJ_EXPECT(u.halftone_dot_density > 40.0f);
    VJ_EXPECT(u.letterbox_frac > 0.10f);
    VJ_EXPECT((u.active_flag_bits & 0x05u) == 0x05u);

    // 16:9 (1920x1080) & 21:9 (2560x1080) sprocket safe-zone generation
    const auto lay169 = fx.compute_sprocket_layout(1920u, 1080u);
    const auto lay219 = fx.compute_sprocket_layout(2560u, 1080u);
    VJ_EXPECT(lay169.left_strip_width >= 24u);
    VJ_EXPECT(lay169.right_strip_x + lay169.right_strip_width == 1920u);
    VJ_EXPECT(lay169.top_letterbox_h > 100u && lay169.bottom_letterbox_h == lay169.top_letterbox_h);
    VJ_EXPECT(lay169.sprocket_holes_y >= 6u);
    VJ_EXPECT(lay219.right_strip_x + lay219.right_strip_width == 2560u);
    VJ_EXPECT(lay219.left_strip_width == lay169.left_strip_width);
}

void test_mach_afterimage_ring_and_burnout_desaturation() {
    vj::gfx::VjVfxScreentonePass fx;
    vj::gfx::VfxToneInputFlags mach{};
    mach.mach_speed_active = true;

    for (int i = 0; i < 6; ++i) {
        mach.hero_pos_x = static_cast<float>(i) * 10.0f;
        fx.step_frame(mach, 1.0f / 60.0f);
    }
    VJ_EXPECT(fx.uniforms().active_ghost_count == 6u);
    VJ_EXPECT(fx.uniforms().afterimage_alpha > 0.5f);
    VJ_EXPECT(fx.uniforms().tint_r > 1.05f);

    // Stop Mach Speed and let afterimage ring decay completely to 0
    vj::gfx::VfxToneInputFlags neutral{};
    for (int i = 0; i < 30; ++i) {
        fx.step_frame(neutral, 1.0f / 60.0f);
    }
    VJ_EXPECT(fx.uniforms().active_ghost_count == 0u);
    VJ_EXPECT(std::fabs(fx.uniforms().afterimage_alpha) < 1e-5f);

    // Engage Burnout -> fades desaturation smoothly to 1.0 and suppresses Slow/Mach/Zoom
    vj::gfx::VfxToneInputFlags burnout{};
    burnout.burnout_active = true;
    burnout.slow_active    = true; // suppressed during burnout
    const auto mid = fx.step_frame(burnout, 0.1f);
    VJ_EXPECT(mid.burnout_desat > 0.2f && mid.burnout_desat < 0.8f);
    VJ_EXPECT(mid.slow_weight == 0.0f);

    for (int i = 0; i < 20; ++i) {
        fx.step_frame(burnout, 0.05f);
    }
    VJ_EXPECT(std::fabs(fx.uniforms().burnout_desat - 1.0f) < 1e-4f);

    // Full burnout desaturation converts saturated red (1, 0, 0) to pure greyscale (R == G == B)
    const auto grey = fx.evaluate_pixel_rgb(1.0f, 0.0f, 0.0f);
    VJ_EXPECT(std::fabs(grey[0] - grey[1]) < 1e-5f);
    VJ_EXPECT(std::fabs(grey[1] - grey[2]) < 1e-5f);
    VJ_EXPECT(std::fabs(grey[0] - 0.299f) < 1e-4f);
}

} // namespace

int main() {
    test_slow_zoom_sprockets_and_widescreen_layout();
    test_mach_afterimage_ring_and_burnout_desaturation();

    
    // Additional edge-case assertions: zero-dt stability, combined Slow+Zoom+Mach, and reset idempotency
    {
        vj::gfx::VjVfxScreentonePass pass_edge{};
        vj::gfx::VfxToneInputFlags flags{};
        flags.slow_active = true;
        flags.mach_speed_active = true;
        flags.zoom_active = true;
        flags.hero_pos_x = 120.0f;
        flags.hero_pos_y = 64.0f;
        const auto u0 = pass_edge.step_frame(flags, 0.0f);
        VJ_EXPECT(u0.slow_weight >= 0.0f);
        VJ_EXPECT(u0.mach_weight >= 0.0f);
        VJ_EXPECT(u0.zoom_weight >= 0.0f);
        const auto u1 = pass_edge.step_frame(flags, 1.0f / 60.0f);
        VJ_EXPECT(u1.slow_weight > 0.0f);
        VJ_EXPECT(u1.zoom_weight > 0.0f);
        pass_edge.reset();
        const auto u_rst = pass_edge.step_frame(vj::gfx::VfxToneInputFlags{}, 1.0f / 60.0f);
        VJ_EXPECT(u_rst.slow_weight == 0.0f);
        VJ_EXPECT(u_rst.zoom_weight == 0.0f);
    }
    std::cout << "test_vfx_screentone_pass: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
