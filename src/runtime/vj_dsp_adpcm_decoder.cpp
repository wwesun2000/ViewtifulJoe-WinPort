#include "vj_dsp_adpcm_decoder.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

void VjDspAdpcmDecoder::reset() noexcept {
    state_ = DspAdpcmDecoderState{};
}

void VjDspAdpcmDecoder::configure(
    const std::array<int16_t, kDspAdpcmCoeffCount>& coeffs,
    int16_t initial_yn1,
    int16_t initial_yn2,
    DspAdpcmLoopContext loop_ctx
) noexcept {
    state_.coeffs         = coeffs;
    state_.yn1            = initial_yn1;
    state_.yn2            = initial_yn2;
    state_.loop_ctx       = loop_ctx;
    state_.frames_decoded = 0ull;
    state_.clips_clamped  = 0ull;
}

void VjDspAdpcmDecoder::apply_loop_context() noexcept {
    state_.yn1 = state_.loop_ctx.yn1;
    state_.yn2 = state_.loop_ctx.yn2;
}

int32_t VjDspAdpcmDecoder::sign_extend_nibble(uint8_t nib) noexcept {
    const int32_t v = static_cast<int32_t>(nib & 0x0Fu);
    return (v >= 8) ? (v - 16) : v;
}

int16_t VjDspAdpcmDecoder::clamp_pcm16(int32_t sample, uint64_t& clip_counter) noexcept {
    if (sample > 32767) {
        ++clip_counter;
        return 32767;
    }
    if (sample < -32768) {
        ++clip_counter;
        return -32768;
    }
    return static_cast<int16_t>(sample);
}

void VjDspAdpcmDecoder::decode_frame(
    const std::array<uint8_t, kDspAdpcmFrameBytes>& frame,
    std::array<int16_t, kDspAdpcmSamplesPerFrame>& out_samples
) noexcept {
    const uint8_t  header   = frame[0];
    const uint32_t pred_idx = static_cast<uint32_t>((header >> 4u) & 0x07u);
    const uint32_t shift    = static_cast<uint32_t>(header & 0x0Fu);
    const int32_t  scale    = int32_t{1} << (shift <= 12u ? shift : 12u);

    const int32_t coef1 = static_cast<int32_t>(state_.coeffs[pred_idx * 2u]);
    const int32_t coef2 = static_cast<int32_t>(state_.coeffs[pred_idx * 2u + 1u]);

    size_t sample_idx = 0u;
    for (size_t byte_i = 1u; byte_i < kDspAdpcmFrameBytes; ++byte_i) {
        const uint8_t packed = frame[byte_i];
        const uint8_t nibs[2] = {
            static_cast<uint8_t>((packed >> 4u) & 0x0Fu),
            static_cast<uint8_t>(packed & 0x0Fu)
        };
        for (uint8_t nib : nibs) {
            const int32_t signed_nib = sign_extend_nibble(nib);
            const int64_t scaled     = static_cast<int64_t>(signed_nib) * static_cast<int64_t>(scale);
            const int64_t pred       = static_cast<int64_t>(coef1) * static_cast<int64_t>(state_.yn1) +
                                       static_cast<int64_t>(coef2) * static_cast<int64_t>(state_.yn2);
            const int64_t accum      = (scaled << 11) + 1024 + pred;
            const int32_t shifted    = static_cast<int32_t>(accum >> 11);
            const int16_t clamped    = clamp_pcm16(shifted, state_.clips_clamped);

            state_.yn2 = state_.yn1;
            state_.yn1 = clamped;
            out_samples[sample_idx++] = clamped;
        }
    }

    ++state_.frames_decoded;
}

size_t VjDspAdpcmDecoder::decode_frames(
    std::span<const uint8_t> adpcm_bytes,
    std::vector<int16_t>& out_pcm
) {
    out_pcm.clear();
    const size_t num_frames = adpcm_bytes.size() / kDspAdpcmFrameBytes;
    if (num_frames == 0u) {
        return 0u;
    }
    out_pcm.reserve(num_frames * kDspAdpcmSamplesPerFrame);

    std::array<uint8_t, kDspAdpcmFrameBytes>      frame_buf{};
    std::array<int16_t, kDspAdpcmSamplesPerFrame> pcm_buf{};

    for (size_t f = 0u; f < num_frames; ++f) {
        const size_t base = f * kDspAdpcmFrameBytes;
        for (size_t b = 0u; b < kDspAdpcmFrameBytes; ++b) {
            frame_buf[b] = adpcm_bytes[base + b];
        }
        decode_frame(frame_buf, pcm_buf);
        out_pcm.insert(out_pcm.end(), pcm_buf.begin(), pcm_buf.end());
    }
    return num_frames;
}

DspAdpcmStereoFrame VjDspAdpcmDecoder::downmix_51_to_stereo(
    const DspAdpcmSurround51Frame& in,
    DspAdpcmMixMode mode
) noexcept {
    constexpr float kInvSqrt2 = 0.70710678f;
    constexpr float kLfeGain  = 0.50f;

    DspAdpcmStereoFrame out{};
    if (mode == DspAdpcmMixMode::DolbyProLogicII) {
        // Dolby Pro Logic II matrix:
        // Lt = FL + 0.7071*FC + 0.5*LFE - 0.8660*SL - 0.5000*SR
        // Rt = FR + 0.7071*FC + 0.5*LFE + 0.5000*SL + 0.8660*SR
        // Normalized by peak sum factor so unit energy inputs remain bounded without clipping.
        constexpr float kDpl2Major = 0.86602540f; // sqrt(3)/2
        constexpr float kDpl2Minor = 0.50000000f;
        constexpr float kNorm      = 0.56f;

        const float lt = in.fl + kInvSqrt2 * in.fc + kLfeGain * in.lfe - kDpl2Major * in.sl - kDpl2Minor * in.sr;
        const float rt = in.fr + kInvSqrt2 * in.fc + kLfeGain * in.lfe + kDpl2Minor * in.sl + kDpl2Major * in.sr;
        out.left  = std::clamp<float>(lt * kNorm, -1.0f, 1.0f);
        out.right = std::clamp<float>(rt * kNorm, -1.0f, 1.0f);
        return out;
    }

    // Standard ITU-R BS.775 stereo folddown
    constexpr float kStereoNorm = 0.58f;
    const float l = (in.fl + kInvSqrt2 * in.fc + kLfeGain * in.lfe + kInvSqrt2 * in.sl) * kStereoNorm;
    const float r = (in.fr + kInvSqrt2 * in.fc + kLfeGain * in.lfe + kInvSqrt2 * in.sr) * kStereoNorm;

    if (mode == DspAdpcmMixMode::Mono) {
        const float mono = std::clamp<float>(0.5f * (l + r), -1.0f, 1.0f);
        out.left  = mono;
        out.right = mono;
        return out;
    }

    out.left  = std::clamp<float>(l, -1.0f, 1.0f);
    out.right = std::clamp<float>(r, -1.0f, 1.0f);
    return out;
}

std::array<int16_t, 2u> VjDspAdpcmDecoder::quantize_stereo_pcm16(DspAdpcmStereoFrame f) noexcept {
    auto conv = [](float v) noexcept -> int16_t {
        const float c = std::clamp<float>(v, -1.0f, 1.0f);
        const int32_t scaled = static_cast<int32_t>(std::lround(c * 32767.0f));
        return static_cast<int16_t>(std::clamp<int32_t>(scaled, -32768, 32767));
    };
    return {conv(f.left), conv(f.right)};
}

} // namespace vj::runtime
