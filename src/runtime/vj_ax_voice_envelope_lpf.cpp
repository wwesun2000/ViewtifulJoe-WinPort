#include "runtime/vj_ax_voice_envelope_lpf.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;

[[nodiscard]] float ms_to_rate(float ms, uint32_t sample_rate) noexcept {
    if (ms <= 0.001f) {
        return 1.0f;
    }
    const float samples = (ms * 0.001f) * static_cast<float>(sample_rate);
    return (samples > 1.0f) ? (1.0f / samples) : 1.0f;
}

} // namespace

VjAxVoiceEnvelopeLpf::VjAxVoiceEnvelopeLpf(size_t max_voices, uint32_t sample_rate)
    : sample_rate_(sample_rate >= 8000u ? sample_rate : kAxEnvDefaultSampleRate),
      slots_(max_voices > 0u ? max_voices : 1u) {}

void VjAxVoiceEnvelopeLpf::reset() noexcept {
    for (auto& s : slots_) {
        s = AxEnvVoiceSlot{};
    }
    next_handle_ = 1ull;
    birth_counter_ = 1ull;
    voices_acquired_ = 0ull;
    voices_stolen_ = 0ull;
    acquire_rejected_ = 0ull;
}

float VjAxVoiceEnvelopeLpf::compute_lpf_alpha(float cutoff_hz, uint32_t sample_rate) noexcept {
    const float sr = static_cast<float>(sample_rate >= 8000u ? sample_rate : kAxEnvDefaultSampleRate);
    const float clamped_fc = std::clamp<float>(cutoff_hz, 20.0f, sr * 0.49f);
    const float a = 1.0f - std::exp(-kTwoPi * clamped_fc / sr);
    return std::clamp<float>(a, 0.0001f, 1.0f);
}

uint64_t VjAxVoiceEnvelopeLpf::acquire_voice(
    const AxEnvVoiceConfig& cfg,
    std::span<const float> pcm_samples,
    bool* out_stole_voice
) {
    if (out_stole_voice != nullptr) {
        *out_stole_voice = false;
    }
    if (pcm_samples.empty()) {
        acquire_rejected_ += 1ull;
        return 0ull;
    }

    // 1. Prefer any inactive slot.
    size_t target_idx = slots_.size();
    for (size_t i = 0u; i < slots_.size(); ++i) {
        if (!slots_[i].active) {
            target_idx = i;
            break;
        }
    }

    // 2. If full, pick lowest-priority victim (prefer Release stage, then lowest priority, then oldest).
    bool stole = false;
    if (target_idx == slots_.size()) {
        size_t victim = slots_.size();
        for (size_t i = 0u; i < slots_.size(); ++i) {
            const auto& cand = slots_[i];
            if (cand.cfg.priority > cfg.priority) {
                continue; // Never steal strictly higher-priority voice
            }
            if (victim == slots_.size()) {
                victim = i;
                continue;
            }
            const auto& cur = slots_[victim];
            const bool cand_rel = (cand.stage == AxEnvStage::Release);
            const bool cur_rel = (cur.stage == AxEnvStage::Release);
            if (cand_rel != cur_rel) {
                if (cand_rel) victim = i;
            } else if (cand.cfg.priority != cur.cfg.priority) {
                if (cand.cfg.priority < cur.cfg.priority) victim = i;
            } else if (cand.birth_seq < cur.birth_seq) {
                victim = i;
            }
        }
        if (victim == slots_.size()) {
            acquire_rejected_ += 1ull;
            return 0ull;
        }
        target_idx = victim;
        stole = true;
        voices_stolen_ += 1ull;
    }

    auto& slot = slots_[target_idx];
    slot.active = true;
    slot.voice_handle = next_handle_++;
    slot.birth_seq = birth_counter_++;
    slot.cfg = cfg;
    slot.cfg.pitch_ratio = std::clamp<float>(cfg.pitch_ratio, 0.05f, 8.0f);
    slot.cfg.adsr.sustain_level = std::clamp<float>(cfg.adsr.sustain_level, 0.0f, 1.0f);
    slot.stage = (cfg.adsr.attack_ms <= 0.001f) ? AxEnvStage::Decay : AxEnvStage::Attack;
    slot.env_level = (slot.stage == AxEnvStage::Decay) ? 1.0f : 0.0f;
    slot.lpf_z1 = 0.0f;
    slot.read_pos = 0.0;
    slot.pcm.assign(pcm_samples.begin(), pcm_samples.end());

    voices_acquired_ += 1ull;
    if (out_stole_voice != nullptr) {
        *out_stole_voice = stole;
    }
    return slot.voice_handle;
}

bool VjAxVoiceEnvelopeLpf::trigger_release(uint64_t voice_handle) noexcept {
    for (auto& s : slots_) {
        if (s.active && s.voice_handle == voice_handle) {
            s.stage = AxEnvStage::Release;
            return true;
        }
    }
    return false;
}

