#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified HVQM4 FMV Video + Audio + Subtitle +
// Strict 4:3 Pillarbox Mask Presentation Adapter (DEC-022)
// Unites vj::media::H4mPlayer, VjH4mAvSyncClock, VjH4mAudioAdpcmStream,
// VjH4mYuvPlanarDecoder, and vj::l10n::VjSubtitleTimelineSync.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include "l10n/vj_subtitle_timeline_sync.hpp"
#include "runtime/vj_h4m_audio_adpcm_stream.hpp"
#include "runtime/vj_h4m_av_sync_clock.hpp"
#include "runtime/vj_h4m_player.hpp"
#include "runtime/vj_h4m_yuv_planar_decoder.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

struct H4mFmvConfig {
    H4mSyncStreamConfig         sync_cfg{};
    uint32_t                    output_width         = 1920u;
    uint32_t                    output_height        = 1080u;
    vj::media::H4mMaskStyle     mask_style           = vj::media::H4mMaskStyle::CinemaFilmStrip;
    vj::l10n::SubTimelineLocale subtitle_locale      = vj::l10n::SubTimelineLocale::ZhCn;
    bool                        enforce_43_pillarbox = true;
};

struct H4mFmvPresentationState {
    bool                          active                = false;
    bool                          paused                = false;
    bool                          skipped               = false;
    bool                          eof_reached           = false;
    bool                          force_43_pillarbox    = true;
    uint64_t                      presented_frame       = 0ull;
    H4mSyncFrameAction            sync_action           = H4mSyncFrameAction::Hold;
    double                        audio_pts_ms          = 0.0;
    double                        video_pts_ms          = 0.0;
    double                        drift_ms              = 0.0;
    H4mSyncViewportRect           sync_viewport{};
    H4mYuvMaskHint                yuv_mask{};
    vj::media::H4mCompositeRect   composite_rect{};
    size_t                        audio_frames_decoded  = 0u;
    bool                          frame_converted_rgba8 = false;
    vj::l10n::SubTimelineSnapshot subtitles{};
};

class VjHostH4mFmvAdapter {
public:
    VjHostH4mFmvAdapter() = default;

    void reset();

    // Initializes FMV playback session with strict 4:3 pillarbox presentation enforcement.
    bool begin_fmv(const H4mFmvConfig& cfg);

    // Optional whole-stream HVQM4 container open forwarded to vj::media::H4mPlayer.
    bool open_h4m_stream(std::span<const uint8_t> h4m_stream);

    void set_output_dimensions(uint32_t output_width, uint32_t output_height) noexcept;
    void set_subtitle_locale(vj::l10n::SubTimelineLocale locale) noexcept;
    bool add_subtitle_cue(const vj::l10n::SubTimelineCue& cue);

    // Synchronized pause / resume / seek / START-skip across A/V clock, player & subtitles.
    void pause() noexcept;
    void resume() noexcept;
    bool seek_to_frame(uint64_t target_frame) noexcept;
    void skip_fmv() noexcept;

    // Decodes an HVQM4 audio packet (IMA-ADPCM or PCM16BE) and advances the audio-master clock.
    bool decode_audio_packet(
        const H4mAudPacketHeader& hdr,
        std::span<const uint8_t> payload,
        std::vector<StereoFrame>& out_frames
    );

    // Evaluates A/V sync clock, converts supplied YUV420 planar frame to RGBA8 when due,
    // updates trilingual subtitle timeline, and emits explicit 4:3 pillarbox geometry.
    H4mFmvPresentationState step_planar_frame(
        const H4mYuvPlanarFrame* planar_frame,
        std::vector<uint8_t>& out_rgba8
    );

    // Advances container-backed H4mPlayer up to target_usec and composites 4:3 masked RGBA8.
    H4mFmvPresentationState step_container_usec(
        uint64_t target_usec,
        std::vector<int16_t>& out_stereo_pcm,
        std::vector<uint8_t>& out_masked_rgba8
    );

    [[nodiscard]] H4mFmvPresentationState current_state() const;
    [[nodiscard]] bool is_active() const noexcept { return active_; }
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }
    [[nodiscard]] bool was_skipped() const noexcept { return skipped_; }
    [[nodiscard]] bool force_43_pillarbox() const noexcept { return cfg_.enforce_43_pillarbox; }

    [[nodiscard]] vj::media::H4mPlayer& player() noexcept { return player_; }
    [[nodiscard]] const vj::media::H4mPlayer& player() const noexcept { return player_; }

    [[nodiscard]] VjH4mAvSyncClock& sync_clock() noexcept { return sync_clock_; }
    [[nodiscard]] const VjH4mAvSyncClock& sync_clock() const noexcept { return sync_clock_; }

    [[nodiscard]] VjH4mAudioAdpcmStream& audio_stream() noexcept { return audio_stream_; }
    [[nodiscard]] const VjH4mAudioAdpcmStream& audio_stream() const noexcept { return audio_stream_; }

    [[nodiscard]] vj::l10n::VjSubtitleTimelineSync& subtitles() noexcept { return subtitles_; }
    [[nodiscard]] const vj::l10n::VjSubtitleTimelineSync& subtitles() const noexcept { return subtitles_; }

private:
    H4mFmvConfig                   cfg_{};
    vj::media::H4mPlayer           player_{};
    VjH4mAvSyncClock               sync_clock_{};
    VjH4mAudioAdpcmStream          audio_stream_{};
    vj::l10n::VjSubtitleTimelineSync subtitles_{};

    bool     active_               = false;
    bool     paused_               = false;
    bool     skipped_              = false;
    bool     eof_reached_          = false;
    uint64_t last_presented_frame_ = 0ull;
    size_t   total_audio_decoded_  = 0u;
};

} // namespace vj::runtime
