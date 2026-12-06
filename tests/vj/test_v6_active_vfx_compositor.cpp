#include "../../src/gfx/vj_v6_active_vfx_compositor.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

namespace {

bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

void test_slow_mach_zoom_and_combined_priority() {
    vj::VjV6ActiveVfxConfig cfg{};
    cfg.render_width = 2560u;
    cfg.render_height = 1080u; // 21:9 ultrawide
    vj::VjV6ActiveVfxCompositor comp(cfg);
    assert(comp.is_shadow_mode());

    // Step Slow + Zoom for 0.25s to converge to full weight
    const uint32_t mask_sz = vj::kVjV6VfxBitSlow | vj::kVjV6VfxBitZoomIn | vj::kVjV6VfxBitForestLive;
    const auto out = comp.synthesize_frame(mask_sz, 0.25f, 120ull, vj::VjV6VfxBackend::Vulkan13);
    assert(out.priority_mode == vj::VjV6VfxPriorityMode::SlowPlusZoom);
    assert(approx(out.uniforms.slow_sepia_rgb_weight[3], 1.0f));
    assert(out.uniforms.slow_film_params[0] > 0.09f);
    assert(out.uniforms.slow_film_params[1] > 0.20f);
    assert(approx(out.uniforms.zoom_spotlight_params[0], 1.0f));
    assert(approx(out.uniforms.zoom_spotlight_params[1], cfg.zoom_iris_target_radius));
    // Circular aspect correction matches 2560/1080
    assert(approx(out.uniforms.zoom_spotlight_params[3], 2560.0f / 1080.0f));
    assert(out.viewport_scissor.covers_full_widescreen);
    assert(out.viewport_scissor.scissor_w == 2560u);

    // Mach Speed + Zoom
    comp.reset();
    const uint32_t mask_mz = vj::kVjV6VfxBitMachSpeed | vj::kVjV6VfxBitZoomIn;
    const auto out_m = comp.synthesize_frame(mask_mz, 0.25f, 121ull, vj::VjV6VfxBackend::Direct3D11);
    assert(out_m.priority_mode == vj::VjV6VfxPriorityMode::MachPlusZoom);
    assert(out_m.uniforms.mach_trail_weights[0] > out_m.uniforms.mach_trail_weights[1]);
    assert(out_m.uniforms.mach_trail_weights[1] > out_m.uniforms.mach_trail_weights[2]);
    assert(approx(out_m.uniforms.mach_speedline_params[2], 0.5f));
}

void test_dual_backend_parity() {
    vj::VjV6ActiveVfxConfig cfg{};
    cfg.render_width = 1920u;
    cfg.render_height = 1080u;
    vj::VjV6ActiveVfxCompositor vk_comp(cfg);
    vj::VjV6ActiveVfxCompositor d3d_comp(cfg);

    const uint32_t mask = vj::kVjV6VfxBitSlow | vj::kVjV6VfxBitZoomIn;
    const auto vk_out = vk_comp.synthesize_frame(mask, 0.05f, 55ull, vj::VjV6VfxBackend::Vulkan13);
    const auto d3d_out = d3d_comp.synthesize_frame(mask, 0.05f, 55ull, vj::VjV6VfxBackend::Direct3D11);
    const auto parity = vj::VjV6ActiveVfxCompositor::compare_vulkan_d3d11(vk_out, d3d_out);
    assert(parity.parity_passed);
    assert(parity.max_abs_diff < 1e-6f);
}

} // namespace

int main() {
    test_slow_mach_zoom_and_combined_priority();
    test_dual_backend_parity();
    std::cout << "[PASS] test_v6_active_vfx_compositor (all assertions passed)\n";
    return 0;
}
