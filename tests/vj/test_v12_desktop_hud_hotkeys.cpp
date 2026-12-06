#include "vj_v12_desktop_hud_hotkeys.hpp"

#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

} // namespace

int main() {
    using namespace vj;

    VjV12DesktopHudHotkeys ctrl(30ull);

    // 1. F5 rising edge triggers save, held key does NOT retrigger, cooldown blocks rapid retry
    {
        VjV12HotkeyInputState in{};
        in.frame_index = 100ull;
        in.key_f5_down = true;
        in.selected_slot = 2u;
        const auto e1 = ctrl.poll_hotkeys(in);
        check(e1.quick_save_requested && !e1.quick_save_cooldown_blocked && e1.active_slot == 2u,
              "F5 rising edge triggers quick-save on slot 2");

        // Held key on next frame must be debounced
        in.frame_index = 101ull;
        const auto e2 = ctrl.poll_hotkeys(in);
        check(!e2.quick_save_requested && !e2.quick_save_cooldown_blocked, "F5 held key debounced");

        // Release then press within 30-frame cooldown
        in.frame_index = 105ull;
        in.key_f5_down = false;
        (void)ctrl.poll_hotkeys(in);

        in.frame_index = 110ull;
        in.key_f5_down = true;
        const auto e3 = ctrl.poll_hotkeys(in);
        check(!e3.quick_save_requested && e3.quick_save_cooldown_blocked, "F5 cooldown guard blocks rapid re-save");

        // Release then press after cooldown expires
        in.frame_index = 125ull;
        in.key_f5_down = false;
        (void)ctrl.poll_hotkeys(in);

        in.frame_index = 135ull;
        in.key_f5_down = true;
        const auto e4 = ctrl.poll_hotkeys(in);
        check(e4.quick_save_requested && !e4.quick_save_cooldown_blocked, "F5 allowed after cooldown");
    }

    // 2. F9 quick-load + slot wrap (0..3)
    {
        VjV12HotkeyInputState in{};
        in.frame_index = 150ull;
        in.key_f9_down = true;
        in.selected_slot = 5u; // wraps to 1
        const auto ev = ctrl.poll_hotkeys(in);
        check(ev.quick_load_requested && ev.active_slot == 1u, "F9 quick-load and slot 0..3 wrap");
    }

    // 3. F10 aspect cycle: 16:9 -> 21:9 -> 4:3 -> 16:9
    {
        auto tap_f10 = [&](uint64_t f) {
            VjV12HotkeyInputState down{};
            down.frame_index = f;
            down.key_f10_down = true;
            const auto ev = ctrl.poll_hotkeys(down);
            VjV12HotkeyInputState up{};
            up.frame_index = f + 1ull;
            (void)ctrl.poll_hotkeys(up);
            return ev;
        };
        check(tap_f10(200ull).active_aspect == VjV12AspectMode::Aspect21x9, "F10 cycles 16:9 -> 21:9");
        check(tap_f10(202ull).active_aspect == VjV12AspectMode::Aspect4x3, "F10 cycles 21:9 -> 4:3");
        check(tap_f10(204ull).active_aspect == VjV12AspectMode::Aspect16x9, "F10 cycles 4:3 -> 16:9");
    }

    // 4. F11 borderless fullscreen toggle & F12 static diagnostic strip toggle
    {
        VjV12HotkeyInputState in{};
        in.frame_index = 300ull;
        in.key_f11_down = true;
        in.key_f12_down = true;
        const auto ev = ctrl.poll_hotkeys(in);
        check(ev.fullscreen_toggled && ev.borderless_fullscreen, "F11 toggles borderless fullscreen ON");
        check(ev.diag_strip_toggled && ev.diag_strip_visible, "F12 toggles static diag strip ON");
    }

    // 5. Static diagnostic strip formatting & safe-box clamping (DEC-004 zero motion)
    {
        VjV12HudTelemetrySnapshot snap{};
        snap.backend = VjV12BackendKind::Vulkan13;
        snap.fps = 59.94f;
        snap.vwatch_status = VjV12VWatchStatus::Slow;
        const std::string line = ctrl.format_static_diag_strip(snap, true);
        check(line.find("Vulkan 1.3") != std::string::npos, "Strip includes backend");
        check(line.find("59.94 FPS") != std::string::npos, "Strip includes FPS");
        check(line.find("16:9") != std::string::npos, "Strip includes aspect");
        check(line.find("Slow") != std::string::npos, "Strip includes V-Watch VFX");

        const auto box = VjV12DesktopHudHotkeys::compute_static_strip_safe_box(640u, 360u, 800u, 28u, 12u);
        check(box.clamped && box.x == 12u && box.width == 616u && box.height == 28u,
              "Safe-box clamps oversized strip cleanly within viewport margins");
    }

    if (g_failures != 0) {
        std::cerr << "[SUMMARY] test_v12_desktop_hud_hotkeys failed with " << g_failures << " errors.\n";
        return 1;
    }
    std::cout << "[PASS] test_v12_desktop_hud_hotkeys (F5/F9/F10/F11/F12 & DEC-004 static HUD OK)\n";
    return 0;
}
