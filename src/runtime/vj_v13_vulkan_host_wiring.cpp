#include "vj_v13_vulkan_host_wiring.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vj {

namespace {

double sanitize_non_negative_finite(double value) noexcept {
    if (!std::isfinite(value) || value < 0.0) {
        return 0.0;
    }
    return value;
}

VjV13AspectPreset next_aspect_preset(VjV13AspectPreset current) noexcept {
    switch (current) {
        case VjV13AspectPreset::Widescreen16x9: return VjV13AspectPreset::Ultrawide21x9;
        case VjV13AspectPreset::Ultrawide21x9: return VjV13AspectPreset::Standard4x3;
        case VjV13AspectPreset::Standard4x3: return VjV13AspectPreset::Widescreen16x9;
        default: return VjV13AspectPreset::Widescreen16x9;
    }
}

}  // namespace

VjV13VulkanHostWiring::VjV13VulkanHostWiring(
    uint64_t quick_save_cooldown_frames, uint8_t quick_slot_count) noexcept
    : quick_save_cooldown_frames_(quick_save_cooldown_frames),
      quick_slot_count_(std::max(quick_slot_count, uint8_t{1})) {}

const char* VjV13VulkanHostWiring::aspect_label(VjV13AspectPreset preset) noexcept {
    switch (preset) {
        case VjV13AspectPreset::Widescreen16x9: return "16:9";
        case VjV13AspectPreset::Ultrawide21x9: return "21:9";
        case VjV13AspectPreset::Standard4x3: return "4:3";
        default: return "16:9";
    }
}

const char* VjV13VulkanHostWiring::vwatch_label(VjV13VWatchMode mode) noexcept {
    switch (mode) {
        case VjV13VWatchMode::None: return "STANDBY";
        case VjV13VWatchMode::Slow: return "SLOW";
        case VjV13VWatchMode::MachSpeed: return "MACH";
        case VjV13VWatchMode::ZoomIn: return "ZOOM";
        default: return "STANDBY";
    }
}

VjV13VWatchMode VjV13VulkanHostWiring::classify_vwatch_mode(const VjV13DrawPassDesc& desc) noexcept {
    if ((desc.vfx_bitmask & kVjV13BitVfxZoom) != 0u) {
        return VjV13VWatchMode::ZoomIn;
    }
    if ((desc.vfx_bitmask & kVjV13BitVfxMach) != 0u) {
        return VjV13VWatchMode::MachSpeed;
    }
    if ((desc.vfx_bitmask & kVjV13BitVfxSlow) != 0u) {
        return VjV13VWatchMode::Slow;
    }
    return VjV13VWatchMode::None;
}

VjV13VfxExpansionParams VjV13VulkanHostWiring::compute_vfx_expansion(
    const VjV13DrawPassDesc& desc,
    VjV13AspectPreset aspect_preset) noexcept {
    VjV13VfxExpansionParams out{};
    out.backend = VjV13RenderBackend::Vulkan13;
    out.mode = classify_vwatch_mode(desc);
    out.target_aspect = resolve_aspect_ratio(aspect_preset);
    out.aspect_scale_x = out.target_aspect / kVjV13BaseAspect43;
    out.preserve_43_hud_scale = desc.is_hud_element;
    out.preserve_cel_outline = !desc.is_hud_element;
    out.is_zoom_ia8_spotlight =
        (out.mode == VjV13VWatchMode::ZoomIn) && (desc.gx_tex_format == kVjV13GxTexFmtIA8);

    const bool is_fullscreen_vfx =
        (out.mode != VjV13VWatchMode::None) && desc.is_ortho && desc.blended &&
        !desc.depth_test_enabled && !desc.is_hud_element &&
        desc.min_nx <= -0.95f && desc.max_nx >= 0.95f &&
        desc.min_ny <= -0.95f && desc.max_ny >= 0.95f &&
        (out.aspect_scale_x > 1.001f);

    if (is_fullscreen_vfx) {
        out.expand_to_full_width = true;
        out.expanded_min_nx = -1.0f;
        out.expanded_max_nx = 1.0f;
        out.expanded_min_ny = desc.min_ny;
        out.expanded_max_ny = desc.max_ny;
    } else {
        out.expand_to_full_width = false;
        out.expanded_min_nx = desc.min_nx;
        out.expanded_max_nx = desc.max_nx;
        out.expanded_min_ny = desc.min_ny;
        out.expanded_max_ny = desc.max_ny;
    }
    return out;
}

