#include "decompiled/vj_decomp_hero_silvia_replay_fx.hpp"

#include <cmath>

namespace vj::decompiled {

VjDecompHeroSilviaReplayFx::VjDecompHeroSilviaReplayFx(const SilviaReplayConfig& config) noexcept
    : config_(config), gauge_(config.gauge_capacity) {}

void VjDecompHeroSilviaReplayFx::reset(float initial_gauge) noexcept {
    phase_ = SilviaReplayPhase::Idle;
    pose_ = SilviaReplayPoseCapture{};
    gauge_ = (initial_gauge >= 0.0f) ? initial_gauge : config_.gauge_capacity;
    if (gauge_ > config_.gauge_capacity) {
        gauge_ = config_.gauge_capacity;
    }
    echoes_fired_in_cycle_ = 0u;
    frames_until_next_echo_ = 0u;
    total_frames_ = 0ull;
    total_echoes_triggered_ = 0ull;
    total_v_points_earned_ = 0ull;
    total_projectiles_reflected_ = 0u;
    total_damage_dealt_ = 0ll;
}

bool VjDecompHeroSilviaReplayFx::is_slow_mode(VfxMode mode) noexcept {
    return mode == VfxMode::Slow || mode == VfxMode::SlowZoom;
}

bool VjDecompHeroSilviaReplayFx::is_zoom_mode(VfxMode mode) noexcept {
    return mode == VfxMode::ZoomIn || mode == VfxMode::SlowZoom || mode == VfxMode::MachZoom;
}

uint16_t VjDecompHeroSilviaReplayFx::interval_for_mode(VfxMode mode) const noexcept {
    const uint16_t base = (config_.base_echo_interval_frames > 0u) ? config_.base_echo_interval_frames : 8u;
    return is_slow_mode(mode) ? static_cast<uint16_t>(base * 2u) : base;
}

float VjDecompHeroSilviaReplayFx::damage_scale_for_echo(uint8_t echo_index) noexcept {
    switch (echo_index) {
        case 1u: return 1.00f;
        case 2u: return 1.25f;
        case 3u: return 1.60f;
        default: return 1.00f;
    }
}

float VjDecompHeroSilviaReplayFx::radius_scale_for_echo(uint8_t echo_index) noexcept {
    switch (echo_index) {
        case 1u: return 1.00f;
        case 2u: return 1.25f;
        case 3u: return 1.50f;
        default: return 1.00f;
    }
}

float VjDecompHeroSilviaReplayFx::vpoint_scale_for_echo(uint8_t echo_index) noexcept {
    switch (echo_index) {
        case 1u: return 1.50f;
        case 2u: return 2.00f;
        case 3u: return 3.00f;
        default: return 1.00f;
    }
}

bool VjDecompHeroSilviaReplayFx::begin_pose_capture(
    float origin_x,
    float origin_y,
    int32_t base_damage,
    float base_radius,
    uint32_t base_v_points
) noexcept {
    if (phase_ == SilviaReplayPhase::BurnedOut || gauge_ < config_.min_activation_gauge) {
        return false;
    }
    pose_.origin_x = origin_x;
    pose_.origin_y = origin_y;
    pose_.base_damage = (base_damage > 0) ? base_damage : 20;
    pose_.base_radius = (base_radius > 0.5f) ? base_radius : 3.5f;
    pose_.base_v_points = (base_v_points > 0u) ? base_v_points : 100u;
    pose_.frames_held = 0u;
    pose_.valid = true;

    echoes_fired_in_cycle_ = 0u;
    frames_until_next_echo_ = 0u;
    phase_ = SilviaReplayPhase::CapturingPose;
    return true;
}

bool VjDecompHeroSilviaReplayFx::release_replay_burst() noexcept {
    if (phase_ != SilviaReplayPhase::CapturingPose || !pose_.valid) {
        return false;
    }
    phase_ = SilviaReplayPhase::Replaying;
    echoes_fired_in_cycle_ = 0u;
    frames_until_next_echo_ = 1u; // First echo fires on the next step_frame
    return true;
}

void VjDecompHeroSilviaReplayFx::fire_next_echo(
    VfxMode vfx_mode,
    std::vector<SilviaReplayTarget>& targets,
    SilviaReplayStepResult& out
) noexcept {
    ++echoes_fired_in_cycle_;
    const uint8_t idx = echoes_fired_in_cycle_;
    const bool zoom = is_zoom_mode(vfx_mode);

    const float dmg_mult = damage_scale_for_echo(idx) * (zoom ? config_.zoom_damage_multiplier : 1.0f);
    const float rad_mult = radius_scale_for_echo(idx) * (zoom ? 1.25f : 1.0f);
    const float vp_mult = vpoint_scale_for_echo(idx) * (zoom ? config_.zoom_vpoint_multiplier : 1.0f);

    const float eff_radius = pose_.base_radius * rad_mult;
    const int32_t eff_damage = static_cast<int32_t>(std::lround(static_cast<float>(pose_.base_damage) * dmg_mult));
    const float r_sq = eff_radius * eff_radius;

    SilviaReplayEchoEvent ev{};
    ev.echo_index = idx;
    ev.trigger_frame = total_frames_;
    ev.origin_x = pose_.origin_x;
    ev.origin_y = pose_.origin_y;
    ev.effective_radius = eff_radius;
    ev.effective_damage = eff_damage;

    for (auto& t : targets) {
        if (!t.active) {
            continue;
        }
        const float dx = t.pos_x - pose_.origin_x;
        const float dy = t.pos_y - pose_.origin_y;
        if ((dx * dx + dy * dy) > r_sq) {
            continue;
        }
        if (t.is_projectile) {
            if (!t.deflected) {
                t.deflected = true;
                ++ev.projectiles_deflected;
                ++total_projectiles_reflected_;
            }
        } else {
            t.hp -= eff_damage;
            if (t.hp <= 0) {
                t.hp = 0;
                t.active = false;
            }
            ++ev.enemies_hit;
            total_damage_dealt_ += static_cast<int64_t>(eff_damage);
        }
    }

    const uint32_t hit_factor = ev.enemies_hit + ev.projectiles_deflected;
    if (hit_factor > 0u) {
        ev.v_points_awarded = static_cast<uint32_t>(
            std::lround(static_cast<float>(pose_.base_v_points * hit_factor) * vp_mult)
        );
        total_v_points_earned_ += static_cast<uint64_t>(ev.v_points_awarded);
    }

    ev.particle_desc.kind = (idx == kSilviaReplayEchoCount)
        ? ComicEffectKind::ImpactStarburst
        : ComicEffectKind::MachAfterimage;
    ev.particle_desc.virtual_x = pose_.origin_x;
    ev.particle_desc.virtual_y = pose_.origin_y;
    ev.particle_desc.base_radius_px = eff_radius * 8.0f;
    ev.particle_desc.lifetime_sec = 0.35f;
    ev.particle_desc.rgba_color = (idx == 3u) ? kComicColorHeroRed : ((idx == 2u) ? kComicColorVfxGold : kComicColorSystemCyan);

    ++total_echoes_triggered_;
    out.echo_fired_this_frame = true;
    out.echo_event = ev;
    out.echoes_completed = echoes_fired_in_cycle_;

    // Deduct burst gauge cost
    const float prev_g = gauge_;
    gauge_ -= config_.echo_burst_gauge_cost;
    if (gauge_ < 0.0f) {
        gauge_ = 0.0f;
    }
    out.gauge_drained_frame += (prev_g - gauge_);

    if (echoes_fired_in_cycle_ >= kSilviaReplayEchoCount) {
        phase_ = (gauge_ <= 0.0f) ? SilviaReplayPhase::BurnedOut : SilviaReplayPhase::Idle;
        frames_until_next_echo_ = 0u;
    } else if (gauge_ <= 0.0f) {
        phase_ = SilviaReplayPhase::BurnedOut;
        frames_until_next_echo_ = 0u;
    } else {
        frames_until_next_echo_ = interval_for_mode(vfx_mode);
    }
}

SilviaReplayStepResult VjDecompHeroSilviaReplayFx::step_frame(
    VfxMode vfx_mode,
    std::vector<SilviaReplayTarget>& targets
) noexcept {
    ++total_frames_;
    SilviaReplayStepResult res{};
    res.frame_index = total_frames_;
    res.echoes_completed = echoes_fired_in_cycle_;

    if (phase_ == SilviaReplayPhase::CapturingPose) {
        const float prev_g = gauge_;
        gauge_ -= config_.capture_drain_per_frame;
        if (gauge_ < 0.0f) {
            gauge_ = 0.0f;
        }
        res.gauge_drained_frame = prev_g - gauge_;
        ++pose_.frames_held;

        if (gauge_ <= 0.0f) {
            phase_ = SilviaReplayPhase::BurnedOut;
        } else if (pose_.frames_held >= config_.pose_capture_window_frames) {
            // Auto-release into Replay playback once capture window finishes
            phase_ = SilviaReplayPhase::Replaying;
            frames_until_next_echo_ = 1u;
        }
    } else if (phase_ == SilviaReplayPhase::Replaying) {
        const float prev_g = gauge_;
        gauge_ -= config_.replay_drain_per_frame;
        if (gauge_ < 0.0f) {
            gauge_ = 0.0f;
        }
        res.gauge_drained_frame = prev_g - gauge_;

        if (gauge_ <= 0.0f) {
            phase_ = SilviaReplayPhase::BurnedOut;
            frames_until_next_echo_ = 0u;
        } else {
            if (frames_until_next_echo_ > 0u) {
                --frames_until_next_echo_;
            }
            if (frames_until_next_echo_ == 0u && echoes_fired_in_cycle_ < kSilviaReplayEchoCount) {
                fire_next_echo(vfx_mode, targets, res);
            }
        }
    }

    res.phase = phase_;
    res.gauge_remaining = gauge_;
    return res;
}

SilviaReplaySnapshot VjDecompHeroSilviaReplayFx::snapshot() const noexcept {
    SilviaReplaySnapshot s{};
    s.phase = phase_;
    s.hero_id = HeroVarId::Silvia;
    s.gauge_remaining = gauge_;
    s.echoes_fired_in_cycle = echoes_fired_in_cycle_;
    s.frames_until_next_echo = frames_until_next_echo_;
    s.total_frames = total_frames_;
    s.total_echoes_triggered = total_echoes_triggered_;
    s.total_v_points_earned = total_v_points_earned_;
    s.total_projectiles_reflected = total_projectiles_reflected_;
    s.total_damage_dealt = total_damage_dealt_;
    return s;
}

} // namespace vj::decompiled
