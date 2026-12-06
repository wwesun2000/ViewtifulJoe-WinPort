#include "../../src/gfx/vj_v6_widescreen_camera_guard.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

namespace {

bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

void test_hor_plus_scaling_and_shadow_mode() {
    vj::VjV6WidescreenCameraConfig cfg{};
    cfg.target_aspect = vj::kVjV6Aspect16x9;
    vj::VjV6WidescreenCameraGuard guard(cfg);
    assert(guard.is_shadow_mode());

    // Stage 1 forest/boss closeup fovy=30.0 at native 4:3
    auto native_30 = vj::VjV6WidescreenCameraGuard::build_d3d11_perspective(30.0f, vj::kVjV6NativeAspect4x3, 1.0f, 10000.0f);
    const auto saved = native_30;
    const auto res = guard.evaluate_projection(native_30.data(), 0u);

    assert(res.detected_kind == vj::VjV6CameraProjectionKind::Perspective);
    assert(res.shadow_mode_active);
    assert(!res.mutated_in_place);
    assert(native_30 == saved); // Shadow mode never mutates caller buffer
    assert(approx(res.hor_plus_scale, 0.75f));
    assert(approx(res.vertical_fov_deg, 30.0f, 1e-2f));
    assert(res.horizontal_fov_deg > 50.0f);
    assert(res.frustum_cull_margin_factor > 1.33f);

    // Check against direct 16:9 matrix
    const auto direct_16_9 = vj::VjV6WidescreenCameraGuard::build_d3d11_perspective(30.0f, vj::kVjV6Aspect16x9, 1.0f, 10000.0f);
    assert(approx(res.patched_matrix[0], direct_16_9[0], 1e-5f));
    assert(approx(res.patched_matrix[5], direct_16_9[5], 1e-5f));
}

void test_ultrawide_21_9_and_in_place_apply() {
    vj::VjV6WidescreenCameraConfig cfg{};
    cfg.shadow_mode = false;
    cfg.apply_in_place = true;
    cfg.target_aspect = vj::kVjV6Aspect21x9;
    vj::VjV6WidescreenCameraGuard guard(cfg);

    auto native_50 = vj::VjV6WidescreenCameraGuard::build_d3d11_perspective(50.0f, vj::kVjV6NativeAspect4x3, 1.0f, 10000.0f);
    const auto res = guard.evaluate_projection(native_50.data(), 0u);
    assert(res.mutated_in_place);
    assert(approx(native_50[0], res.patched_matrix[0], 1e-6f));
    assert(approx(res.vertical_fov_deg, 50.0f, 1e-2f));
    assert(res.frustum_cull_margin_factor > 1.75f);
}

void test_rule3_ortho_hud_preserved() {
    vj::VjV6WidescreenCameraConfig cfg{};
    cfg.shadow_mode = false;
    cfg.apply_in_place = true;
    cfg.target_aspect = vj::kVjV6Aspect21x9;
    vj::VjV6WidescreenCameraGuard guard(cfg);

    // Standard 512x448 orthographic projection
    std::array<float, 16> ortho = {
        2.0f / 512.0f, 0.0f, 0.0f, -1.0f,
        0.0f, -2.0f / 448.0f, 0.0f, 1.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    const auto saved = ortho;
    const auto res = guard.evaluate_projection(ortho.data(), 1u);
    assert(res.detected_kind == vj::VjV6CameraProjectionKind::Orthographic);
    assert(res.is_2d_hud_preserved);
    assert(!res.mutated_in_place);
    assert(ortho == saved);
}

void test_vulkan_d3d11_parity() {
    vj::VjV6WidescreenCameraConfig cfg{};
    cfg.target_aspect = vj::kVjV6Aspect16x9;
    vj::VjV6WidescreenCameraGuard guard(cfg);

    auto vk_43 = vj::VjV6WidescreenCameraGuard::build_vulkan_perspective(50.0f, vj::kVjV6NativeAspect4x3, 1.0f, 10000.0f);
    auto d3d_43 = vj::VjV6WidescreenCameraGuard::build_d3d11_perspective(50.0f, vj::kVjV6NativeAspect4x3, 1.0f, 10000.0f);

    const auto vk_res = guard.evaluate_projection(vk_43.data(), 0u);
    const auto d3d_res = guard.evaluate_projection(d3d_43.data(), 0u);
    const auto parity = vj::VjV6WidescreenCameraGuard::verify_vulkan_d3d11_parity(vk_res.patched_matrix, d3d_res.patched_matrix);
    assert(parity.parity_passed);
    assert(parity.y_flip_verified);
    assert(parity.max_abs_error < 1e-6f);
}

} // namespace

int main() {
    test_hor_plus_scaling_and_shadow_mode();
    test_ultrawide_21_9_and_in_place_apply();
    test_rule3_ortho_hud_preserved();
    test_vulkan_d3d11_parity();
    std::cout << "[PASS] test_v6_widescreen_camera_guard (all assertions passed)\n";
    return 0;
}
