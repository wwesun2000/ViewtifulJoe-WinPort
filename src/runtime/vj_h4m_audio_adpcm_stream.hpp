#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room HVQM4 Audio Chunk IMA-ADPCM / PCM16
// Demuxer & StereoFrame Resample Feeder
// Standalone C++20; uses distinct H4mAud* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "runtime/vj_audio_resampler.hpp"

namespace vj::runtime {

enum class H4mAudCodec : uint8_t {
    ImaAdpcm = 0u,
    Pcm16Be  = 1u
};

struct H4mAudChannelState {
    int32_t predictor = 0;
    int32_t step_index = 0;
};

struct H4mAudPacketHeader {
    H4mAudCodec codec = H4mAudCodec::ImaAdpcm;
    uint8_t channels = 2u; // 1 = mono, 2 = stereo
    uint32_t sample_rate_hz = 32000u;
    bool has_inline_adpcm_state = true; // per-channel 4-byte state header at start of payload
};

struct H4mAudStreamStats {
    uint64_t packets_decoded = 0ull;
    uint64_t frames_produced = 0ull;
    uint64_t frames_pushed_to_sink = 0ull;
    uint64_t step_index_clamps = 0ull;
    bool eof_flushed = false;
};

using H4mAudFrameSinkFn = std::function<void(std::span<const StereoFrame>)>;

class VjH4mAudioAdpcmStream {
public:
    VjH4mAudioAdpcmStream() noexcept = default;

    void reset() noexcept;
    void set_frame_sink(H4mAudFrameSinkFn sink) { sink_ = std::move(sink); }

    [[nodiscard]] static int16_t decode_ima_nibble(
        uint8_t nibble,
        H4mAudChannelState& state,
        bool* out_clamped = nullptr
    ) noexcept;

    [[nodiscard]] bool decode_packet(
        const H4mAudPacketHeader& hdr,
        std::span<const uint8_t> payload,
        std::vector<StereoFrame>& out_frames
    );

    // Flushes any buffered tail frames to the sink and marks stream EOF.
    size_t flush_eof();

    [[nodiscard]] const H4mAudChannelState& channel_state(size_t ch) const noexcept {
        return ch_state_[ch & 1u];
    }
    [[nodiscard]] const H4mAudStreamStats& stats() const noexcept { return stats_; }

private:
    H4mAudChannelState ch_state_[2]{};
    H4mAudFrameSinkFn sink_{};
    std::vector<StereoFrame> pending_flush_;
    H4mAudStreamStats stats_{};
};

} // namespace vj::runtime