bool VjAxVoiceEnvelopeLpf::set_voice_lpf(uint64_t voice_handle, bool enabled, float cutoff_hz) noexcept {
    for (auto& s : slots_) {
        if (s.active && s.voice_handle == voice_handle) {
            s.cfg.lpf_enabled = enabled;
            s.cfg.lpf_cutoff_hz = cutoff_hz;
            return true;
        }
    }
    return false;
}

bool VjAxVoiceEnvelopeLpf::set_voice_pitch(uint64_t voice_handle, float pitch_ratio) noexcept {
    for (auto& s : slots_) {
        if (s.active && s.voice_handle == voice_handle) {
            s.cfg.pitch_ratio = std::clamp<float>(pitch_ratio, 0.05f, 8.0f);
            return true;
        }
    }
    return false;
}

bool VjAxVoiceEnvelopeLpf::stop_voice(uint64_t voice_handle) noexcept {
    for (auto& s : slots_) {
        if (s.active && s.voice_handle == voice_handle) {
            s.active = false;
            s.stage = AxEnvStage::Idle;
            s.env_level = 0.0f;
            return true;
        }
    }
    return false;
}

const AxEnvVoiceSlot* VjAxVoiceEnvelopeLpf::find_voice(uint64_t voice_handle) const noexcept {
    for (const auto& s : slots_) {
        if (s.active && s.voice_handle == voice_handle) {
            return &s;
        }
    }
    return nullptr;
}

float VjAxVoiceEnvelopeLpf::step_envelope(AxEnvVoiceSlot& v) noexcept {
    switch (v.stage) {
        case AxEnvStage::Idle:
            return 0.0f;
        case AxEnvStage::Attack: {
            v.env_level += ms_to_rate(v.cfg.adsr.attack_ms, sample_rate_);
            if (v.env_level >= 1.0f) {
                v.env_level = 1.0f;
                v.stage = AxEnvStage::Decay;
            }
            return v.env_level;
        }
        case AxEnvStage::Decay: {
            const float step = ms_to_rate(v.cfg.adsr.decay_ms, sample_rate_);
            v.env_level -= step * (1.0f - v.cfg.adsr.sustain_level);
            if (v.env_level <= v.cfg.adsr.sustain_level) {
                v.env_level = v.cfg.adsr.sustain_level;
                v.stage = AxEnvStage::Sustain;
            }
            return v.env_level;
        }
        case AxEnvStage::Sustain:
            return v.cfg.adsr.sustain_level;
        case AxEnvStage::Release: {
            v.env_level -= ms_to_rate(v.cfg.adsr.release_ms, sample_rate_);
            if (v.env_level <= 0.0f) {
                v.env_level = 0.0f;
                v.stage = AxEnvStage::Idle;
                v.active = false;
            }
            return v.env_level;
        }
    }
    return 0.0f;
}

float VjAxVoiceEnvelopeLpf::sample_pcm_linear(const AxEnvVoiceSlot& v) const noexcept {
    const size_t n = v.pcm.size();
    if (n == 0u) return 0.0f;
    const size_t i0 = static_cast<size_t>(v.read_pos);
    if (i0 >= n) return 0.0f;
    const float frac = static_cast<float>(v.read_pos - static_cast<double>(i0));
    const size_t i1 = (i0 + 1u < n) ? (i0 + 1u) : (v.cfg.loop ? 0u : i0);
    return v.pcm[i0] * (1.0f - frac) + v.pcm[i1] * frac;
}

void VjAxVoiceEnvelopeLpf::render_mix(std::span<float> out_mono) noexcept {
    std::fill(out_mono.begin(), out_mono.end(), 0.0f);
    if (out_mono.empty()) {
        return;
    }

    for (auto& v : slots_) {
        if (!v.active) {
            continue;
        }
        const float alpha = v.cfg.lpf_enabled
            ? compute_lpf_alpha(v.cfg.lpf_cutoff_hz, sample_rate_)
            : 1.0f;

        for (size_t i = 0u; i < out_mono.size(); ++i) {
            if (!v.active) {
                break;
            }
            const float env = step_envelope(v);
            float s = sample_pcm_linear(v);
            if (v.cfg.lpf_enabled) {
                v.lpf_z1 = alpha * s + (1.0f - alpha) * v.lpf_z1;
                s = v.lpf_z1;
            }
            out_mono[i] += s * env;

            v.read_pos += static_cast<double>(v.cfg.pitch_ratio);
            if (v.read_pos >= static_cast<double>(v.pcm.size())) {
                if (v.cfg.loop) {
                    v.read_pos = std::fmod(v.read_pos, static_cast<double>(v.pcm.size()));
                } else {
                    v.active = false;
                    v.stage = AxEnvStage::Idle;
                }
            }
        }
    }
}

AxEnvStealStats VjAxVoiceEnvelopeLpf::stats() const noexcept {
    size_t act = 0u;
    for (const auto& s : slots_) {
        if (s.active) ++act;
    }
    return AxEnvStealStats{voices_acquired_, voices_stolen_, acquire_rejected_, act, slots_.size()};
}

} // namespace vj::runtime
