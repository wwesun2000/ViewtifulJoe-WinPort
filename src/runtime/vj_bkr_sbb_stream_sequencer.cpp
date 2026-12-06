#include "vj_bkr_sbb_stream_sequencer.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vj::runtime {

VjBkrSbbStreamSequencer::VjBkrSbbStreamSequencer() {
    reset();
}

void VjBkrSbbStreamSequencer::reset() {
    banks_.clear();
    tracks_.clear();
    primary_            = BkrSeqDeckState{};
    secondary_          = BkrSeqDeckState{};
    vfx_mode_           = BkrSeqVfxMode::Normal;
    current_pitch_      = kBkrSeqNormalPitch;
    target_pitch_       = kBkrSeqNormalPitch;
    pitch_slew_per_sec_ = 4.5f;
    crossfade_active_   = false;
    crossfade_elapsed_  = 0.0f;
    crossfade_duration_ = 0.0f;
    using_fallback_     = false;
    total_steps_        = 0ull;
}

void VjBkrSbbStreamSequencer::register_default_stage_tracks() {
    for (uint32_t i = 0u; i <= 8u; ++i) {
        char id_buf[16]{};
        std::snprintf(id_buf, sizeof(id_buf), "stage%02u", i);

        BkrSeqBankEntry bank{};
        bank.bank_index   = i;
        bank.symbolic_tag = std::string("bkr_") + id_buf;
        bank.entry_offset = i * 4096u;
        bank.entry_bytes  = 4096u;
        bank.track_count  = 1u;
        register_bank_entry(bank);

        BkrSeqTrackDescriptor td{};
        td.track_id         = id_buf;
        td.bank_index       = i;
        td.subsong_index    = 0u;
        td.codec            = BkrSeqCodecKind::DspAdpcm;
        td.sample_rate_hz   = 32000u;
        td.channels         = 2u;
        td.total_frames     = 32000ull * 60ull; // 60s symbolic stream length
        td.loop_start_frame = 32000ull * 4ull;
        td.loop_end_frame   = 32000ull * 56ull;
        td.loop_enabled     = true;
        td.base_gain        = 1.0f;
        register_track(td);
    }
}

bool VjBkrSbbStreamSequencer::register_bank_entry(const BkrSeqBankEntry& entry) {
    if (entry.symbolic_tag.empty()) {
        return false;
    }
    banks_[entry.bank_index] = entry;
    return true;
}

bool VjBkrSbbStreamSequencer::register_track(const BkrSeqTrackDescriptor& desc) {
    if (desc.track_id.empty() || desc.sample_rate_hz == 0u || desc.total_frames == 0ull) {
        return false;
    }
    if (desc.loop_enabled && desc.loop_end_frame != 0ull) {
        if (desc.loop_end_frame <= desc.loop_start_frame || desc.loop_end_frame > desc.total_frames) {
            return false;
        }
    }
    tracks_[desc.track_id] = desc;
    return true;
}

const BkrSeqTrackDescriptor* VjBkrSbbStreamSequencer::find_track(const std::string& track_id) const noexcept {
    const auto it = tracks_.find(track_id);
    return (it == tracks_.end()) ? nullptr : &it->second;
}

const BkrSeqBankEntry* VjBkrSbbStreamSequencer::find_bank(uint32_t bank_index) const noexcept {
    const auto it = banks_.find(bank_index);
    return (it == banks_.end()) ? nullptr : &it->second;
}

float VjBkrSbbStreamSequencer::target_pitch_for_vfx(BkrSeqVfxMode mode) noexcept {
    switch (mode) {
        case BkrSeqVfxMode::Slow:      return kBkrSeqSlowPitch;
        case BkrSeqVfxMode::MachSpeed: return kBkrSeqMachSpeedPitch;
        case BkrSeqVfxMode::Zoom:      return kBkrSeqZoomPitch;
        case BkrSeqVfxMode::Normal:
        default:                       return kBkrSeqNormalPitch;
    }
}

void VjBkrSbbStreamSequencer::set_vfx_mode(BkrSeqVfxMode mode) noexcept {
    vfx_mode_     = mode;
    target_pitch_ = target_pitch_for_vfx(mode);
}

void VjBkrSbbStreamSequencer::set_pitch_slew_rate(float units_per_sec) noexcept {
    if (units_per_sec > 0.05f) {
        pitch_slew_per_sec_ = units_per_sec;
    }
}

