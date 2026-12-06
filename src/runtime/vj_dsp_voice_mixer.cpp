#include "vj_dsp_voice_mixer.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

namespace {

constexpr double kPi    = 3.14159265358979323846;
constexpr double kTwoPi = 6.28318530717958647692;

inline float ms_to_step(float ms, uint32_t sample_rate) noexcept {
    if (ms <= 0.05f) {
        return 1.0f;
    }
    const double samples = (static_cast<double>(ms) * 0.001) * static_cast<double>(sample_rate);
    return static_cast<float>(1.0 / std::max(1.0, samples));
}

} // namespace

VjDspVoiceMixer::VjDspVoiceMixer(uint32_t output_sample_rate_hz) noexcept
    : output_rate_hz_(std::max(8000u, output_sample_rate_hz)) {
    reset();
}

void VjDspVoiceMixer::reset() noexcept {
    for (auto& v : voices_) {
        v = VoiceSlot{};
    }
    vfx_mode_        = VfxTimeScaleMode::Normal;
    next_handle_     = 1u;
    age_counter_     = 1u;
    total_allocated_ = 0u;
    stolen_voices_   = 0u;
    rejected_voices_ = 0u;
    frames_mixed_    = 0u;
}

float VjDspVoiceMixer::pitch_scale_for_vfx(VfxTimeScaleMode mode) noexcept {
    switch (mode) {
        case VfxTimeScaleMode::Normal:    return 1.0f;
        case VfxTimeScaleMode::Slow:      return 0.5f;
        case VfxTimeScaleMode::MachSpeed: return 1.25f;
    }
    return 1.0f;
}

void VjDspVoiceMixer::set_vfx_time_scale(VfxTimeScaleMode mode) noexcept {
    vfx_mode_ = mode;
}

int VjDspVoiceMixer::find_slot_for_allocation(uint8_t new_priority, bool& out_was_stolen) const noexcept {
    out_was_stolen = false;
    for (size_t i = 0u; i < kMaxDspVoices; ++i) {
        if (!voices_[i].active) {
            return static_cast<int>(i);
        }
    }

    // All 64 voices active: select lowest-priority steal candidate (Release phase preferred, then lowest prio, then oldest)
    int best_idx = -1;
    for (size_t i = 0u; i < kMaxDspVoices; ++i) {
        const auto& v = voices_[i];
        const bool can_steal = (v.desc.priority < new_priority) ||
                               (v.desc.priority == new_priority && v.phase == AdsrPhase::Release);
        if (!can_steal) {
            continue;
        }
        if (best_idx < 0) {
            best_idx = static_cast<int>(i);
            continue;
        }
        const auto& cur = voices_[static_cast<size_t>(best_idx)];
        const bool v_rel   = (v.phase == AdsrPhase::Release);
        const bool cur_rel = (cur.phase == AdsrPhase::Release);
        if (v_rel != cur_rel) {
            if (v_rel) { best_idx = static_cast<int>(i); }
        } else if (v.desc.priority != cur.desc.priority) {
            if (v.desc.priority < cur.desc.priority) { best_idx = static_cast<int>(i); }
        } else if (v.age_seq < cur.age_seq) {
            best_idx = static_cast<int>(i);
        }
    }

    if (best_idx >= 0) {
        out_was_stolen = true;
    }
    return best_idx;
}

