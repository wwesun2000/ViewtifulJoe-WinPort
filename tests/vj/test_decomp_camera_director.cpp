#include "vj_decomp_camera_director.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace vj::decompiled;

namespace {

bool approx_eq(float a, float b, float eps = 1e-3f) noexcept {
    return std::fabs(a - b) <= eps;
}

void test_zoom_in_spotlight_fov_tightening() {
    CameraDirectorConfig cfg{};
    cfg.aspect_preset = CameraAspectPreset::Widescreen16x9;
    ArenaCameraBounds bounds{-100.0f, 100.0f, 0.0f, 24.0f, 0.5f};

    CameraDirectorModel cam(cfg, bounds);
    assert(approx_eq(cam.current_fovy_deg(), 50.0f));

    // Engage Zoom-In for 60 frames -> converges smoothly from 50 deg toward 28 deg
    CameraFrameOutput last{};
    for (int i = 0; i < 60; ++i) {
        last = cam.step_frame(CameraFrameInput{0.0f, 2.0f, 0.0f, 1, true, false, 0.0f});
    }
    assert(last.fovy_deg < 28.05f && last.fovy_deg >= 27.99f);
    assert(last.spotlight_vignette > 0.99f);
    assert(last.camera_z < 12.1f);

    // Release Zoom-In for 60 frames -> smoothly returns toward 50 deg
    for (int i = 0; i < 60; ++i) {
        last = cam.step_frame(CameraFrameInput{0.0f, 2.0f, 0.0f, 1, false, false, 0.0f});
    }
    assert(last.fovy_deg > 49.95f && last.fovy_deg <= 50.01f);
    assert(last.spotlight_vignette < 0.01f);
}

void test_widescreen_16x9_and_21x9_horizontal_world_clamp() {
    ArenaCameraBounds wide_arena{-50.0f, 50.0f, 0.0f, 20.0f, 0.5f};

    // 16:9 clamp at far left and far right edges
    CameraDirectorConfig cfg16{};
    cfg16.aspect_preset = CameraAspectPreset::Widescreen16x9;
    CameraDirectorModel cam16(cfg16, wide_arena);

    CameraFrameOutput left_out{};
    for (int i = 0; i < 90; ++i) {
        left_out = cam16.step_frame(CameraFrameInput{-48.0f, 2.0f, -6.0f, -1, false, false, 0.0f});
    }
    assert(left_out.clamped_left);
    assert(!left_out.ultrawide_center_locked);
    assert(left_out.visible_left_x >= wide_arena.left_x + wide_arena.edge_safe_margin - 1e-3f);

    CameraFrameOutput right_out{};
    for (int i = 0; i < 120; ++i) {
        right_out = cam16.step_frame(CameraFrameInput{48.0f, 2.0f, 6.0f, 1, false, false, 0.0f});
    }
    assert(right_out.clamped_right);
    assert(right_out.visible_right_x <= wide_arena.right_x - wide_arena.edge_safe_margin + 1e-3f);

    // 21:9 ultrawide in a narrow arena -> locks cleanly to arena midpoint without jittering past walls
    ArenaCameraBounds narrow_arena{-15.0f, 15.0f, 0.0f, 20.0f, 0.5f};
    CameraDirectorConfig cfg21{};
    cfg21.aspect_preset = CameraAspectPreset::Ultrawide21x9;
    CameraDirectorModel cam21(cfg21, narrow_arena);

    const auto u_out = cam21.step_frame(CameraFrameInput{12.0f, 2.0f, 4.0f, 1, false, false, 0.0f});
    assert(u_out.ultrawide_center_locked);
    assert(approx_eq(u_out.camera_x, 0.0f));
    assert(approx_eq(u_out.aspect_ratio, 21.0f / 9.0f));
}

void test_look_ahead_and_hit_stop_shake_decay() {
    CameraDirectorConfig cfg{};
    cfg.aspect_preset = CameraAspectPreset::Widescreen16x9;
    ArenaCameraBounds arena{-120.0f, 120.0f, 0.0f, 24.0f, 0.5f};
    CameraDirectorModel cam(cfg, arena);

    // Move right -> smooth positive look-ahead
    CameraFrameOutput moved{};
    for (int i = 0; i < 45; ++i) {
        moved = cam.step_frame(CameraFrameInput{10.0f, 2.0f, 4.0f, 1, false, false, 0.0f});
    }
    assert(moved.camera_x > 13.0f);

    // Trigger hit-stop shake (amplitude 1.0, 5 hit-stop frames)
    cam.trigger_hit_stop_shake(1.0f, 5u);
    const float pre_hit_stop_fovy = cam.current_fovy_deg();

    // During hit-stop frames, Zoom-In request is frozen and shake remains at full amplitude
    for (int i = 0; i < 5; ++i) {
        const auto hs = cam.step_frame(CameraFrameInput{10.0f, 2.0f, 4.0f, 1, true, false, 0.0f});
        assert(hs.in_hit_stop);
        assert(approx_eq(hs.fovy_deg, pre_hit_stop_fovy));
    }
    assert(cam.hit_stop_frames_remaining() == 0u);

    // After hit-stop, shake decays smoothly to 0
    float prev_amp = cam.current_shake_amplitude();
    assert(prev_amp > 0.9f);
    for (int i = 0; i < 80; ++i) {
        const auto post = cam.step_frame(CameraFrameInput{10.0f, 2.0f, 0.0f, 1, false, false, 0.0f});
        assert(!post.in_hit_stop);
        assert(cam.current_shake_amplitude() <= prev_amp);
        prev_amp = cam.current_shake_amplitude();
    }
    assert(cam.current_shake_amplitude() == 0.0f);
}

} // namespace

int main() {
    test_zoom_in_spotlight_fov_tightening();
    test_widescreen_16x9_and_21x9_horizontal_world_clamp();
    test_look_ahead_and_hit_stop_shake_decay();
    std::cout << "test_decomp_camera_director PASSED (3/3 suites)\n";
    return 0;
}