bool VjBkrSbbStreamSequencer::play_track(const std::string& track_id, float crossfade_sec) {
    const BkrSeqTrackDescriptor* desc = find_track(track_id);
    if (desc == nullptr) {
        // Safe fallback: mute playback cleanly rather than crashing on unknown track
        primary_            = BkrSeqDeckState{};
        secondary_          = BkrSeqDeckState{};
        crossfade_active_   = false;
        crossfade_elapsed_  = 0.0f;
        crossfade_duration_ = 0.0f;
        using_fallback_     = true;
        return false;
    }

    using_fallback_ = false;
    BkrSeqDeckState incoming{};
    incoming.active   = true;
    incoming.track_id = track_id;
    incoming.volume   = (crossfade_sec > 0.0f && primary_.active) ? 0.0f : desc->base_gain;

    if (crossfade_sec > 0.0f && primary_.active) {
        secondary_          = primary_;
        primary_            = incoming;
        crossfade_active_   = true;
        crossfade_elapsed_  = 0.0f;
        crossfade_duration_ = crossfade_sec;
    } else {
        secondary_          = BkrSeqDeckState{};
        primary_            = incoming;
        crossfade_active_   = false;
        crossfade_elapsed_  = 0.0f;
        crossfade_duration_ = 0.0f;
    }
    return true;
}

void VjBkrSbbStreamSequencer::stop() {
    primary_            = BkrSeqDeckState{};
    secondary_          = BkrSeqDeckState{};
    crossfade_active_   = false;
    crossfade_elapsed_  = 0.0f;
    crossfade_duration_ = 0.0f;
    using_fallback_     = false;
}

void VjBkrSbbStreamSequencer::advance_deck(BkrSeqDeckState& deck, float delta_sec, float pitch_ratio) {
    if (!deck.active || deck.reached_end) {
        return;
    }
    const BkrSeqTrackDescriptor* desc = find_track(deck.track_id);
    if (desc == nullptr) {
        deck.active = false;
        return;
    }

    const double frames_delta = static_cast<double>(delta_sec) *
                                static_cast<double>(desc->sample_rate_hz) *
                                static_cast<double>(pitch_ratio);
    deck.playhead_frame += frames_delta;

    const uint64_t effective_loop_end = (desc->loop_end_frame > 0ull) ? desc->loop_end_frame : desc->total_frames;
    if (desc->loop_enabled && effective_loop_end > desc->loop_start_frame) {
        const double loop_len = static_cast<double>(effective_loop_end - desc->loop_start_frame);
        while (deck.playhead_frame >= static_cast<double>(effective_loop_end)) {
            deck.playhead_frame -= loop_len;
            ++deck.loop_wrap_count;
        }
    } else if (deck.playhead_frame >= static_cast<double>(desc->total_frames)) {
        deck.playhead_frame = static_cast<double>(desc->total_frames);
        deck.reached_end    = true;
        deck.active         = false;
    }
}

BkrSeqStepSnapshot VjBkrSbbStreamSequencer::step(float delta_sec) {
    const float dt = (delta_sec > 0.0f) ? delta_sec : 0.0f;
    ++total_steps_;

    // Smooth pitch envelope slewing toward target_pitch_
    const float max_delta = pitch_slew_per_sec_ * dt;
    const float diff      = target_pitch_ - current_pitch_;
    if (std::fabs(diff) <= max_delta) {
        current_pitch_ = target_pitch_;
    } else {
        current_pitch_ += (diff > 0.0f) ? max_delta : -max_delta;
    }

    // Advance crossfade ramps
    if (crossfade_active_) {
        crossfade_elapsed_ += dt;
        const float t = (crossfade_duration_ > 0.0f)
                            ? std::clamp<float>(crossfade_elapsed_ / crossfade_duration_, 0.0f, 1.0f)
                            : 1.0f;
        const auto* p_desc = find_track(primary_.track_id);
        const auto* s_desc = find_track(secondary_.track_id);
        const float p_gain = (p_desc != nullptr) ? p_desc->base_gain : 1.0f;
        const float s_gain = (s_desc != nullptr) ? s_desc->base_gain : 1.0f;

        primary_.volume   = p_gain * t;
        secondary_.volume = s_gain * (1.0f - t);

        if (t >= 1.0f) {
            crossfade_active_ = false;
            secondary_        = BkrSeqDeckState{};
        }
    }

    advance_deck(primary_, dt, current_pitch_);
    if (secondary_.active) {
        advance_deck(secondary_, dt, current_pitch_);
    }

    return snapshot();
}

BkrSeqStepSnapshot VjBkrSbbStreamSequencer::snapshot() const {
    BkrSeqStepSnapshot snap{};
    snap.primary          = primary_;
    snap.secondary        = secondary_;
    snap.vfx_mode         = vfx_mode_;
    snap.current_pitch    = current_pitch_;
    snap.target_pitch     = target_pitch_;
    snap.crossfade_active = crossfade_active_;
    snap.crossfade_progress =
        (!crossfade_active_ || crossfade_duration_ <= 0.0f)
            ? 1.0f
            : std::clamp<float>(crossfade_elapsed_ / crossfade_duration_, 0.0f, 1.0f);
    snap.using_fallback = using_fallback_;
    snap.total_steps    = total_steps_;
    return snap;
}

} // namespace vj::runtime
