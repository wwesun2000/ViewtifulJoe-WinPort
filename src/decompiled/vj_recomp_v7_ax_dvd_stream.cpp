#include "vj_recomp_v7_ax_dvd_stream.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

void VjV7RecompAxDvdStream::reset() noexcept {
    voices_ = {};
    dvd_queue_ = {};
}

int16_t VjV7RecompAxDvdStream::decode_adpcm_nibble(const uint8_t* data, size_t byte_len, VjV7DspAdpcmState& st) noexcept {
    if (data == nullptr || byte_len < 8u || st.end_nibble == 0u) {
        return 0;
    }
    if (st.nibble_pos >= st.end_nibble) {
        if (st.loop_enabled && st.loop_start_nibble < st.end_nibble) {
            st.nibble_pos = st.loop_start_nibble;
        } else {
            return 0;
        }
    }

    // Skip 2 header nibbles at the start of every 16-nibble (8-byte) GameCube DSP-ADPCM frame.
    if ((st.nibble_pos & 15u) < 2u) {
        st.nibble_pos = (st.nibble_pos & ~15u) + 2u;
    }
    const size_t frame_index = static_cast<size_t>(st.nibble_pos / 16u);
    const size_t frame_byte = frame_index * 8u;
    if (frame_byte + 8u > byte_len) {
        return 0;
    }

    const uint8_t header = data[frame_byte];
    const uint32_t scale = 1u << (header & 0x0Fu);
    const uint32_t pred_idx = static_cast<uint32_t>((header >> 4u) & 0x07u);
    const int32_t coef1 = static_cast<int32_t>(st.coefs[pred_idx * 2u]);
    const int32_t coef2 = static_cast<int32_t>(st.coefs[pred_idx * 2u + 1u]);

    const uint32_t nib_in_frame = st.nibble_pos & 15u;
    const uint8_t packed = data[frame_byte + (nib_in_frame >> 1u)];
    int32_t nib = ((nib_in_frame & 1u) == 0u) ? static_cast<int32_t>((packed >> 4u) & 0x0Fu)
                                              : static_cast<int32_t>(packed & 0x0Fu);
    if (nib >= 8) nib -= 16;

    const int32_t pred = (static_cast<int32_t>(scale) * nib * 2048 + coef1 * st.yn1 + coef2 * st.yn2 + 1024) >> 11;
    const int16_t clamped = static_cast<int16_t>(std::clamp(pred, -32768, 32767));
    st.yn2 = st.yn1;
    st.yn1 = clamped;
    ++st.nibble_pos;
    return clamped;
}

float VjV7RecompAxDvdStream::soft_clip_sample(float x) noexcept {
    constexpr float kKnee = 0.84139514f;
    constexpr float kCeil = 0.992f;
    const float ax = std::fabs(x);
    if (ax <= kKnee) return x;
    const float head = kCeil - kKnee;
    const float y = kKnee + head * std::tanh((ax - kKnee) / head);
    return (x < 0.0f) ? -y : y;
}

bool VjV7RecompAxDvdStream::start_voice(
    uint32_t slot,
    const uint8_t* adpcm_bytes,
    size_t adpcm_byte_len,
    const VjV7DspAdpcmState& initial_state,
    float gain_left,
    float gain_right,
    uint32_t src_rate_hz
) noexcept {
    if (slot >= kVjV7AxMaxVoices || adpcm_bytes == nullptr || adpcm_byte_len < 8u) {
        return false;
    }
    VjV7AxVoice& v = voices_[slot];
    v = {};
    v.active = true;
    v.phase_16_16 = 0u;
    const uint64_t step64 = (static_cast<uint64_t>(src_rate_hz) << 16u) / static_cast<uint64_t>(kVjV7AxTargetHz);
    v.step_16_16 = static_cast<uint32_t>(std::max<uint64_t>(1ull, step64));
    v.gain_left = gain_left;
    v.gain_right = gain_right;
    v.adpcm_bytes = adpcm_bytes;
    v.adpcm_byte_len = adpcm_byte_len;
    v.adpcm = initial_state;
    v.current_sample = decode_adpcm_nibble(v.adpcm_bytes, v.adpcm_byte_len, v.adpcm);
    v.next_sample = decode_adpcm_nibble(v.adpcm_bytes, v.adpcm_byte_len, v.adpcm);
    return true;
}

