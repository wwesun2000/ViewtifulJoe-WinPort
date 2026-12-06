#include "vj_decomp_player_combat_moves.hpp"

#include <cmath>

namespace vj::decompiled {

void VjDecompPlayerCombatMoves::reset() noexcept {
    active_move_        = PlayerMoveKind::Idle;
    move_frame_         = 0u;
    total_move_frames_  = 0u;
    cancel_open_frame_  = 0u;
    iframes_remaining_  = 0u;
    air_jump_available_ = true;
    combo_chain_len_    = 0u;
    locked_targets_     = 0u;
    last_move_damage_   = 0;
    total_steps_        = 0ull;
}

PlayerMoveFrameSpec VjDecompPlayerCombatMoves::spec_for_move(PlayerMoveKind move) noexcept {
    switch (move) {
        case PlayerMoveKind::Punch1:           return {3u, 3u, 6u, 5u, 0u, 12, 1u};
        case PlayerMoveKind::Punch2:           return {3u, 4u, 7u, 6u, 0u, 16, 1u};
        case PlayerMoveKind::Punch3:           return {5u, 5u, 12u, 9u, 0u, 28, 1u};
        case PlayerMoveKind::Kick1:            return {4u, 4u, 7u, 6u, 0u, 14, 1u};
        case PlayerMoveKind::Kick2:            return {4u, 4u, 8u, 7u, 0u, 18, 1u};
        case PlayerMoveKind::Kick3:            return {6u, 5u, 13u, 10u, 0u, 32, 1u};
        case PlayerMoveKind::DoubleJump:       return {1u, 10u, 4u, 2u, 0u, 0, 0u};
        case PlayerMoveKind::Sliding:          return {3u, 8u, 10u, 7u, 0u, 22, 1u};
        case PlayerMoveKind::Ukemi:            return {1u, 12u, 4u, 10u, 16u, 0, 0u};
        case PlayerMoveKind::AirJoe:           return {4u, 8u, 10u, 8u, 0u, 34, 2u};
        case PlayerMoveKind::RedHotOneHundred: return {2u, 24u, 12u, 20u, 0u, 6, 12u};
        case PlayerMoveKind::Voomerang:        return {5u, 10u, 8u, 10u, 0u, 26, 2u};
        case PlayerMoveKind::ShockingPink:     return {6u, 12u, 10u, 12u, 0u, 42, 1u};
        case PlayerMoveKind::ViewtifulForever: return {4u, 18u, 14u, 20u, 24u, 55, 1u};
        case PlayerMoveKind::Idle:
        default:                               return {0u, 0u, 0u, 0u, 0u, 0, 0u};
    }
}

bool VjDecompPlayerCombatMoves::is_move_unlocked(PlayerMoveKind move) const noexcept {
    switch (move) {
        case PlayerMoveKind::Sliding:          return unlocks_.sliding_rank > 0u;
        case PlayerMoveKind::Ukemi:            return unlocks_.ukemi_rank > 0u;
        case PlayerMoveKind::AirJoe:           return unlocks_.air_joe_rank > 0u;
        case PlayerMoveKind::RedHotOneHundred: return unlocks_.red_hot_one_hundred_rank > 0u;
        case PlayerMoveKind::Voomerang:        return unlocks_.voomerang_rank > 0u;
        case PlayerMoveKind::ShockingPink:     return unlocks_.shocking_pink_rank > 0u;
        case PlayerMoveKind::ViewtifulForever: return unlocks_.viewtiful_forever_rank > 0u;
        default:                               return true;
    }
}

bool VjDecompPlayerCombatMoves::can_cancel_into(
    PlayerMoveKind next_move,
    const PlayerMoveVfxContext& vfx
) const noexcept {
    if (next_move == PlayerMoveKind::Idle || !is_move_unlocked(next_move)) {
        return false;
    }

    // Contextual prerequisites
    if (next_move == PlayerMoveKind::DoubleJump && (!vfx.airborne || !air_jump_available_)) {
        return false;
    }
    if (next_move == PlayerMoveKind::Ukemi && !vfx.in_knockback) {
        return false;
    }
    if (next_move == PlayerMoveKind::AirJoe && !vfx.airborne) {
        return false;
    }
    if (next_move == PlayerMoveKind::RedHotOneHundred && !(vfx.zoom_active || vfx.mach_speed_active)) {
        return false;
    }
    if (next_move == PlayerMoveKind::ViewtifulForever && !(vfx.slow_active && vfx.zoom_active)) {
        return false;
    }

    if (active_move_ == PlayerMoveKind::Idle) {
        return true;
    }
    if (next_move == PlayerMoveKind::Ukemi && vfx.in_knockback) {
        return true; // Ukemi always cancels knockback immediately
    }

    if (move_frame_ < cancel_open_frame_) {
        return false;
    }

    // Combo cancel tree transitions
    if (active_move_ == PlayerMoveKind::Punch1 &&
        (next_move == PlayerMoveKind::Punch2 || next_move == PlayerMoveKind::Kick1 ||
         next_move == PlayerMoveKind::Sliding || next_move == PlayerMoveKind::RedHotOneHundred ||
         next_move == PlayerMoveKind::ViewtifulForever)) {
        return true;
    }
    if (active_move_ == PlayerMoveKind::Punch2 &&
        (next_move == PlayerMoveKind::Punch3 || next_move == PlayerMoveKind::Kick2 ||
         next_move == PlayerMoveKind::RedHotOneHundred || next_move == PlayerMoveKind::ViewtifulForever)) {
        return true;
    }
    if (active_move_ == PlayerMoveKind::Kick1 &&
        (next_move == PlayerMoveKind::Kick2 || next_move == PlayerMoveKind::Punch2 ||
         next_move == PlayerMoveKind::AirJoe || next_move == PlayerMoveKind::Sliding)) {
        return true;
    }
    if (active_move_ == PlayerMoveKind::Kick2 &&
        (next_move == PlayerMoveKind::Kick3 || next_move == PlayerMoveKind::AirJoe ||
         next_move == PlayerMoveKind::ViewtifulForever)) {
        return true;
    }
    if (active_move_ == PlayerMoveKind::Sliding &&
        (next_move == PlayerMoveKind::AirJoe || next_move == PlayerMoveKind::Punch1 ||
         next_move == PlayerMoveKind::DoubleJump)) {
        return true;
    }
    if (active_move_ == PlayerMoveKind::DoubleJump &&
        (next_move == PlayerMoveKind::AirJoe || next_move == PlayerMoveKind::Kick1 ||
         next_move == PlayerMoveKind::Voomerang || next_move == PlayerMoveKind::ShockingPink)) {
        return true;
    }
    return false;
}

int32_t VjDecompPlayerCombatMoves::compute_move_damage(
    PlayerMoveKind move,
    const PlayerMoveVfxContext& vfx
) const noexcept {
    const PlayerMoveFrameSpec spec = spec_for_move(move);
    if (spec.base_damage <= 0 || spec.flurry_hits == 0u) {
        return 0;
    }

    float mult = 1.0f;
    if (vfx.slow_active && vfx.zoom_active) {
        mult *= 2.00f;
    } else if (vfx.slow_active) {
        mult *= 1.40f;
    } else if (vfx.zoom_active) {
        mult *= 1.35f;
    }

    if (vfx.mach_speed_active) {
        mult *= (1.15f + 0.10f * static_cast<float>(unlocks_.mach_speed_level));
    }

    uint32_t hit_mult = spec.flurry_hits;
    if (move == PlayerMoveKind::ViewtifulForever) {
        const uint32_t targets = (vfx.locked_targets == 0u) ? 1u : ((vfx.locked_targets > 8u) ? 8u : vfx.locked_targets);
        hit_mult = targets;
    }

    const float total = static_cast<float>(spec.base_damage) * static_cast<float>(hit_mult) * mult;
    return static_cast<int32_t>(std::lround(total));
}

bool VjDecompPlayerCombatMoves::request_move(
    PlayerMoveKind next_move,
    const PlayerMoveVfxContext& vfx
) noexcept {
    if (!can_cancel_into(next_move, vfx)) {
        return false;
    }

    const PlayerMoveFrameSpec spec = spec_for_move(next_move);
    const bool chained             = (active_move_ != PlayerMoveKind::Idle);

    active_move_       = next_move;
    move_frame_        = 0u;
    total_move_frames_ = static_cast<uint16_t>(spec.startup_frames + spec.active_frames + spec.recovery_frames);
    cancel_open_frame_ = spec.cancel_open_at;
    if (spec.iframe_duration > iframes_remaining_) {
        iframes_remaining_ = spec.iframe_duration;
    }
    if (next_move == PlayerMoveKind::DoubleJump) {
        air_jump_available_ = false;
    }

    combo_chain_len_  = chained ? (combo_chain_len_ + 1u) : 1u;
    locked_targets_   = (next_move == PlayerMoveKind::ViewtifulForever)
                            ? ((vfx.locked_targets == 0u) ? 1u : ((vfx.locked_targets > 8u) ? 8u : vfx.locked_targets))
                            : 0u;
    last_move_damage_ = compute_move_damage(next_move, vfx);
    return true;
}

PlayerMoveStateSnapshot VjDecompPlayerCombatMoves::step_frame(bool grounded) noexcept {
    ++total_steps_;
    if (grounded) {
        air_jump_available_ = true;
    }
    if (iframes_remaining_ > 0u) {
        --iframes_remaining_;
    }

    if (active_move_ != PlayerMoveKind::Idle) {
        ++move_frame_;
        if (move_frame_ >= total_move_frames_) {
            active_move_       = PlayerMoveKind::Idle;
            move_frame_        = 0u;
            total_move_frames_ = 0u;
            cancel_open_frame_ = 0u;
            combo_chain_len_   = 0u;
            locked_targets_    = 0u;
        }
    }

    return snapshot();
}

PlayerMoveStateSnapshot VjDecompPlayerCombatMoves::snapshot() const noexcept {
    PlayerMoveStateSnapshot s{};
    s.active_move        = active_move_;
    s.move_frame         = move_frame_;
    s.total_move_frames  = total_move_frames_;
    s.iframes_remaining  = iframes_remaining_;
    s.in_cancel_window   = (active_move_ != PlayerMoveKind::Idle) && (move_frame_ >= cancel_open_frame_);
    s.air_jump_available = air_jump_available_;
    s.combo_chain_len    = combo_chain_len_;
    s.locked_targets     = locked_targets_;
    s.last_move_damage   = last_move_damage_;
    s.total_steps        = total_steps_;
    return s;
}

} // namespace vj::decompiled
