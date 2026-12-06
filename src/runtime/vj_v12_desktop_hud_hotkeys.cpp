#include "vj_v12_desktop_hud_hotkeys.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vj {

VjV12DesktopHudHotkeys::VjV12DesktopHudHotkeys(uint64_t quick_save_cooldown_frames) noexcept
    : quick_save_cooldown_frames_(quick_save_cooldown_frames) {}

void VjV12DesktopHudHotkeys::reset() noexcept {
    last_quick_save_frame_ = 0ull;
    has_saved_once_ = false;
    prev_f5_ = false;
    prev_f9_ = false;
    prev_f10_ = false;
    prev_f11_ = false;
    prev_f12_ = false;
    active_slot_ = 0u;
    aspect_mode_ = VjV12AspectMode::Aspect16x9;
    borderless_fullscreen_ = false;
    diag_strip_visible_ = false;
}

VjV12HotkeyFrameEvents VjV12DesktopHudHotkeys::poll_hotkeys(const VjV12HotkeyInputState& input) noexcept {
    VjV12HotkeyFrameEvents ev{};
    active_slot_ = static_cast<uint8_t>(input.selected_slot % kVjV12QuickSlotCount);

    const bool rise_f5 = input.key_f5_down && !prev_f5_;
    const bool rise_f9 = input.key_f9_down && !prev_f9_;
    const bool rise_f10 = input.key_f10_down && !prev_f10_;
    const bool rise_f11 = input.key_f11_down && !prev_f11_;
    const bool rise_f12 = input.key_f12_down && !prev_f12_;

    prev_f5_ = input.key_f5_down;
    prev_f9_ = input.key_f9_down;
    prev_f10_ = input.key_f10_down;
    prev_f11_ = input.key_f11_down;
    prev_f12_ = input.key_f12_down;

    if (rise_f5) {
        const bool within_cooldown = has_saved_once_
            && (input.frame_index >= last_quick_save_frame_)
            && ((input.frame_index - last_quick_save_frame_) < quick_save_cooldown_frames_);
        if (within_cooldown) {
            ev.quick_save_cooldown_blocked = true;
        } else {
            ev.quick_save_requested = true;
            last_quick_save_frame_ = input.frame_index;
            has_saved_once_ = true;
        }
    }

    if (rise_f9) {
        ev.quick_load_requested = true;
    }

    if (rise_f10) {
        switch (aspect_mode_) {
            case VjV12AspectMode::Aspect16x9: aspect_mode_ = VjV12AspectMode::Aspect21x9; break;
            case VjV12AspectMode::Aspect21x9: aspect_mode_ = VjV12AspectMode::Aspect4x3; break;
            case VjV12AspectMode::Aspect4x3:  aspect_mode_ = VjV12AspectMode::Aspect16x9; break;
            default:                          aspect_mode_ = VjV12AspectMode::Aspect16x9; break;
        }
        ev.aspect_cycled = true;
    }

    if (rise_f11) {
        borderless_fullscreen_ = !borderless_fullscreen_;
        ev.fullscreen_toggled = true;
    }

    if (rise_f12) {
        diag_strip_visible_ = !diag_strip_visible_;
        ev.diag_strip_toggled = true;
    }

    ev.active_slot = active_slot_;
    ev.active_aspect = aspect_mode_;
    ev.borderless_fullscreen = borderless_fullscreen_;
    ev.diag_strip_visible = diag_strip_visible_;
    return ev;
}

const char* VjV12DesktopHudHotkeys::aspect_mode_label(VjV12AspectMode mode) noexcept {
    switch (mode) {
        case VjV12AspectMode::Aspect16x9: return "16:9";
        case VjV12AspectMode::Aspect21x9: return "21:9";
        case VjV12AspectMode::Aspect4x3:  return "4:3";
        default:                          return "16:9";
    }
}

const char* VjV12DesktopHudHotkeys::backend_label(VjV12BackendKind backend) noexcept {
    switch (backend) {
        case VjV12BackendKind::Vulkan13:   return "Vulkan 1.3";
        case VjV12BackendKind::Direct3D11: return "D3D11";
        default:                           return "Vulkan 1.3";
    }
}

const char* VjV12DesktopHudHotkeys::vwatch_label(VjV12VWatchStatus status) noexcept {
    switch (status) {
        case VjV12VWatchStatus::Standby:   return "Standby";
        case VjV12VWatchStatus::Slow:      return "Slow";
        case VjV12VWatchStatus::MachSpeed: return "Mach Speed";
        case VjV12VWatchStatus::ZoomIn:    return "Zoom In";
        default:                           return "Standby";
    }
}

std::string VjV12DesktopHudHotkeys::format_static_diag_strip(
    const VjV12HudTelemetrySnapshot& telemetry,
    bool utf8_labels) const {
    const float clamped_fps = std::isfinite(telemetry.fps)
        ? std::clamp(telemetry.fps, 0.0f, 999.9f)
        : 0.0f;
    char fps_buf[32]{};
    std::snprintf(fps_buf, sizeof(fps_buf), "%.2f FPS", static_cast<double>(clamped_fps));

    if (utf8_labels) {
        return std::string(backend_label(telemetry.backend))
            + " | " + fps_buf
            + " | " + aspect_mode_label(aspect_mode_)
            + " | V-Watch VFX: " + vwatch_label(telemetry.vwatch_status);
    }
    return std::string(backend_label(telemetry.backend))
        + " | " + fps_buf
        + " | " + aspect_mode_label(aspect_mode_)
        + " | VFX: " + vwatch_label(telemetry.vwatch_status);
}

VjV12HudSafeBox VjV12DesktopHudHotkeys::compute_static_strip_safe_box(
    uint32_t viewport_width,
    uint32_t viewport_height,
    uint32_t desired_width,
    uint32_t desired_height,
    uint32_t margin_px) noexcept {
    VjV12HudSafeBox box{};
    const uint32_t eff_margin_x = margin_px < viewport_width && margin_px < viewport_width - margin_px ? margin_px : 0u;
    const uint32_t eff_margin_y = margin_px < viewport_height && margin_px < viewport_height - margin_px ? margin_px : 0u;
    const uint32_t max_w = viewport_width - eff_margin_x * 2u;
    const uint32_t max_h = viewport_height - eff_margin_y * 2u;

    box.x = eff_margin_x;
    box.y = eff_margin_y;
    box.width = (std::min)(desired_width, max_w);
    box.height = (std::min)(desired_height, max_h);
    box.clamped = (box.width < desired_width) || (box.height < desired_height);
    return box;
}

} // namespace vj
