#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room HVQM4 Movie GOP Frame Timing,
// Audio-Master A/V Drift Sync Clock & 4:3 Viewport Mask Trigger
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct H4mSync* identifiers to coexist cleanly with
// vj_h4m_demux.hpp, vj_h4m_player.hpp, and vj_audio_resampler.hpp.
// ============================================================================

#include <cstdint>

namespace vj::runtime {

enum class H4mSyncFrameAction : uint8_t {
    Present   = 0u, // Video PTS is within tolerance of audio master clock
    Hold      = 1u, // Video is ahead of audio -> hold current frame
    Skip      = 2u, // Video is behind audio -> drop/skip to catch up
    Completed = 3u  // End of FMV sequence reached
};

enum class H4mSyncGopFrameKind : uint8_t {
    IFrame = 0u,
    PFrame = 1u,
    BFrame = 2u
};

struct H4mSyncStreamConfig {
    uint32_t video_width         = 640u;
    uint32_t video_height        = 480u;
    uint32_t video_fps_num       = 30000u;
    uint32_t video_fps_den       = 1001u;
    uint32_t audio_sample_rate   = 32000u;
    uint32_t gop_size            = 15u;
    uint64_t total_video_frames  = 0ull;
    double   drift_tolerance_ms  = 22.0; // +/- 22 ms before hold/skip triggers
};

struct H4mSyncViewportRect {
    uint32_t x                = 0u;
    uint32_t y                = 0u;
    uint32_t width            = 640u;
    uint32_t height           = 480u;
    bool     pillarbox_active = false;
    bool     fmv_43_locked    = false;
};

struct H4mSyncDecision {
    H4mSyncFrameAction action              = H4mSyncFrameAction::Hold;
    uint64_t           target_video_frame  = 0ull;
    uint64_t           presented_frame     = 0ull;
    uint32_t           frames_to_skip      = 0u;
    double             audio_pts_ms        = 0.0;
    double             video_pts_ms        = 0.0;
    double             drift_ms            = 0.0; // video_pts_ms - audio_pts_ms
    bool               fmv_43_lock_active  = false;
};

struct H4mSyncStats {
    uint64_t audio_samples_consumed = 0ull;
    uint64_t frames_presented       = 0ull;
    uint64_t frames_held            = 0ull;
    uint64_t frames_skipped         = 0ull;
    double   max_abs_drift_ms       = 0.0;
    bool     playing                = false;
    bool     paused                 = false;
    bool     fmv_43_locked          = false;
};

class VjH4mAvSyncClock {
public:
    VjH4mAvSyncClock() noexcept = default;

    void reset() noexcept;
    bool begin_movie(const H4mSyncStreamConfig& cfg) noexcept;
    void end_movie() noexcept;

    void pause() noexcept;
    void resume() noexcept;
    bool seek_to_frame(uint64_t target_frame) noexcept;

    // Advances the audio-master clock by consumed PCM sample frames (ignored while paused).
    void consume_audio_samples(uint64_t sample_frames) noexcept;

    // Evaluates current video frame index against the audio-master PTS.
    H4mSyncDecision evaluate_video_step() noexcept;

    // Computes strict 4:3 centered viewport rectangle inside any 16:9 / 21:9 / arbitrary output surface.
    [[nodiscard]] H4mSyncViewportRect compute_43_viewport(
        uint32_t output_width,
        uint32_t output_height
    ) const noexcept;

    [[nodiscard]] double frame_duration_ms() const noexcept;
    [[nodiscard]] double audio_master_pts_ms() const noexcept;
    [[nodiscard]] double video_pts_ms(uint64_t frame_index) const noexcept;
    [[nodiscard]] H4mSyncGopFrameKind gop_frame_kind(uint64_t frame_index) const noexcept;
    [[nodiscard]] bool is_fmv_43_locked() const noexcept { return playing_; }
    [[nodiscard]] H4mSyncStats stats() const noexcept;

private:
    H4mSyncStreamConfig cfg_{};
    bool                playing_                = false;
    bool                paused_                 = false;
    uint64_t            audio_samples_consumed_ = 0ull;
    uint64_t            current_video_frame_    = 0ull;
    uint64_t            frames_presented_       = 0ull;
    uint64_t            frames_held_            = 0ull;
    uint64_t            frames_skipped_         = 0ull;
    double              max_abs_drift_ms_       = 0.0;
};

} // namespace vj::runtime
