#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08) — HVQM4 1.5 (.h4m) FMV Playback Bridge,
// Streaming GOP Feeder, IMA-ADPCM A/V Sync Scheduler & 4:3 Pillarbox
// Film-Mask RGBA8 Compositor
//
// Strictly follows DEC-022: pre-rendered FMV movies are NEVER horizontally
// stretched; 4:3 content is centered inside 16:9 / 21:9 outputs with crisp
// even-aligned left/right pillarbox masks and zero edge color bleed.
// ============================================================================

#include "vj_h4m_demux.hpp"

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vj::media {

enum class H4mMaskStyle : uint8_t {
    SolidBlack      = 0u,
    CinemaFilmStrip = 1u
};

// Mirrors HVQM4SeqObj state negotiated with movie.c / HVQM4 SDK
struct Hvqm4SeqObj {
    bool     initialized       = false;
    uint16_t width             = 0u;
    uint16_t height            = 0u;
    uint8_t  h_sampling_rate   = 2u;
    uint8_t  v_sampling_rate   = 2u;
    uint32_t usec_per_frame    = 33367u; // ~29.97 fps default
    uint32_t gop_count         = 0u;
    uint32_t video_frame_total = 0u;
    uint32_t audio_frame_total = 0u;
    uint8_t  audio_channels    = 0u;
    uint8_t  audio_format      = kH4mAudioImaAdpcm;
    uint32_t audio_sample_rate = 32000u;

    [[nodiscard]] size_t frame_buffer_bytes_rgba8() const noexcept {
        return static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    }
};

struct H4mCompositeRect {
    uint32_t content_x   = 0u;
    uint32_t content_y   = 0u;
    uint32_t content_w   = 0u;
    uint32_t content_h   = 0u;
    uint32_t left_bar_w  = 0u;
    uint32_t right_bar_x = 0u;
    uint32_t right_bar_w = 0u;
    bool     has_masks   = false;
};

struct H4mPlaybackTickResult {
    bool     video_frame_updated         = false;
    uint32_t video_frame_index           = 0u;
    uint16_t video_chunk_format          = 0u;
    uint32_t current_gop_index           = 0u;
    uint64_t video_pts_usec              = 0ull;
    uint64_t audio_pts_usec              = 0ull;
    int64_t  av_drift_usec               = 0ll;
    bool     drift_clamped               = false;
    uint32_t audio_stereo_frames_decoded = 0u;
    bool     eof_reached                 = false;
};

// Optional hook allowing a full HVQM4 VLC bitstream decoder to override fallback frame synthesis.
using H4mVideoDecodeHook = std::function<bool(
    const Hvqm4SeqObj& seq,
    uint16_t chunk_format,
    uint32_t frame_index,
    std::span<const uint8_t> payload,
    std::vector<uint8_t>& io_rgba8
)>;

// Computes centered 4:3 (or custom aspect) pillarbox rect for an output canvas without stretching,
// snapping horizontal mask boundaries to even pixel (8-byte RGBA8 / 4:2:2 YUV) boundaries.
[[nodiscard]] H4mCompositeRect compute_h4m_pillarbox_rect(
    uint32_t out_w,
    uint32_t out_h,
    float content_aspect = 4.0f / 3.0f
) noexcept;

class H4mPlayer {
public:
    static constexpr int64_t kMaxAvDriftUsec     = 80000ll;  // 80 ms A/V drift clamp ceiling
    static constexpr int64_t kMaxStepCatchupUsec = 250000ll; // 250 ms single-step stall clamp

    H4mPlayer() = default;

    // Whole-stream open (existing contract)
    bool open(std::span<const uint8_t> h4m_stream);

    // Incremental long-stream mode (title.h4m / pdemo.h4m / end.h4m)
    bool open_streaming_header(std::span<const uint8_t> header_bytes);
    size_t feed_stream_bytes(std::span<const uint8_t> chunk_bytes);

    void close();
    void reset_playback() noexcept;

    // Instant START-key cutscene skip & clean state/framebuffer reset
    void skip_and_reset(bool clear_framebuffer = true) noexcept;

    void set_video_decode_hook(H4mVideoDecodeHook hook) { video_hook_ = std::move(hook); }

    [[nodiscard]] bool is_open() const noexcept { return seq_.initialized; }
    [[nodiscard]] bool is_eof() const noexcept { return eof_; }
    [[nodiscard]] bool was_skipped() const noexcept { return skipped_; }
    [[nodiscard]] bool is_streaming_mode() const noexcept { return streaming_mode_; }
    [[nodiscard]] uint32_t parsed_gop_count() const noexcept { return static_cast<uint32_t>(demux_.gops.size()); }
    [[nodiscard]] uint64_t drift_clamp_count() const noexcept { return drift_clamp_count_; }
    [[nodiscard]] const Hvqm4SeqObj& seq_obj() const noexcept { return seq_; }
    [[nodiscard]] uint32_t current_video_frame() const noexcept { return video_frames_decoded_; }
    [[nodiscard]] uint64_t current_video_pts_usec() const noexcept { return video_pts_usec_; }
    [[nodiscard]] uint64_t current_audio_pts_usec() const noexcept { return audio_pts_usec_; }
    [[nodiscard]] uint64_t total_audio_stereo_frames() const noexcept { return total_audio_stereo_frames_; }
    [[nodiscard]] const std::vector<uint8_t>& decoded_frame_rgba8() const noexcept { return frame_rgba8_; }

    // Advances A/V playback up to target_usec with drift compensation/clamping, appending decoded
    // interleaved stereo 16-bit PCM to out_stereo_pcm and updating decoded_frame_rgba8().
    H4mPlaybackTickResult step_to_time_usec(
        uint64_t target_usec,
        std::vector<int16_t>& out_stereo_pcm
    );

    // Composites the current 4:3 decoded video frame into an out_w x out_h RGBA8 buffer
    // with zero horizontal stretching and crisp even-aligned left/right pillarbox masks.
    H4mCompositeRect composite_masked_rgba8(
        uint32_t out_w,
        uint32_t out_h,
        std::vector<uint8_t>& out_rgba8,
        H4mMaskStyle mask_style = H4mMaskStyle::CinemaFilmStrip
    ) const;

private:
    bool decode_video_chunk(const H4mChunkDesc& chunk);
    uint32_t decode_audio_chunk(const H4mChunkDesc& chunk, std::vector<int16_t>& out_stereo_pcm);

    Hvqm4SeqObj          seq_{};
    H4mDemuxResult       demux_{};
    std::vector<uint8_t> raw_stream_;
    std::vector<uint8_t> frame_rgba8_;
    H4mVideoDecodeHook   video_hook_{};

    bool     streaming_mode_            = false;
    bool     skipped_                   = false;
    size_t   stream_parse_offset_       = 0u;
    size_t   chunk_cursor_              = 0u;
    uint32_t current_gop_index_         = 0u;
    uint32_t video_frames_decoded_      = 0u;
    uint64_t video_pts_usec_            = 0ull;
    uint64_t audio_pts_usec_            = 0ull;
    uint64_t last_target_usec_          = 0ull;
    uint64_t clock_offset_usec_         = 0ull;
    uint64_t drift_clamp_count_         = 0ull;
    uint64_t total_audio_stereo_frames_ = 0ull;
    bool     eof_                       = false;
};

} // namespace vj::media
