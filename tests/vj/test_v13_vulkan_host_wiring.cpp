#include "vj_v13_vulkan_host_wiring.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

namespace {

int g_failures = 0;

void expect_true(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++g_failures;
    }
}

void test_ntsc_pacer_converges_below_16750_us() {
    vj::VjV13VulkanHostWiring host;
    constexpr double kFrameWorkUs = 4000.0;
    constexpr double kOsSleepOvershootUs = 250.0;  // Simulates Windows 16.93ms FIFO drift

    double prev_req = 0.0;
    double prev_act = 0.0;
    double last_total_us = 0.0;

    for (int i = 0; i < 40; ++i) {
        const double wait_us = host.compute_next_wait_us(kFrameWorkUs, prev_req, prev_act);
        const double actual_sleep_us = (wait_us > 0.0) ? (wait_us + kOsSleepOvershootUs) : 0.0;
        last_total_us = kFrameWorkUs + actual_sleep_us;
        prev_req = wait_us;
        prev_act = actual_sleep_us;
    }

    expect_true(last_total_us < 16750.0, "Paced total frame time must converge below 16.75 ms");
    expect_true(std::fabs(last_total_us - vj::kVjV13NtscFieldPeriodUs) < 15.0,
                "Paced frame time must converge tightly to 16683.33 us");

    for (int i = 0; i < 40; ++i) {
        prev_req = host.compute_next_wait_us(kFrameWorkUs, prev_req, prev_act);
        prev_act = prev_req + 1100.0;
    }
    expect_true(std::fabs(kFrameWorkUs + prev_act - vj::kVjV13NtscFieldPeriodUs) < 15.0,
                "A change in overshoot must not leave a permanent phase bias");

    // NaN / negative inputs must remain safe
    const double nan_wait = host.compute_next_wait_us(
        std::numeric_limits<double>::quiet_NaN(),
        -10.0,
        std::numeric_limits<double>::infinity());
    expect_true(std::isfinite(nan_wait) && nan_wait >= 0.0, "NaN/Inf pacer inputs must sanitize cleanly");
}

void test_hotkeys_and_vfx_guard_coordination() {
    vj::VjV13VulkanHostWiring host(30ull);

    vj::VjV13HostFrameInput in{};
    in.hotkeys.frame_index = 100ull;
    in.hotkeys.key_f5_down = true;
    in.hotkeys.key_f10_down = true;
    in.hotkeys.key_f12_down = true;
    in.hotkeys.selected_slot = 2u;
    in.active_vfx_pass.is_ortho = true;
    in.active_vfx_pass.is_hud_element = false;
    in.active_vfx_pass.vfx_bitmask = vj::kVjV13BitVfxZoom;
    in.active_vfx_pass.gx_tex_format = vj::kVjV13GxTexFmtIA8;
    in.current_fps = 59.94f;
    in.frame_work_us = 3500.0;

    const vj::VjV13HostFrameOutput out1 = host.step_frame(in);
    expect_true(out1.backend == vj::VjV13RenderBackend::Vulkan13, "Primary backend must be Vulkan13");
    expect_true(out1.hotkey_events.quick_save_requested, "F5 rising edge must request quick save");
    expect_true(out1.hotkey_events.aspect_cycled, "F10 must cycle 16:9 -> 21:9");
    expect_true(out1.hotkey_events.active_aspect == vj::VjV13AspectPreset::Ultrawide21x9, "Aspect must be 21:9");
    expect_true(out1.hotkey_events.diag_strip_visible, "F12 must toggle static diag strip on");
    expect_true(out1.vfx_expansion.mode == vj::VjV13VWatchMode::ZoomIn, "Zoom VFX mode classified");
    expect_true(out1.vfx_expansion.is_zoom_ia8_spotlight, "IA8 Zoom spotlight detected");
    expect_true(out1.vfx_expansion.expand_to_full_width, "Zoom VFX expands to full 21:9 width");
    expect_true(!out1.static_diag_strip.empty(), "Static diag strip populated when visible");

    auto small_pass = in.active_vfx_pass;
    small_pass.min_nx = -0.25f;
    in.active_vfx_pass = small_pass;
    expect_true(!host.step_frame(in).vfx_expansion.expand_to_full_width,
                "VFX state must not expand a small orthographic draw");

    // Release F5 then press within cooldown window (frame 110 < 100+30)
    in.hotkeys.frame_index = 105ull;
    in.hotkeys.key_f5_down = false;
    in.hotkeys.key_f10_down = false;
    in.hotkeys.key_f12_down = false;
    (void)host.step_frame(in);

    in.hotkeys.frame_index = 110ull;
    in.hotkeys.key_f5_down = true;
    const vj::VjV13HostFrameOutput out2 = host.step_frame(in);
    expect_true(!out2.hotkey_events.quick_save_requested, "F5 inside cooldown must not save");
    expect_true(out2.hotkey_events.quick_save_cooldown_blocked, "F5 inside cooldown must flag blocked");
}

void test_ax_soft_limiter_telemetry() {
    vj::VjV13VulkanHostWiring host;
    const std::vector<float> clean_block = {0.0f, 0.25f, -0.75f, 0.94f, -0.99f};
    const vj::VjV13AudioDiagSummary s1 = host.record_audio_block(clean_block.data(), clean_block.size(), true);
    expect_true(s1.nonzero_samples == 4ull, "Clean block nonzero sample count");
    expect_true(s1.clipped_samples == 0ull, "Clean block zero clipped samples");
    expect_true(s1.peak_abs <= 1.0f && s1.peak_abs > 0.98f, "Clean block peak_abs tracked");
    expect_true(s1.soft_limiter_verified, "Clean block passes soft_limiter_verified");

    // Null buffer must not crash
    const vj::VjV13AudioDiagSummary s_null = host.record_audio_block(nullptr, 0u, true);
    expect_true(s_null.soft_limiter_verified, "Null empty block preserves state");

    // Clipped sample must fail verification
    const std::vector<float> clipped_block = {0.5f, 1.12f};
    const vj::VjV13AudioDiagSummary s2 = host.record_audio_block(clipped_block.data(), clipped_block.size(), true);
    expect_true(s2.clipped_samples == 1ull, "Clipped sample counted");
    expect_true(!s2.soft_limiter_verified, "Clipped block must fail soft_limiter_verified");
}

}  // namespace

int main() {
    test_ntsc_pacer_converges_below_16750_us();
    test_hotkeys_and_vfx_guard_coordination();
    test_ax_soft_limiter_telemetry();
    if (g_failures != 0) {
        std::fprintf(stderr, "Total failures: %d\n", g_failures);
        return 1;
    }
    std::printf("test_v13_vulkan_host_wiring: ALL PASSED\n");
    return 0;
}