VjV13HotkeyFrameEvents VjV13VulkanHostWiring::poll_hotkeys(const VjV13HotkeyInputState& input) noexcept {
    VjV13HotkeyFrameEvents ev{};
    active_slot_ = static_cast<uint8_t>(input.selected_slot % quick_slot_count_);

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
        const bool in_cooldown = has_saved_once_ &&
            (input.frame_index >= last_quick_save_frame_) &&
            ((input.frame_index - last_quick_save_frame_) < quick_save_cooldown_frames_);
        if (in_cooldown) {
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
        aspect_preset_ = next_aspect_preset(aspect_preset_);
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
    ev.active_aspect = aspect_preset_;
    ev.borderless_fullscreen = borderless_fullscreen_;
    ev.diag_strip_visible = diag_strip_visible_;
    return ev;
}

double VjV13VulkanHostWiring::compute_next_wait_us(
    double frame_work_us,
    double last_sleep_requested_us,
    double last_sleep_actual_us) noexcept {
    const double work_us = sanitize_non_negative_finite(frame_work_us);
    const double req_us = sanitize_non_negative_finite(last_sleep_requested_us);
    const double act_us = sanitize_non_negative_finite(last_sleep_actual_us);

    if (req_us > 0.0 && act_us > 0.0) {
        const double raw_overshoot = std::clamp(act_us - req_us, 0.0, kVjV13MaxOvershootClampUs);
        if (!has_overshoot_sample_) {
            pacer_diag_.ewma_overshoot_us = raw_overshoot;
            has_overshoot_sample_ = true;
        } else {
            constexpr double kAlpha = 0.35;
            pacer_diag_.ewma_overshoot_us =
                (1.0 - kAlpha) * pacer_diag_.ewma_overshoot_us + kAlpha * raw_overshoot;
        }

        pacer_diag_.phase_error_us = std::clamp(
            raw_overshoot - pacer_diag_.ewma_overshoot_us,
            -kVjV13MaxOvershootClampUs, kVjV13MaxOvershootClampUs);
    }

    const double compensated_wait =
        kVjV13NtscFieldPeriodUs - work_us - pacer_diag_.ewma_overshoot_us;
    const double clamped_wait = std::clamp(compensated_wait, 0.0, kVjV13NtscFieldPeriodUs);

    pacer_diag_.last_wait_us = clamped_wait;
    pacer_diag_.paced_frames += 1ull;
    return clamped_wait;
}

VjV13AudioDiagSummary VjV13VulkanHostWiring::record_audio_block(
    const float* samples,
    std::size_t sample_count,
    bool soft_limiter_engaged) noexcept {
    if (samples != nullptr && sample_count > 0u) {
        audio_diag_.soft_limiter_active = soft_limiter_engaged &&
            (audio_diag_.total_samples == 0u || audio_diag_.soft_limiter_active);
        audio_diag_.total_samples += static_cast<uint64_t>(sample_count);
        for (std::size_t i = 0u; i < sample_count; ++i) {
            const float s = samples[i];
            if (!std::isfinite(s)) {
                audio_diag_.non_finite_samples += 1ull;
                audio_diag_.clipped_samples += 1ull;
                continue;
            }
            const float a = std::fabs(s);
            if (a > 1.0e-6f) {
                audio_diag_.nonzero_samples += 1ull;
            }
            if (a > 1.0f) {
                audio_diag_.clipped_samples += 1ull;
            }
            if (a > audio_diag_.peak_abs) {
                audio_diag_.peak_abs = a;
            }
        }
    }

    audio_diag_.soft_limiter_verified =
        audio_diag_.soft_limiter_active &&
        (audio_diag_.nonzero_samples > 0ull) &&
        (audio_diag_.clipped_samples == 0ull) &&
        (audio_diag_.non_finite_samples == 0ull) &&
        (audio_diag_.peak_abs <= 1.0f);
    return audio_diag_;
}

std::string VjV13VulkanHostWiring::format_static_diag_strip(
    float fps,
    VjV13VWatchMode mode,
    bool utf8_labels) const {
    const float safe_fps = (std::isfinite(fps) && fps >= 0.0f) ? fps : 0.0f;
    char buf[160] = {};
    if (utf8_labels) {
        std::snprintf(
            buf,
            sizeof(buf),
            "[VK1.3] %s | %.2f FPS | VFX:%s | S%u",
            aspect_label(aspect_preset_),
            static_cast<double>(safe_fps),
            vwatch_label(mode),
            static_cast<unsigned>(active_slot_));
    } else {
        std::snprintf(
            buf,
            sizeof(buf),
            "VK1.3 | %s | %.2f FPS | VFX:%s | SLOT:%u",
            aspect_label(aspect_preset_),
            static_cast<double>(safe_fps),
            vwatch_label(mode),
            static_cast<unsigned>(active_slot_));
    }
    return std::string(buf);
}

VjV13HostFrameOutput VjV13VulkanHostWiring::step_frame(const VjV13HostFrameInput& input) {
    VjV13HostFrameOutput out{};
    out.backend = VjV13RenderBackend::Vulkan13;
    out.hotkey_events = poll_hotkeys(input.hotkeys);
    out.vfx_expansion = compute_vfx_expansion(input.active_vfx_pass, out.hotkey_events.active_aspect);
    out.next_wait_us = compute_next_wait_us(
        input.frame_work_us,
        input.last_sleep_requested_us,
        input.last_sleep_actual_us);
    if (out.hotkey_events.diag_strip_visible) {
        out.static_diag_strip = format_static_diag_strip(
            input.current_fps,
            out.vfx_expansion.mode,
            input.utf8_hud_labels);
    }
    return out;
}

void VjV13VulkanHostWiring::reset_audio_diag() noexcept {
    audio_diag_ = VjV13AudioDiagSummary{};
}

void VjV13VulkanHostWiring::reset_pacer() noexcept {
    pacer_diag_ = VjV13PacerDiag{};
    has_overshoot_sample_ = false;
}

void VjV13VulkanHostWiring::reset_all() noexcept {
    last_quick_save_frame_ = 0ull;
    has_saved_once_ = false;
    prev_f5_ = false;
    prev_f9_ = false;
    prev_f10_ = false;
    prev_f11_ = false;
    prev_f12_ = false;
    active_slot_ = 0u;
    aspect_preset_ = VjV13AspectPreset::Widescreen16x9;
    borderless_fullscreen_ = false;
    diag_strip_visible_ = false;
    reset_pacer();
    reset_audio_diag();
}

}  // namespace vj