void VjV7RecompAxDvdStream::mix_stereo_48khz(int16_t* out_interleaved_stereo, size_t stereo_frames) noexcept {
    if (out_interleaved_stereo == nullptr || stereo_frames == 0u) return;

    for (size_t f = 0u; f < stereo_frames; ++f) {
        float acc_l = 0.0f;
        float acc_r = 0.0f;
        for (auto& v : voices_) {
            if (!v.active) continue;
            const float frac = static_cast<float>(v.phase_16_16 & 0xFFFFu) / 65536.0f;
            const float interp = (static_cast<float>(v.current_sample) * (1.0f - frac) +
                                  static_cast<float>(v.next_sample) * frac) / 32768.0f;
            acc_l += interp * v.gain_left;
            acc_r += interp * v.gain_right;

            v.phase_16_16 += v.step_16_16;
            while (v.phase_16_16 >= 0x10000u) {
                v.phase_16_16 -= 0x10000u;
                v.current_sample = v.next_sample;
                if (!v.adpcm.loop_enabled && v.adpcm.nibble_pos >= v.adpcm.end_nibble) {
                    v.active = false;
                    v.next_sample = 0;
                    break;
                }
                v.next_sample = decode_adpcm_nibble(v.adpcm_bytes, v.adpcm_byte_len, v.adpcm);
            }
        }
        const float out_l = soft_clip_sample(acc_l);
        const float out_r = soft_clip_sample(acc_r);
        out_interleaved_stereo[f * 2u] = static_cast<int16_t>(std::clamp(std::lround(out_l * 32767.0f), -32768L, 32767L));
        out_interleaved_stereo[f * 2u + 1u] = static_cast<int16_t>(std::clamp(std::lround(out_r * 32767.0f), -32768L, 32767L));
    }
}

bool VjV7RecompAxDvdStream::enqueue_dvd_job(uint32_t job_id, uint32_t total_bytes, uint32_t bytes_per_poll, uint32_t callback_tag) noexcept {
    if (total_bytes == 0u || bytes_per_poll == 0u) return false;
    for (auto& slot : dvd_queue_) {
        if (!slot.occupied) {
            slot = {true, false, job_id, total_bytes, 0u, bytes_per_poll, callback_tag};
            return true;
        }
    }
    return false;
}

VjV7DvdDrainResult VjV7RecompAxDvdStream::drain_dvd_async_queue(uint32_t max_rounds) noexcept {
    VjV7DvdDrainResult res{};
    const uint32_t cap = std::min(max_rounds, kVjV7FiberSyncMaxRounds);
    for (uint32_t r = 0u; r < cap; ++r) {
        bool any_pending = false;
        for (auto& slot : dvd_queue_) {
            if (!slot.occupied || slot.completed) continue;
            any_pending = true;
            const uint32_t rem = slot.total_bytes - slot.transferred_bytes;
            slot.transferred_bytes += std::min(rem, slot.bytes_per_poll);
            if (slot.transferred_bytes >= slot.total_bytes) {
                slot.completed = true;
                slot.occupied = false;
                ++res.jobs_completed;
            }
        }
        if (!any_pending) {
            return res;
        }
        ++res.rounds_executed;
    }
    res.hit_round_ceiling = (pending_dvd_jobs() > 0u);
    return res;
}

uint32_t VjV7RecompAxDvdStream::pending_dvd_jobs() const noexcept {
    uint32_t count = 0u;
    for (const auto& slot : dvd_queue_) {
        if (slot.occupied && !slot.completed) ++count;
    }
    return count;
}

uint32_t VjV7RecompAxDvdStream::active_voice_count() const noexcept {
    uint32_t count = 0u;
    for (const auto& v : voices_) {
        if (v.active) ++count;
    }
    return count;
}

} // namespace vj::decompiled
