#include "vj_decomp_vfx_combat_sim.hpp"

namespace vj::decompiled {

std::string_view vfx_mode_to_string(VfxMode mode) noexcept {
    switch (mode) {
        case VfxMode::Normal:    return "Normal";
        case VfxMode::Slow:      return "Slow";
        case VfxMode::MachSpeed: return "MachSpeed";
        case VfxMode::ZoomIn:    return "ZoomIn";
        case VfxMode::SlowZoom:  return "Slow+Zoom";
        case VfxMode::MachZoom:  return "Mach+Zoom";
    }
    return "Normal";
}

float vfx_time_dilation_scalar(VfxMode mode) noexcept {
    switch (mode) {
        case VfxMode::Normal:    return 1.00f;
        case VfxMode::Slow:      return 0.35f;
        case VfxMode::MachSpeed: return 1.75f;
        case VfxMode::ZoomIn:    return 0.85f;
        case VfxMode::SlowZoom:  return 0.25f;
        case VfxMode::MachZoom:  return 1.60f;
    }
    return 1.00f;
}

uint32_t vfx_mode_to_bitmask(VfxMode mode) noexcept {
    switch (mode) {
        case VfxMode::Normal:
            return kVfxMaskNone;
        case VfxMode::Slow:
            return kVfxMaskSlow | kVfxMaskFilmFrame;
        case VfxMode::MachSpeed:
            return kVfxMaskMachSpeed | kVfxMaskFilmFrame;
        case VfxMode::ZoomIn:
            return kVfxMaskZoomIn | kVfxMaskFilmFrame;
        case VfxMode::SlowZoom:
            return kVfxMaskSlow | kVfxMaskZoomIn | kVfxMaskFilmFrame;
        case VfxMode::MachZoom:
            return kVfxMaskMachSpeed | kVfxMaskZoomIn | kVfxMaskFilmFrame;
    }
    return kVfxMaskNone;
}

float vfx_strike_damage_multiplier(VfxMode mode) noexcept {
    switch (mode) {
        case VfxMode::Normal:    return 1.00f;
        case VfxMode::Slow:      return 1.75f;
        case VfxMode::MachSpeed: return 1.35f;
        case VfxMode::ZoomIn:    return 1.60f;
        case VfxMode::SlowZoom:  return 2.50f;
        case VfxMode::MachZoom:  return 2.00f;
    }
    return 1.00f;
}

bool is_valid_dodge(AttackHeight incoming, DodgeDirection dodge) noexcept {
    if (incoming == AttackHeight::High && dodge == DodgeDirection::Low) {
        return true;
    }
    if (incoming == AttackHeight::Low && dodge == DodgeDirection::High) {
        return true;
    }
    return false;
}

VfxCombatSim::VfxCombatSim() noexcept
    : config_{}, base_capacity_(config_.gauge_capacity), gauge_(config_.gauge_capacity) {}

VfxCombatSim::VfxCombatSim(const VfxCombatConfig& config) noexcept
    : config_(config), base_capacity_(config.gauge_capacity), gauge_(config.gauge_capacity) {
    clamp_gauge();
}

void VfxCombatSim::reset() noexcept {
    gauge_ = config_.gauge_capacity;
    active_mode_ = VfxMode::Normal;
    burned_out_ = false;
    burnout_frames_remaining_ = 0u;
    counter_frames_remaining_ = 0u;
    consecutive_dodges_ = 0u;
    total_frames_ = 0u;
    world_sim_time_seconds_ = 0.0;
    total_v_points_ = 0u;
}

void VfxCombatSim::set_gauge_level(uint8_t level) noexcept {
    const uint8_t clamped_level = (level < 1u) ? 1u : ((level > 4u) ? 4u : level);
    const float scale = 1.0f + 0.25f * static_cast<float>(clamped_level - 1u);
    config_.gauge_capacity = base_capacity_ * scale;
    clamp_gauge();
}

void VfxCombatSim::force_gauge(float value) noexcept {
    gauge_ = value;
    clamp_gauge();
}

VfxMode VfxCombatSim::resolve_requested_mode(uint16_t pad_held) const noexcept {
    const bool want_slow = (pad_held & kPadButtonSlow) != 0u;
    const bool want_mach = (pad_held & kPadButtonMach) != 0u;
    const bool want_zoom = (pad_held & kPadButtonZoom) != 0u;

    if (want_slow && want_zoom) {
        return VfxMode::SlowZoom;
    }
    if (want_slow) {
        return VfxMode::Slow;
    }
    if (want_mach && want_zoom) {
        return VfxMode::MachZoom;
    }
    if (want_mach) {
        return VfxMode::MachSpeed;
    }
    if (want_zoom) {
        return VfxMode::ZoomIn;
    }
    return VfxMode::Normal;
}

float VfxCombatSim::drain_rate_for_mode(VfxMode mode) const noexcept {
    switch (mode) {
        case VfxMode::Normal:
            return 0.0f;
        case VfxMode::Slow:
            return config_.drain_slow_per_frame;
        case VfxMode::MachSpeed:
            return config_.drain_mach_per_frame;
        case VfxMode::ZoomIn:
            return config_.drain_zoom_per_frame;
        case VfxMode::SlowZoom:
            return config_.drain_slow_per_frame + config_.drain_zoom_per_frame + config_.drain_combo_extra_per_frame;
        case VfxMode::MachZoom:
            return config_.drain_mach_per_frame + config_.drain_zoom_per_frame + config_.drain_combo_extra_per_frame;
    }
    return 0.0f;
}

void VfxCombatSim::clamp_gauge() noexcept {
    if (gauge_ < 0.0f) {
        gauge_ = 0.0f;
    } else if (gauge_ > config_.gauge_capacity) {
        gauge_ = config_.gauge_capacity;
    }
}

CombatFrameResult VfxCombatSim::step_frame(const CombatFrameInput& input) noexcept {
    CombatFrameResult res{};
    ++total_frames_;
    res.frame_index = total_frames_;

    constexpr float kGaugeZeroEps = 1e-5f;

    // 1. Update VFX state & power gauge (with burnout penalty handling)
    if (burned_out_) {
        active_mode_ = VfxMode::Normal;
        if (burnout_frames_remaining_ > 0u) {
            --burnout_frames_remaining_;
        }
        gauge_ += config_.regen_burnout_per_frame;
        clamp_gauge();

        const float recovery_target = config_.gauge_capacity * config_.burnout_recovery_ratio;
        if (burnout_frames_remaining_ == 0u && gauge_ + kGaugeZeroEps >= recovery_target) {
            burned_out_ = false;
            res.burnout_recovered_this_frame = true;
        }
    } else {
        const VfxMode requested = resolve_requested_mode(input.pad_held);
        if (requested == VfxMode::Normal) {
            active_mode_ = VfxMode::Normal;
            gauge_ += config_.regen_normal_per_frame;
            clamp_gauge();
        } else {
            const float drain = drain_rate_for_mode(requested);
            gauge_ -= drain;
            if (gauge_ <= kGaugeZeroEps) {
                gauge_ = 0.0f;
                active_mode_ = VfxMode::Normal;
                burned_out_ = true;
                burnout_frames_remaining_ = config_.burnout_lockout_frames;
                res.burnout_triggered_this_frame = true;
            } else {
                active_mode_ = requested;
            }
        }
    }

    // 2. Advance world simulation clock using VFX time-dilation scalar
    const float dilation = vfx_time_dilation_scalar(active_mode_);
    world_sim_time_seconds_ += static_cast<double>(config_.fixed_dt_seconds) * static_cast<double>(dilation);

    // 3. Tick existing counter window
    if (counter_frames_remaining_ > 0u) {
        --counter_frames_remaining_;
        if (counter_frames_remaining_ == 0u) {
            consecutive_dodges_ = 0u;
        }
    }

    // 4. Evaluate incoming attack vs. Dodge-Dodge counter window
    if (input.incoming_attack != AttackHeight::None) {
        if (is_valid_dodge(input.incoming_attack, input.dodge_input)) {
            res.dodge_succeeded = true;
            ++consecutive_dodges_;
            counter_frames_remaining_ = config_.counter_window_frames;
            if (!burned_out_) {
                gauge_ += config_.dodge_gauge_refill;
                clamp_gauge();
            }
            const uint32_t dodge_bonus = 50u * consecutive_dodges_;
            res.v_points_awarded += dodge_bonus;
        } else {
            const float mult = burned_out_ ? config_.burnout_damage_multiplier : 1.0f;
            res.damage_taken_this_frame = input.incoming_base_damage * mult;
            consecutive_dodges_ = 0u;
            counter_frames_remaining_ = 0u;
        }
    }

    // 5. Evaluate player strike & Viewtiful Counter execution
    const bool strike_pressed = ((input.pad_trig & (kPadButtonPunch | kPadButtonKick)) != 0u);
    if (strike_pressed) {
        const float base_strike = ((input.pad_trig & kPadButtonKick) != 0u) ? 14.0f : 10.0f;
        const float vfx_mult = vfx_strike_damage_multiplier(active_mode_);
        if (counter_frames_remaining_ > 0u) {
            const float chain_mult = 1.50f + 0.25f * static_cast<float>(consecutive_dodges_);
            res.counter_hit_triggered = true;
            res.strike_damage_dealt = base_strike * vfx_mult * chain_mult;
            const uint32_t counter_vp = 120u * consecutive_dodges_;
            res.v_points_awarded += counter_vp;
            counter_frames_remaining_ = 0u;
            consecutive_dodges_ = 0u;
        } else {
            res.strike_damage_dealt = base_strike * vfx_mult;
            if (active_mode_ != VfxMode::Normal) {
                res.v_points_awarded += 25u;
            }
        }
    }

    total_v_points_ += res.v_points_awarded;

    res.active_mode = active_mode_;
    res.vfx_bitmask = vfx_mode_to_bitmask(active_mode_);
    res.time_dilation = dilation;
    res.gauge_remaining = gauge_;
    res.burned_out = burned_out_;
    res.counter_window_active = (counter_frames_remaining_ > 0u);
    res.consecutive_dodges = consecutive_dodges_;
    return res;
}

} // namespace vj::decompiled
