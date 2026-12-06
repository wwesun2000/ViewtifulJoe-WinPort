#include "decompiled/vj_decomp_hero_alastor_devil_fx.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

VjDecompHeroAlastorDevilFx::VjDecompHeroAlastorDevilFx(const AlastorFxConfig& config) noexcept
    : config_(config) {}

void VjDecompHeroAlastorDevilFx::reset() noexcept {
    alastor_x_ = 0.0f;
    alastor_y_ = 0.0f;
    sword_state_ = AlastorFxSwordState::InHand;
    sword_x_ = 0.0f;
    sword_y_ = 0.0f;
    sword_dir_x_ = 1.0f;
    sword_target_x_ = 0.0f;
    sword_spin_left_ = 0.0f;
    sword_tick_accum_ = 0u;
    vortex_active_ = false;
    vortex_x_ = 0.0f;
    vortex_y_ = 0.0f;
    vortex_frames_left_ = 0.0f;
    vortex_tick_accum_ = 0u;
    total_frames_ = 0ull;
    total_vortex_ticks_ = 0u;
    total_sword_ticks_ = 0u;
    total_sword_recalls_ = 0u;
    total_damage_dealt_ = 0ll;
}

void VjDecompHeroAlastorDevilFx::set_alastor_position(float x, float y) noexcept {
    alastor_x_ = x;
    alastor_y_ = y;
    if (sword_state_ == AlastorFxSwordState::InHand) {
        sword_x_ = x;
        sword_y_ = y;
    }
}

bool VjDecompHeroAlastorDevilFx::is_slow_mode(VfxMode mode) noexcept {
    return mode == VfxMode::Slow || mode == VfxMode::SlowZoom;
}

bool VjDecompHeroAlastorDevilFx::is_zoom_mode(VfxMode mode) noexcept {
    return mode == VfxMode::ZoomIn || mode == VfxMode::SlowZoom || mode == VfxMode::MachZoom;
}

float VjDecompHeroAlastorDevilFx::lightning_multiplier_for_mode(VfxMode vfx_mode) const noexcept {
    float mult = 1.0f;
    if (is_slow_mode(vfx_mode)) {
        mult *= config_.slow_lightning_mult;
    }
    if (is_zoom_mode(vfx_mode)) {
        mult *= config_.zoom_lightning_mult;
    }
    if (vfx_mode == VfxMode::MachSpeed || vfx_mode == VfxMode::MachZoom) {
        mult *= 1.15f;
    }
    return mult;
}

bool VjDecompHeroAlastorDevilFx::launch_round_trip(float dir_x, float max_range) noexcept {
    if (sword_state_ != AlastorFxSwordState::InHand) {
        return false;
    }
    const float sign = (dir_x < 0.0f) ? -1.0f : 1.0f;
    const float clamped_range = (max_range > 1.0f) ? max_range : 9.0f;
    sword_state_ = AlastorFxSwordState::Outbound;
    sword_x_ = alastor_x_;
    sword_y_ = alastor_y_;
    sword_dir_x_ = sign;
    sword_target_x_ = alastor_x_ + sign * clamped_range;
    sword_spin_left_ = static_cast<float>(config_.sword_spin_duration);
    sword_tick_accum_ = 0u;
    return true;
}

bool VjDecompHeroAlastorDevilFx::trigger_sword_recall() noexcept {
    if (sword_state_ != AlastorFxSwordState::Outbound && sword_state_ != AlastorFxSwordState::Spinning) {
        return false;
    }
    sword_state_ = AlastorFxSwordState::Recalling;
    ++total_sword_recalls_;
    return true;
}

bool VjDecompHeroAlastorDevilFx::activate_devil_vortex(float center_x, float center_y, uint16_t duration_frames) noexcept {
    if (duration_frames == 0u) {
        return false;
    }
    vortex_active_ = true;
    vortex_x_ = center_x;
    vortex_y_ = center_y;
    vortex_frames_left_ = static_cast<float>(duration_frames);
    vortex_tick_accum_ = 0u;
    return true;
}

int32_t VjDecompHeroAlastorDevilFx::execute_stinger_trail(
    float start_x,
    float end_x,
    float y,
    VfxMode vfx_mode,
    std::vector<AlastorFxTarget>& targets
) noexcept {
    const float lo_x = (start_x < end_x) ? start_x : end_x;
    const float hi_x = (start_x < end_x) ? end_x : start_x;
    const float mult = lightning_multiplier_for_mode(vfx_mode);
    const int32_t dmg = static_cast<int32_t>(std::lround(static_cast<float>(config_.stinger_base_damage) * mult));

    set_alastor_position(end_x, y);

    int32_t dealt = 0;
    for (auto& t : targets) {
        if (!t.active) {
            continue;
        }
        if (t.pos_x >= lo_x && t.pos_x <= hi_x && std::fabs(t.pos_y - y) <= config_.stinger_trail_half_height) {
            t.hp -= dmg;
            if (t.hp <= 0) {
                t.hp = 0;
                t.active = false;
            }
            dealt += dmg;
            total_damage_dealt_ += static_cast<int64_t>(dmg);
        }
    }
    return dealt;
}

