#include "../../src/runtime/vj_v9_desktop_playability_controller.hpp"

#include <array>
#include <cassert>
#include <iostream>

int main() {
    using namespace vj;

    // Default must strictly be Read-Only Shadow Mode with empty iso_path
    const char* default_argv[] = {"vj_port.exe"};
    const auto def_cfg = VjV9DesktopPlayabilityController::parse_cli_flags(1, default_argv);
    assert(def_cfg.mode == VjV9SessionMode::ReadOnlyShadow);
    assert(def_cfg.iso_path.empty());

    VjV9DesktopPlayabilityController shadow_ctrl(def_cfg);
    assert(shadow_ctrl.is_shadow_mode());

    std::array<uint8_t, 64> hdr{};
    hdr[0] = 'G'; hdr[1] = 'V'; hdr[2] = 'F'; hdr[3] = 'J'; hdr[4] = '0'; hdr[5] = '8';
    hdr[0x1Cu] = 0xC2u; hdr[0x1Du] = 0x33u; hdr[0x1Eu] = 0x9Fu; hdr[0x1Fu] = 0x3Du;
    assert(shadow_ctrl.bind_disc_header_fingerprint(hdr.data(), hdr.size()));
    assert(shadow_ctrl.region() == VjV9RegionProfile::NtscJ_GVFJ08);

    // Shadow mode blocks quick_load MEM1 mutation
    VjV9FrameTickInput in{};
    in.frame_index = 1ull;
    in.quick_save_pressed = true;
    in.quick_load_pressed = true;
    in.quick_slot_index = 2u;
    const auto shadow_out = shadow_ctrl.step_desktop_frame(in);
    assert(shadow_out.shadow_mode_active);
    assert(!shadow_out.mem1_writes_permitted);
    assert(shadow_out.quick_save_handled);
    assert(!shadow_out.quick_load_handled);

    // Explicit --desktop-playable opt-in enables quick_load
    const char* optin_argv[] = {"vj_port.exe", "--desktop-playable", "--backend", "d3d11", "--aspect", "21:9"};
    const auto opt_cfg = VjV9DesktopPlayabilityController::parse_cli_flags(6, optin_argv);
    assert(opt_cfg.mode == VjV9SessionMode::DesktopPlayableOptIn);
    assert(!opt_cfg.vulkan_backend);
    assert(opt_cfg.aspect == "21:9");

    VjV9DesktopPlayabilityController live_ctrl(opt_cfg);
    (void)live_ctrl.bind_disc_header_fingerprint(hdr.data(), hdr.size());
    const auto live_out = live_ctrl.step_desktop_frame(in);
    assert(!live_out.shadow_mode_active);
    assert(live_out.mem1_writes_permitted);
    assert(live_out.quick_load_handled);
    assert(live_out.pacer_audio_rate_ratio >= 0.995 && live_out.pacer_audio_rate_ratio <= 1.005);

    std::cout << "[PASS] test_v9_desktop_playability_controller (all checks OK)\n";
    return 0;
}