uint64_t VjDspVoiceMixer::trigger_voice(const DspVoiceDesc& desc) {
    if (desc.pcm_mono.empty()) {
        ++rejected_voices_;
        return 0u;
    }

    bool stolen = false;
    const int idx = find_slot_for_allocation(desc.priority, stolen);
    if (idx < 0) {
        ++rejected_voices_;
        return 0u;
    }
    if (stolen) {
        ++stolen_voices_;
    }

    auto& v             = voices_[static_cast<size_t>(idx)];
    v                   = VoiceSlot{};
    v.handle            = next_handle_++;
    v.age_seq           = age_counter_++;
    v.active            = true;
    v.desc              = desc;
    v.desc.sample_rate_hz = std::max(4000u, desc.sample_rate_hz);
    v.desc.pan          = std::clamp(desc.pan, -1.0f, 1.0f);
    v.desc.gain         = std::clamp(desc.gain, 0.0f, 4.0f);
    v.desc.base_pitch_ratio = std::clamp(desc.base_pitch_ratio, 0.0625f, 8.0f);
    v.desc.adsr.sustain_level = std::clamp(desc.adsr.sustain_level, 0.0f, 1.0f);

    if (v.desc.looped) {
        if (v.desc.loop_end == 0u || v.desc.loop_end > v.desc.pcm_mono.size()) {
            v.desc.loop_end = static_cast<uint32_t>(v.desc.pcm_mono.size());
        }
        if (v.desc.loop_start >= v.desc.loop_end) {
            v.desc.loop_start = 0u;
        }
    }

    v.attack_step  = ms_to_step(v.desc.adsr.attack_ms, output_rate_hz_);
    v.decay_step   = ms_to_step(v.desc.adsr.decay_ms, output_rate_hz_) * (1.0f - v.desc.adsr.sustain_level);
    v.release_step = ms_to_step(v.desc.adsr.release_ms, output_rate_hz_);
    v.phase        = (v.attack_step >= 1.0f) ? AdsrPhase::Decay : AdsrPhase::Attack;
    v.env          = (v.phase == AdsrPhase::Decay) ? 1.0f : 0.0f;
    v.last_eff_pitch = v.desc.base_pitch_ratio * (v.desc.exempt_from_vfx ? 1.0f : pitch_scale_for_vfx(vfx_mode_));

    ++total_allocated_;
    return v.handle;
}

bool VjDspVoiceMixer::release_voice(uint64_t handle) noexcept {
    if (handle == 0u) {
        return false;
    }
    for (auto& v : voices_) {
        if (v.active && v.handle == handle) {
            v.phase = AdsrPhase::Release;
            return true;
        }
    }
    return false;
}

bool VjDspVoiceMixer::stop_voice_immediate(uint64_t handle) noexcept {
    if (handle == 0u) {
        return false;
    }
    for (auto& v : voices_) {
        if (v.active && v.handle == handle) {
            v.active = false;
            v.phase  = AdsrPhase::Idle;
            v.env    = 0.0f;
            return true;
        }
    }
    return false;
}

float VjDspVoiceMixer::step_envelope(VoiceSlot& v) noexcept {
    switch (v.phase) {
        case AdsrPhase::Attack:
            v.env += v.attack_step;
            if (v.env >= 1.0f) {
                v.env   = 1.0f;
                v.phase = AdsrPhase::Decay;
            }
            break;
        case AdsrPhase::Decay:
            v.env -= v.decay_step;
            if (v.env <= v.desc.adsr.sustain_level) {
                v.env   = v.desc.adsr.sustain_level;
                v.phase = AdsrPhase::Sustain;
            }
            break;
        case AdsrPhase::Sustain:
            v.env = v.desc.adsr.sustain_level;
            break;
        case AdsrPhase::Release:
            v.env -= v.release_step;
            if (v.env <= 0.0f) {
                v.env    = 0.0f;
                v.phase  = AdsrPhase::Idle;
                v.active = false;
            }
            break;
        case AdsrPhase::Idle:
            v.env    = 0.0f;
            v.active = false;
            break;
    }
    return v.env;
}

float VjDspVoiceMixer::sample_pcm_linear(const VoiceSlot& v) const noexcept {
    const auto& pcm = v.desc.pcm_mono;
    if (pcm.empty()) {
        return 0.0f;
    }
    const size_t i0   = static_cast<size_t>(v.cursor);
    if (i0 >= pcm.size()) {
        return 0.0f;
    }
    size_t i1 = i0 + 1u;
    if (i1 >= pcm.size()) {
        i1 = v.desc.looped ? static_cast<size_t>(v.desc.loop_start) : (pcm.size() - 1u);
    }
    const float frac = static_cast<float>(v.cursor - static_cast<double>(i0));
    return pcm[i0] + (pcm[i1] - pcm[i0]) * frac;
}

