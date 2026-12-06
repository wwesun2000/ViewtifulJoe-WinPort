#include "vj_decomp_sound_trigger_router.hpp"

#include <algorithm>

namespace vj::decompiled {

VjDecompSoundTriggerRouter::VjDecompSoundTriggerRouter(size_t max_cues_per_frame) noexcept
    : max_cues_per_frame_(max_cues_per_frame > 0u ? max_cues_per_frame : 1u) {
    reset();
}

void VjDecompSoundTriggerRouter::reset() noexcept {
    frame_index_ = 0ull;
    vfx_mode_    = SndTrigVfxPitchMode::Normal;
    cooldown_frames_.fill(2u);
    cooldown_frames_[static_cast<size_t>(SndTrigCue::Henshin)]          = 8u;
    cooldown_frames_[static_cast<size_t>(SndTrigCue::CalloutViewtiful)] = 6u;
    cooldown_frames_[static_cast<size_t>(SndTrigCue::MenuConfirm)]      = 1u;
    last_emitted_frame_.fill(0ull);
    has_emitted_.fill(false);
    submitted_this_frame_.fill(false);
    pending_.clear();
    stats_ = {};
}

void VjDecompSoundTriggerRouter::set_cue_cooldown_frames(
    SndTrigCue cue,
    uint32_t cooldown_frames
) noexcept {
    const size_t idx = static_cast<size_t>(cue);
    if (idx < kSndTrigCueCount) {
        cooldown_frames_[idx] = cooldown_frames;
    }
}

bool VjDecompSoundTriggerRouter::submit_cue(SndTrigCue cue, float gain_scale) {
    const size_t idx = static_cast<size_t>(cue);
    if (idx >= kSndTrigCueCount) {
        return false;
    }
    stats_.total_submitted += 1ull;

    if (submitted_this_frame_[idx]) {
        stats_.deduped_same_frame += 1ull;
        return false;
    }

    if (has_emitted_[idx] && cooldown_frames_[idx] > 0u) {
        const uint64_t elapsed = frame_index_ - last_emitted_frame_[idx];
        if (elapsed < static_cast<uint64_t>(cooldown_frames_[idx])) {
            stats_.suppressed_cooldown += 1ull;
            return false;
        }
    }

    submitted_this_frame_[idx] = true;
    PendingEntry e{};
    e.cue        = cue;
    e.gain_scale = std::clamp<float>(gain_scale, 0.0f, 2.0f);
    pending_.push_back(e);
    return true;
}

std::vector<SndTrigCommand> VjDecompSoundTriggerRouter::flush_frame() {
    std::stable_sort(
        pending_.begin(),
        pending_.end(),
        [](const PendingEntry& a, const PendingEntry& b) {
            return default_priority(a.cue) > default_priority(b.cue);
        }
    );

    std::vector<SndTrigCommand> emitted;
    const size_t emit_limit = std::min<size_t>(pending_.size(), max_cues_per_frame_);
    emitted.reserve(emit_limit);

    for (size_t i = 0u; i < pending_.size(); ++i) {
        if (i >= emit_limit) {
            stats_.dropped_voice_cap += 1ull;
            continue;
        }
        const auto& p = pending_[i];
        const size_t idx = static_cast<size_t>(p.cue);

        SndTrigCommand cmd{};
        cmd.frame_index = frame_index_;
        cmd.cue         = p.cue;
        cmd.bus         = default_bus(p.cue);
        cmd.priority    = default_priority(p.cue);
        cmd.pitch_ratio = resolve_cue_pitch(p.cue);
        cmd.gain_linear = p.gain_scale;
        cmd.bgm_pitch   = resolve_bgm_pitch();
        cmd.bgm_lpf_hz  = resolve_bgm_lpf_hz();

        emitted.push_back(cmd);
        has_emitted_[idx]        = true;
        last_emitted_frame_[idx] = frame_index_;
        stats_.total_emitted    += 1ull;
    }

    pending_.clear();
    submitted_this_frame_.fill(false);
    frame_index_ += 1ull;
    return emitted;
}

uint8_t VjDecompSoundTriggerRouter::default_priority(SndTrigCue cue) noexcept {
    switch (cue) {
        case SndTrigCue::Henshin:          return 100u;
        case SndTrigCue::BossStun:         return 90u;
        case SndTrigCue::CalloutViewtiful: return 85u;
        case SndTrigCue::ZoomStrike:       return 75u;
        case SndTrigCue::SlowEnter:        return 70u;
        case SndTrigCue::MachIgnite:       return 65u;
        case SndTrigCue::DodgeSkull:       return 60u;
        case SndTrigCue::MenuConfirm:      return 50u;
        default:                           return 10u;
    }
}

SndTrigBus VjDecompSoundTriggerRouter::default_bus(SndTrigCue cue) noexcept {
    switch (cue) {
        case SndTrigCue::Henshin:
        case SndTrigCue::CalloutViewtiful:
            return SndTrigBus::Voice;
        case SndTrigCue::MenuConfirm:
            return SndTrigBus::Ui;
        default:
            return SndTrigBus::Se;
    }
}

std::string_view VjDecompSoundTriggerRouter::cue_to_string(SndTrigCue cue) noexcept {
    switch (cue) {
        case SndTrigCue::Henshin:          return "Henshin";
        case SndTrigCue::SlowEnter:        return "SlowEnter";
        case SndTrigCue::MachIgnite:       return "MachIgnite";
        case SndTrigCue::ZoomStrike:       return "ZoomStrike";
        case SndTrigCue::DodgeSkull:       return "DodgeSkull";
        case SndTrigCue::BossStun:         return "BossStun";
        case SndTrigCue::CalloutViewtiful: return "CalloutViewtiful";
        case SndTrigCue::MenuConfirm:      return "MenuConfirm";
        default:                           return "Unknown";
    }
}

float VjDecompSoundTriggerRouter::resolve_cue_pitch(SndTrigCue cue) const noexcept {
    if (default_bus(cue) == SndTrigBus::Ui) {
        return 1.0f; // UI sounds stay unpitched regardless of VFX time dilation
    }
    switch (vfx_mode_) {
        case SndTrigVfxPitchMode::Slow:
            return (default_bus(cue) == SndTrigBus::Voice) ? 0.68f : 0.60f;
        case SndTrigVfxPitchMode::MachSpeed:
            return 1.25f;
        case SndTrigVfxPitchMode::Normal:
        default:
            return 1.0f;
    }
}

float VjDecompSoundTriggerRouter::resolve_bgm_pitch() const noexcept {
    switch (vfx_mode_) {
        case SndTrigVfxPitchMode::Slow:      return 0.72f;
        case SndTrigVfxPitchMode::MachSpeed: return 1.18f;
        case SndTrigVfxPitchMode::Normal:
        default:                             return 1.0f;
    }
}

float VjDecompSoundTriggerRouter::resolve_bgm_lpf_hz() const noexcept {
    switch (vfx_mode_) {
        case SndTrigVfxPitchMode::Slow:      return 2400.0f;
        case SndTrigVfxPitchMode::MachSpeed: return 18000.0f;
        case SndTrigVfxPitchMode::Normal:
        default:                             return 16000.0f;
    }
}

} // namespace vj::decompiled
