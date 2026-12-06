#include "decompiled/vj_decomp_input_buffer_grace.hpp"

#include <algorithm>

namespace vj::decompiled {

VjDecompInputBufferGrace::VjDecompInputBufferGrace(const InputBufConfig& config) noexcept {
    set_config(config);
    reset();
}

void VjDecompInputBufferGrace::reset() noexcept {
    current_frame_ = 0ull;
    ring_.fill(InputBufEntry{});
    ring_write_idx_ = 0u;
    mash_timestamps_.fill(0ull);
    mash_write_idx_ = 0u;
    mash_stored_count_ = 0u;
    dodge_grace_frames_left_ = 0u;
    counter_grace_frames_left_ = 0u;
    total_inputs_buffered_ = 0ull;
    total_inputs_consumed_ = 0ull;
    total_inputs_expired_ = 0ull;
}

void VjDecompInputBufferGrace::set_config(const InputBufConfig& config) noexcept {
    config_ = config;
    if (config_.buffer_lifetime_frames == 0u) {
        config_.buffer_lifetime_frames = 1u;
    } else if (config_.buffer_lifetime_frames > static_cast<uint16_t>(kInputBufWindowFrames)) {
        config_.buffer_lifetime_frames = static_cast<uint16_t>(kInputBufWindowFrames);
    }
    if (config_.mash_window_frames == 0u) {
        config_.mash_window_frames = 1u;
    }
    if (config_.mash_tier1_presses == 0u) {
        config_.mash_tier1_presses = 1u;
    }
    if (config_.mash_tier2_presses < config_.mash_tier1_presses) {
        config_.mash_tier2_presses = config_.mash_tier1_presses;
    }
}

void VjDecompInputBufferGrace::advance_frame_and_prune() noexcept {
    ++current_frame_;

    if (dodge_grace_frames_left_ > 0u) {
        --dodge_grace_frames_left_;
    }
    if (counter_grace_frames_left_ > 0u) {
        --counter_grace_frames_left_;
    }

    const uint64_t lifetime = static_cast<uint64_t>(config_.buffer_lifetime_frames);
    for (auto& entry : ring_) {
        if (entry.command != InputBufCommand::None && !entry.consumed) {
            const uint64_t age = current_frame_ - entry.captured_frame;
            if (age >= lifetime) {
                entry.command = InputBufCommand::None;
                entry.consumed = true;
                ++total_inputs_expired_;
            }
        }
    }
}

void VjDecompInputBufferGrace::enqueue_command(
    InputBufCommand cmd,
    uint32_t held_mask,
    uint32_t trig_mask
) noexcept {
    if (cmd == InputBufCommand::None) {
        return;
    }

    auto& slot = ring_[ring_write_idx_];
    if (slot.command != InputBufCommand::None && !slot.consumed) {
        ++total_inputs_expired_;
    }

    slot.captured_frame = current_frame_;
    slot.raw_trig_mask = trig_mask;
    slot.command = cmd;
    slot.vfx_slow_held = (held_mask & kInputBufBitSlow) != 0u;
    slot.vfx_mach_held = (held_mask & kInputBufBitMach) != 0u;
    slot.vfx_zoom_held = (held_mask & kInputBufBitZoom) != 0u;
    slot.consumed = false;

    ring_write_idx_ = (ring_write_idx_ + 1u) % kInputBufWindowFrames;
    ++total_inputs_buffered_;
}

void VjDecompInputBufferGrace::record_mash_press() noexcept {
    mash_timestamps_[mash_write_idx_] = current_frame_;
    mash_write_idx_ = (mash_write_idx_ + 1u) % kMashRingCapacity;
    if (mash_stored_count_ < kMashRingCapacity) {
        ++mash_stored_count_;
    }
}

void VjDecompInputBufferGrace::push_frame_edges(const vj::runtime::SiPadCtrlEdgeState& edges) noexcept {
    push_frame_masks(edges.held, edges.trig);
}

void VjDecompInputBufferGrace::push_frame_masks(uint32_t held_mask, uint32_t trig_mask) noexcept {
    advance_frame_and_prune();

    if ((trig_mask & kInputBufBitPunch) != 0u) {
        enqueue_command(InputBufCommand::Punch, held_mask, trig_mask);
        record_mash_press();
    }
    if ((trig_mask & kInputBufBitKick) != 0u) {
        enqueue_command(InputBufCommand::Kick, held_mask, trig_mask);
        record_mash_press();
    }
    if ((trig_mask & kInputBufBitJump) != 0u) {
        enqueue_command(InputBufCommand::Jump, held_mask, trig_mask);
    }
    const uint32_t vfx_bits = kInputBufBitSlow | kInputBufBitMach | kInputBufBitZoom;
    if ((trig_mask & vfx_bits) != 0u) {
        enqueue_command(InputBufCommand::VfxCancel, held_mask, trig_mask);
    }
    if ((trig_mask & kInputBufBitDodgeHigh) != 0u) {
        enqueue_command(InputBufCommand::DodgeHigh, held_mask, trig_mask);
    }
    if ((trig_mask & kInputBufBitDodgeLow) != 0u) {
        enqueue_command(InputBufCommand::DodgeLow, held_mask, trig_mask);
    }
}

PlayerMoveKind VjDecompInputBufferGrace::resolve_move_for_command(
    InputBufCommand cmd,
    const PlayerMoveStateSnapshot& move_state,
    const PlayerMoveVfxContext& vfx_ctx,
    const PlayerMoveUnlockRanks& unlocks
) noexcept {
    switch (cmd) {
        case InputBufCommand::Punch:
            if (vfx_ctx.slow_active && vfx_ctx.zoom_active && unlocks.red_hot_one_hundred_rank > 0u) {
                return PlayerMoveKind::RedHotOneHundred;
            }
            if (vfx_ctx.airborne && unlocks.air_joe_rank > 0u) {
                return PlayerMoveKind::AirJoe;
            }
            if (move_state.active_move == PlayerMoveKind::Punch1) {
                return PlayerMoveKind::Punch2;
            }
            if (move_state.active_move == PlayerMoveKind::Punch2) {
                return PlayerMoveKind::Punch3;
            }
            return PlayerMoveKind::Punch1;

        case InputBufCommand::Kick:
            if (move_state.active_move == PlayerMoveKind::Kick1) {
                return PlayerMoveKind::Kick2;
            }
            if (move_state.active_move == PlayerMoveKind::Kick2) {
                return PlayerMoveKind::Kick3;
            }
            return PlayerMoveKind::Kick1;

        case InputBufCommand::Jump:
            if (vfx_ctx.in_knockback && unlocks.ukemi_rank > 0u) {
                return PlayerMoveKind::Ukemi;
            }
            if (vfx_ctx.airborne && move_state.air_jump_available) {
                return PlayerMoveKind::DoubleJump;
            }
            return PlayerMoveKind::DoubleJump;

        case InputBufCommand::VfxCancel:
            if (vfx_ctx.zoom_active && vfx_ctx.slow_active && unlocks.viewtiful_forever_rank > 0u) {
                return PlayerMoveKind::ViewtifulForever;
            }
            if (vfx_ctx.mach_speed_active && unlocks.red_hot_one_hundred_rank > 0u) {
                return PlayerMoveKind::RedHotOneHundred;
            }
            return PlayerMoveKind::Idle;

        case InputBufCommand::DodgeHigh:
        case InputBufCommand::DodgeLow:
            if (vfx_ctx.in_knockback && unlocks.ukemi_rank > 0u) {
                return PlayerMoveKind::Ukemi;
            }
            return PlayerMoveKind::Idle;

        case InputBufCommand::None:
        default:
            return PlayerMoveKind::Idle;
    }
}

InputBufConsumeResult VjDecompInputBufferGrace::try_consume_cancel(
    const PlayerMoveStateSnapshot& move_state,
    const PlayerMoveVfxContext& vfx_ctx,
    const PlayerMoveUnlockRanks& unlocks
) noexcept {
    InputBufConsumeResult result{};
    const bool can_accept =
        (move_state.active_move == PlayerMoveKind::Idle) || move_state.in_cancel_window;
    if (!can_accept) {
        return result;
    }

    const uint64_t lifetime = static_cast<uint64_t>(config_.buffer_lifetime_frames);
    size_t best_idx = kInputBufWindowFrames;
    uint64_t oldest_frame = UINT64_MAX;

    for (size_t i = 0u; i < kInputBufWindowFrames; ++i) {
        const auto& entry = ring_[i];
        if (entry.command == InputBufCommand::None || entry.consumed) {
            continue;
        }
        const uint64_t age = current_frame_ - entry.captured_frame;
        if (age >= lifetime) {
            continue;
        }
        if (entry.command == InputBufCommand::DodgeHigh || entry.command == InputBufCommand::DodgeLow) {
            if (!vfx_ctx.in_knockback || unlocks.ukemi_rank == 0u) {
                continue;
            }
        }
        if (entry.captured_frame < oldest_frame) {
            oldest_frame = entry.captured_frame;
            best_idx = i;
        }
    }

    if (best_idx == kInputBufWindowFrames) {
        return result;
    }

    auto& chosen = ring_[best_idx];
    const uint64_t age = current_frame_ - chosen.captured_frame;
    result.consumed = true;
    result.command = chosen.command;
    result.resolved_move = resolve_move_for_command(chosen.command, move_state, vfx_ctx, unlocks);
    result.input_age_frames = static_cast<uint16_t>(age);

    chosen.consumed = true;
    chosen.command = InputBufCommand::None;
    ++total_inputs_consumed_;
    return result;
}

InputBufConsumeResult VjDecompInputBufferGrace::try_consume_command(InputBufCommand target_cmd) noexcept {
    InputBufConsumeResult result{};
    if (target_cmd == InputBufCommand::None) {
        return result;
    }

    const uint64_t lifetime = static_cast<uint64_t>(config_.buffer_lifetime_frames);
    size_t best_idx = kInputBufWindowFrames;
    uint64_t oldest_frame = UINT64_MAX;

    for (size_t i = 0u; i < kInputBufWindowFrames; ++i) {
        const auto& entry = ring_[i];
        if (entry.command != target_cmd || entry.consumed) {
            continue;
        }
        const uint64_t age = current_frame_ - entry.captured_frame;
        if (age >= lifetime) {
            continue;
        }
        if (entry.captured_frame < oldest_frame) {
            oldest_frame = entry.captured_frame;
            best_idx = i;
        }
    }

    if (best_idx == kInputBufWindowFrames) {
        return result;
    }

    auto& chosen = ring_[best_idx];
    result.consumed = true;
    result.command = chosen.command;
    result.resolved_move = PlayerMoveKind::Idle;
    result.input_age_frames = static_cast<uint16_t>(current_frame_ - chosen.captured_frame);

    chosen.consumed = true;
    chosen.command = InputBufCommand::None;
    ++total_inputs_consumed_;
    return result;
}

void VjDecompInputBufferGrace::open_dodge_grace(bool slow_active) noexcept {
    const uint16_t bonus = slow_active ? config_.base_dodge_grace_frames : static_cast<uint16_t>(0u);
    const uint16_t target = static_cast<uint16_t>(config_.base_dodge_grace_frames + bonus);
    if (target > dodge_grace_frames_left_) {
        dodge_grace_frames_left_ = target;
    }
}

bool VjDecompInputBufferGrace::try_trigger_dodge_counter(bool slow_active) noexcept {
    if (dodge_grace_frames_left_ == 0u) {
        return false;
    }
    const auto high_hit = try_consume_command(InputBufCommand::DodgeHigh);
    const auto low_hit = high_hit.consumed
        ? InputBufConsumeResult{}
        : try_consume_command(InputBufCommand::DodgeLow);

    if (!high_hit.consumed && !low_hit.consumed) {
        return false;
    }

    dodge_grace_frames_left_ = 0u;
    const uint16_t slow_bonus = slow_active ? config_.slow_counter_grace_bonus : static_cast<uint16_t>(0u);
    counter_grace_frames_left_ = static_cast<uint16_t>(config_.base_counter_grace_frames + slow_bonus);
    return true;
}

bool VjDecompInputBufferGrace::consume_counter_grace() noexcept {
    if (counter_grace_frames_left_ == 0u) {
        return false;
    }
    counter_grace_frames_left_ = 0u;
    return true;
}

InputBufMashStatus VjDecompInputBufferGrace::evaluate_mash_status() const noexcept {
    InputBufMashStatus st{};
    const uint64_t window = static_cast<uint64_t>(config_.mash_window_frames);
    uint32_t recent = 0u;

    for (size_t i = 0u; i < mash_stored_count_; ++i) {
        const uint64_t ts = mash_timestamps_[i];
        if (ts > 0ull && current_frame_ >= ts && (current_frame_ - ts) < window) {
            ++recent;
        }
    }

    st.recent_press_count = recent;
    const float window_seconds = static_cast<float>(config_.mash_window_frames) / 60.0f;
    st.presses_per_second = (window_seconds > 0.0f) ? (static_cast<float>(recent) / window_seconds) : 0.0f;

    if (recent >= static_cast<uint32_t>(config_.mash_tier2_presses)) {
        st.acceleration_tier = 2u;
        st.flurry_speed_scale = 2.0f;
        st.bonus_flurry_hits = 6u;
        st.threshold_reached = true;
    } else if (recent >= static_cast<uint32_t>(config_.mash_tier1_presses)) {
        st.acceleration_tier = 1u;
        st.flurry_speed_scale = 1.5f;
        st.bonus_flurry_hits = 3u;
        st.threshold_reached = true;
    } else {
        st.acceleration_tier = 0u;
        st.flurry_speed_scale = 1.0f;
        st.bonus_flurry_hits = 0u;
        st.threshold_reached = false;
    }

    return st;
}

size_t VjDecompInputBufferGrace::pending_count() const noexcept {
    size_t count = 0u;
    const uint64_t lifetime = static_cast<uint64_t>(config_.buffer_lifetime_frames);
    for (const auto& entry : ring_) {
        if (entry.command != InputBufCommand::None && !entry.consumed) {
            if ((current_frame_ - entry.captured_frame) < lifetime) {
                ++count;
            }
        }
    }
    return count;
}

InputBufGraceSnapshot VjDecompInputBufferGrace::snapshot() const noexcept {
    InputBufGraceSnapshot snap{};
    snap.current_frame = current_frame_;
    snap.buffered_pending_count = pending_count();
    snap.total_inputs_buffered = total_inputs_buffered_;
    snap.total_inputs_consumed = total_inputs_consumed_;
    snap.total_inputs_expired = total_inputs_expired_;
    snap.dodge_grace_frames_left = dodge_grace_frames_left_;
    snap.counter_grace_frames_left = counter_grace_frames_left_;
    snap.dodge_grace_active = (dodge_grace_frames_left_ > 0u);
    snap.counter_grace_active = (counter_grace_frames_left_ > 0u);
    snap.mash = evaluate_mash_status();
    return snap;
}

} // namespace vj::decompiled