int32_t VjDecompHeroAlastorDevilFx::apply_aoe_tick(
    float cx,
    float cy,
    float radius,
    int32_t damage,
    bool pull_inward,
    std::vector<AlastorFxTarget>& targets
) noexcept {
    const float r_sq = radius * radius;
    int32_t dealt = 0;
    for (auto& t : targets) {
        if (!t.active) {
            continue;
        }
        const float dx = t.pos_x - cx;
        const float dy = t.pos_y - cy;
        if ((dx * dx + dy * dy) <= r_sq) {
            t.hp -= damage;
            if (t.hp <= 0) {
                t.hp = 0;
                t.active = false;
            }
            if (pull_inward) {
                t.pos_x -= dx * 0.15f;
                t.pos_y -= dy * 0.15f;
            }
            dealt += damage;
            total_damage_dealt_ += static_cast<int64_t>(damage);
        }
    }
    return dealt;
}

AlastorFxStepResult VjDecompHeroAlastorDevilFx::step_frame(
    VfxMode vfx_mode,
    std::vector<AlastorFxTarget>& targets
) noexcept {
    ++total_frames_;
    AlastorFxStepResult res{};
    res.frame_index = total_frames_;
    const float mult = lightning_multiplier_for_mode(vfx_mode);
    const float timer_decay = is_slow_mode(vfx_mode) ? config_.slow_duration_decay : 1.0f;
    res.lightning_multiplier = mult;

    // 1. Update Round Trip / Air Raid sword state machine
    if (sword_state_ == AlastorFxSwordState::Outbound) {
        sword_x_ += sword_dir_x_ * config_.sword_outbound_speed;
        const bool reached = (sword_dir_x_ > 0.0f) ? (sword_x_ >= sword_target_x_) : (sword_x_ <= sword_target_x_);
        if (reached) {
            sword_x_ = sword_target_x_;
            sword_state_ = AlastorFxSwordState::Spinning;
            sword_tick_accum_ = 0u;
        }
    } else if (sword_state_ == AlastorFxSwordState::Spinning) {
        ++sword_tick_accum_;
        if (sword_tick_accum_ >= config_.sword_tick_interval) {
            sword_tick_accum_ = 0u;
            const int32_t tick_dmg = static_cast<int32_t>(std::lround(static_cast<float>(config_.sword_tick_damage) * mult));
            res.damage_dealt_this_frame += apply_aoe_tick(sword_x_, sword_y_, config_.sword_spin_radius, tick_dmg, false, targets);
            ++res.sword_ticks_this_frame;
            ++total_sword_ticks_;
        }
        sword_spin_left_ -= timer_decay;
        if (sword_spin_left_ <= 0.0f) {
            sword_spin_left_ = 0.0f;
            sword_state_ = AlastorFxSwordState::Recalling;
            ++total_sword_recalls_;
        }
    } else if (sword_state_ == AlastorFxSwordState::Recalling) {
        const float dx = alastor_x_ - sword_x_;
        const float dy = alastor_y_ - sword_y_;
        const float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= config_.sword_catch_radius || dist <= config_.sword_recall_speed) {
            sword_x_ = alastor_x_;
            sword_y_ = alastor_y_;
            sword_state_ = AlastorFxSwordState::InHand;
            res.sword_caught_this_frame = true;
        } else {
            sword_x_ += (dx / dist) * config_.sword_recall_speed;
            sword_y_ += (dy / dist) * config_.sword_recall_speed;
        }
    }

    // 2. Update Devil Vortex AoE ticks
    if (vortex_active_) {
        ++vortex_tick_accum_;
        if (vortex_tick_accum_ >= config_.vortex_tick_interval) {
            vortex_tick_accum_ = 0u;
            const int32_t v_dmg = static_cast<int32_t>(std::lround(static_cast<float>(config_.vortex_tick_damage) * mult));
            res.damage_dealt_this_frame += apply_aoe_tick(vortex_x_, vortex_y_, config_.vortex_radius, v_dmg, true, targets);
            ++res.vortex_ticks_this_frame;
            ++total_vortex_ticks_;
        }
        vortex_frames_left_ -= timer_decay;
        if (vortex_frames_left_ <= 0.0f) {
            vortex_frames_left_ = 0.0f;
            vortex_active_ = false;
        }
    }

    res.sword_state = sword_state_;
    res.vortex_active = vortex_active_;
    return res;
}

AlastorFxSnapshot VjDecompHeroAlastorDevilFx::snapshot() const noexcept {
    AlastorFxSnapshot s{};
    s.hero_id = HeroVarId::Alastor;
    s.sword_state = sword_state_;
    s.sword_x = sword_x_;
    s.sword_y = sword_y_;
    s.vortex_active = vortex_active_;
    s.vortex_frames_left = vortex_frames_left_;
    s.total_frames = total_frames_;
    s.total_vortex_ticks = total_vortex_ticks_;
    s.total_sword_ticks = total_sword_ticks_;
    s.total_sword_recalls = total_sword_recalls_;
    s.total_damage_dealt = total_damage_dealt_;
    return s;
}

} // namespace vj::decompiled
