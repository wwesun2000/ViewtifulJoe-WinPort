#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room GameCube 8-Byte DSP-ADPCM Fixed-Point
// Decoder & Stereo / Mono / Dolby Pro Logic II Downmix Matrix
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct DspAdpcm* identifiers to coexist cleanly with
// vj_audio_ax.hpp, vj_dsp_voice_mixer.hpp, and vj_audio_resampler.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr size_t kDspAdpcmFrameBytes      = 8u;
inline constexpr size_t kDspAdpcmSamplesPerFrame = 14u;
inline constexpr size_t kDspAdpcmCoeffCount      = 16u; // 8 predictor pairs (c0, c1)

enum class DspAdpcmMixMode : uint8_t {
    Mono            = 0u,
    Stereo          = 1u,
    DolbyProLogicII = 2u
};

struct DspAdpcmLoopContext {
    uint16_t pred_scale = 0u;
    int16_t  yn1        = 0;
    int16_t  yn2        = 0;
};

struct DspAdpcmDecoderState {
    std::array<int16_t, kDspAdpcmCoeffCount> coeffs{};
    int16_t                                  yn1            = 0;
    int16_t                                  yn2            = 0;
    DspAdpcmLoopContext                      loop_ctx{};
    uint64_t                                 frames_decoded = 0ull;
    uint64_t                                 clips_clamped  = 0ull;
};

struct DspAdpcmSurround51Frame {
    float fl  = 0.0f; // Front Left
    float fr  = 0.0f; // Front Right
    float fc  = 0.0f; // Front Center
    float lfe = 0.0f; // Low-Frequency Effects
    float sl  = 0.0f; // Surround Left
    float sr  = 0.0f; // Surround Right
};

struct DspAdpcmStereoFrame {
    float left  = 0.0f;
    float right = 0.0f;
};

class VjDspAdpcmDecoder {
public:
    VjDspAdpcmDecoder() noexcept = default;

    void reset() noexcept;
    void configure(
        const std::array<int16_t, kDspAdpcmCoeffCount>& coeffs,
        int16_t initial_yn1 = 0,
        int16_t initial_yn2 = 0,
        DspAdpcmLoopContext loop_ctx = {}
    ) noexcept;

    // Resets predictor history to the configured loop preload context.
    void apply_loop_context() noexcept;

    // Decodes a single 8-byte GC DSP-ADPCM frame into 14 clamped int16_t PCM samples.
    void decode_frame(
        const std::array<uint8_t, kDspAdpcmFrameBytes>& frame,
        std::array<int16_t, kDspAdpcmSamplesPerFrame>& out_samples
    ) noexcept;

    // Decodes N consecutive 8-byte frames from an input byte span.
    size_t decode_frames(
        std::span<const uint8_t> adpcm_bytes,
        std::vector<int16_t>& out_pcm
    );

    [[nodiscard]] const DspAdpcmDecoderState& state() const noexcept { return state_; }

    // Energy-normalized 5.1 -> 2.0 downmix supporting Mono, Stereo, and Dolby Pro Logic II matrix.
    [[nodiscard]] static DspAdpcmStereoFrame downmix_51_to_stereo(
        const DspAdpcmSurround51Frame& in,
        DspAdpcmMixMode mode
    ) noexcept;

    // Converts stereo float [-1.0 .. 1.0] to saturated int16_t pair.
    [[nodiscard]] static std::array<int16_t, 2u> quantize_stereo_pcm16(DspAdpcmStereoFrame f) noexcept;

private:
    static int32_t sign_extend_nibble(uint8_t nib) noexcept;
    static int16_t clamp_pcm16(int32_t sample, uint64_t& clip_counter) noexcept;

    DspAdpcmDecoderState state_{};
};

} // namespace vj::runtime