void VjDspVoiceMixer::mix_frames(std::span<DspMixerFrame> out_frames) noexcept {
    for (auto& f : out_frames) {
        f = DspMixerFrame{ 0.0f, 0.0f };
    }

    const float vfx_scale = pitch_scale_for_vfx(vfx_mode_);
    const float max_itd   = std::min(static_cast<float>(kMaxItdDelaySamples - 2u),
                                     static_cast<float>(output_rate_hz_) * 0.00065f); // ~0.65 ms head width

    for (auto& v : voices_) {
        if (!v.active) {
            continue;
        }

        // Equal-power stereo pan law
        const float pan_angle = (v.desc.pan + 1.0f) * 0.25f * static_cast<float>(kPi);
        const float gain_l    = std::cos(pan_angle) * v.desc.gain;
        const float gain_r    = std::sin(pan_angle) * v.desc.gain;

        // Contralateral ITD delay in samples
        const size_t itd_delay_l = (v.desc.pan > 0.0f) ? static_cast<size_t>(std::lround(v.desc.pan * max_itd)) : 0u;
        const size_t itd_delay_r = (v.desc.pan < 0.0f) ? static_cast<size_t>(std::lround(-v.desc.pan * max_itd)) : 0u;

        const double base_rate_step = static_cast<double>(v.desc.sample_rate_hz) / static_cast<double>(output_rate_hz_);
        const double lfo_inc        = (v.desc.lfo.rate_hz > 0.0f)
                                          ? (kTwoPi * static_cast<double>(v.desc.lfo.rate_hz) / static_cast<double>(output_rate_hz_))
                                          : 0.0;

        for (size_t i = 0u; i < out_frames.size() && v.active; ++i) {
            const float env_gain = step_envelope(v);
            if (!v.active) {
                break;
            }

            float lfo_mult = 1.0f;
            if (lfo_inc > 0.0 && v.desc.lfo.depth_semitones != 0.0f) {
                const float semis = v.desc.lfo.depth_semitones * static_cast<float>(std::sin(v.lfo_phase));
                lfo_mult          = std::pow(2.0f, semis / 12.0f);
                v.lfo_phase += lfo_inc;
                if (v.lfo_phase >= kTwoPi) {
                    v.lfo_phase -= kTwoPi;
                }
            }

            const float eff_pitch = v.desc.base_pitch_ratio *
                                    (v.desc.exempt_from_vfx ? 1.0f : vfx_scale) *
                                    lfo_mult;
            v.last_eff_pitch = eff_pitch;

            const float mono = sample_pcm_linear(v) * env_gain;

            // Write mono into per-voice ITD micro-delay ring
            v.itd_ring[v.itd_write_idx] = mono;
            const size_t ridx_l = (v.itd_write_idx + kMaxItdDelaySamples - itd_delay_l) % kMaxItdDelaySamples;
            const size_t ridx_r = (v.itd_write_idx + kMaxItdDelaySamples - itd_delay_r) % kMaxItdDelaySamples;
            v.itd_write_idx     = (v.itd_write_idx + 1u) % kMaxItdDelaySamples;

            out_frames[i].left  += v.itd_ring[ridx_l] * gain_l;
            out_frames[i].right += v.itd_ring[ridx_r] * gain_r;

            v.cursor += base_rate_step * static_cast<double>(eff_pitch);
            if (v.desc.looped) {
                const double loop_len = static_cast<double>(v.desc.loop_end - v.desc.loop_start);
                while (v.cursor >= static_cast<double>(v.desc.loop_end) && loop_len > 0.0) {
                    v.cursor -= loop_len;
                }
            } else if (v.cursor >= static_cast<double>(v.desc.pcm_mono.size())) {
                v.active = false;
                v.phase  = AdsrPhase::Idle;
                break;
            }
        }
    }

    frames_mixed_ += out_frames.size();
}

DspVoiceSnapshot VjDspVoiceMixer::voice_snapshot(uint64_t handle) const noexcept {
    for (const auto& v : voices_) {
        if (v.handle == handle && handle != 0u) {
            return DspVoiceSnapshot{
                v.handle,
                v.active,
                v.desc.priority,
                v.phase,
                v.env,
                v.last_eff_pitch,
                v.cursor
            };
        }
    }
    return DspVoiceSnapshot{};
}

DspMixerStats VjDspVoiceMixer::stats() const noexcept {
    size_t active = 0u;
    for (const auto& v : voices_) {
        if (v.active) {
            ++active;
        }
    }
    return DspMixerStats{
        active,
        total_allocated_,
        stolen_voices_,
        rejected_voices_,
        frames_mixed_,
        pitch_scale_for_vfx(vfx_mode_)
    };
}

} // namespace vj::runtime
