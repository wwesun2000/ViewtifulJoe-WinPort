#include "runtime/vj_h4m_audio_adpcm_stream.hpp"

#include <algorithm>
#include <array>

namespace vj::runtime {

namespace {

constexpr std::array<int16_t, 89u> kImaStepTable = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17,
    19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307,
    337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
    2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358,
    5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
    15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

constexpr std::array<int8_t, 16u> kImaIndexTable = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

[[nodiscard]] int16_t read_be_s16(const uint8_t* p) noexcept {
    return static_cast<int16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

[[nodiscard]] float s16_to_f32(int16_t s) noexcept {
    return static_cast<float>(s) / 32768.0f;
}

} // namespace

void VjH4mAudioAdpcmStream::reset() noexcept {
    ch_state_[0] = H4mAudChannelState{};
    ch_state_[1] = H4mAudChannelState{};
    pending_flush_.clear();
    stats_ = H4mAudStreamStats{};
}

int16_t VjH4mAudioAdpcmStream::decode_ima_nibble(
    uint8_t nibble,
    H4mAudChannelState& state,
    bool* out_clamped
) noexcept {
    const uint8_t code = nibble & 0x0Fu;
    const int32_t idx = std::clamp<int32_t>(state.step_index, 0, 88);
    const int32_t step = kImaStepTable[static_cast<size_t>(idx)];

    int32_t diff = step >> 3;
    if ((code & 1u) != 0u) diff += step >> 2;
    if ((code & 2u) != 0u) diff += step >> 1;
    if ((code & 4u) != 0u) diff += step;

    if ((code & 8u) != 0u) {
        state.predictor -= diff;
    } else {
        state.predictor += diff;
    }
    state.predictor = std::clamp<int32_t>(state.predictor, -32768, 32767);

    const int32_t raw_next = idx + static_cast<int32_t>(kImaIndexTable[code]);
    const int32_t clamped_next = std::clamp<int32_t>(raw_next, 0, 88);
    if (out_clamped != nullptr) {
        *out_clamped = (raw_next != clamped_next);
    }
    state.step_index = clamped_next;
    return static_cast<int16_t>(state.predictor);
}

bool VjH4mAudioAdpcmStream::decode_packet(
    const H4mAudPacketHeader& hdr,
    std::span<const uint8_t> payload,
    std::vector<StereoFrame>& out_frames
) {
    if (hdr.channels != 1u && hdr.channels != 2u) {
        return false;
    }
    if (payload.empty()) {
        return false;
    }

    const size_t initial_out_size = out_frames.size();
    size_t cursor = 0u;

    if (hdr.codec == H4mAudCodec::Pcm16Be) {
        const size_t frame_bytes = static_cast<size_t>(hdr.channels) * 2u;
        if (payload.size() < frame_bytes) {
            return false;
        }
        const size_t frame_count = payload.size() / frame_bytes;
        out_frames.reserve(initial_out_size + frame_count);
        for (size_t i = 0u; i < frame_count; ++i) {
            const float l = s16_to_f32(read_be_s16(payload.data() + cursor));
            cursor += 2u;
            float r = l;
            if (hdr.channels == 2u) {
                r = s16_to_f32(read_be_s16(payload.data() + cursor));
                cursor += 2u;
            }
            out_frames.push_back(StereoFrame{l, r});
        }
    } else {
        // IMA-ADPCM
        if (hdr.has_inline_adpcm_state) {
            const size_t hdr_bytes = static_cast<size_t>(hdr.channels) * 4u;
            if (payload.size() < hdr_bytes) {
                return false;
            }
            for (uint8_t c = 0u; c < hdr.channels; ++c) {
                ch_state_[c].predictor = static_cast<int32_t>(read_be_s16(payload.data() + cursor));
                const int32_t raw_idx = static_cast<int32_t>(payload[cursor + 2u]);
                const int32_t clamped = std::clamp<int32_t>(raw_idx, 0, 88);
                if (clamped != raw_idx) {
                    stats_.step_index_clamps += 1ull;
                }
                ch_state_[c].step_index = clamped;
                cursor += 4u;
            }
        }

        const size_t data_bytes = payload.size() - cursor;
        if (hdr.channels == 1u) {
            out_frames.reserve(initial_out_size + data_bytes * 2u);
            for (size_t i = cursor; i < payload.size(); ++i) {
                const uint8_t b = payload[i];
                bool c0 = false, c1 = false;
                const float s0 = s16_to_f32(decode_ima_nibble(static_cast<uint8_t>((b >> 4u) & 0x0Fu), ch_state_[0], &c0));
                const float s1 = s16_to_f32(decode_ima_nibble(static_cast<uint8_t>(b & 0x0Fu), ch_state_[0], &c1));
                if (c0) stats_.step_index_clamps += 1ull;
                if (c1) stats_.step_index_clamps += 1ull;
                out_frames.push_back(StereoFrame{s0, s0});
                out_frames.push_back(StereoFrame{s1, s1});
            }
        } else {
            // Stereo interleaved byte pairs: even bytes = L (2 nibbles), odd bytes = R (2 nibbles)
            const size_t pairs = data_bytes / 2u;
            out_frames.reserve(initial_out_size + pairs * 2u);
            for (size_t p = 0u; p < pairs; ++p) {
                const uint8_t bl = payload[cursor + p * 2u];
                const uint8_t br = payload[cursor + p * 2u + 1u];
                bool cl0 = false, cl1 = false, cr0 = false, cr1 = false;
                const float l0 = s16_to_f32(decode_ima_nibble(static_cast<uint8_t>((bl >> 4u) & 0x0Fu), ch_state_[0], &cl0));
                const float l1 = s16_to_f32(decode_ima_nibble(static_cast<uint8_t>(bl & 0x0Fu), ch_state_[0], &cl1));
                const float r0 = s16_to_f32(decode_ima_nibble(static_cast<uint8_t>((br >> 4u) & 0x0Fu), ch_state_[1], &cr0));
                const float r1 = s16_to_f32(decode_ima_nibble(static_cast<uint8_t>(br & 0x0Fu), ch_state_[1], &cr1));
                if (cl0) stats_.step_index_clamps += 1ull;
                if (cl1) stats_.step_index_clamps += 1ull;
                if (cr0) stats_.step_index_clamps += 1ull;
                if (cr1) stats_.step_index_clamps += 1ull;
                out_frames.push_back(StereoFrame{l0, r0});
                out_frames.push_back(StereoFrame{l1, r1});
            }
        }
    }

    const size_t produced = out_frames.size() - initial_out_size;
    stats_.packets_decoded += 1ull;
    stats_.frames_produced += produced;
    if (produced > 0u) {
        if (sink_) {
            sink_(std::span<const StereoFrame>(out_frames.data() + initial_out_size, produced));
            stats_.frames_pushed_to_sink += produced;
        } else {
            pending_flush_.insert(
                pending_flush_.end(),
                out_frames.begin() + static_cast<std::ptrdiff_t>(initial_out_size),
                out_frames.end()
            );
        }
    }
    return true;
}

size_t VjH4mAudioAdpcmStream::flush_eof() {
    const size_t count = pending_flush_.size();
    if (count > 0u && sink_) {
        sink_(pending_flush_);
        stats_.frames_pushed_to_sink += count;
    }
    pending_flush_.clear();
    stats_.eof_flushed = true;
    return count;
}

} // namespace vj::runtime
