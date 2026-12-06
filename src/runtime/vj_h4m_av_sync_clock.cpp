#include "vj_h4m_av_sync_clock.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

void VjH4mAvSyncClock::reset() noexcept {
    cfg_                    = H4mSyncStreamConfig{};
    playing_                = false;
    paused_                 = false;
    audio_samples_consumed_ = 0ull;
    current_video_frame_    = 0ull;
    frames_presented_       = 0ull;
    frames_held_            = 0ull;
    frames_skipped_         = 0ull;
    max_abs_drift_ms_       = 0.0;
}

bool VjH4mAvSyncClock::begin_movie(const H4mSyncStreamConfig& cfg) noexcept {
    if (cfg.video_fps_num == 0u || cfg.video_fps_den == 0u || cfg.audio_sample_rate == 0u) {
        return false;
    }
    reset();
    cfg_     = cfg;
    playing_ = true;
    paused_  = false;
    return true;
}

void VjH4mAvSyncClock::end_movie() noexcept {
    playing_ = false;
    paused_  = false;
}

void VjH4mAvSyncClock::pause() noexcept {
    if (playing_) {
        paused_ = true;
    }
}

void VjH4mAvSyncClock::resume() noexcept {
    if (playing_) {
        paused_ = false;
    }
}

bool VjH4mAvSyncClock::seek_to_frame(uint64_t target_frame) noexcept {
    if (!playing_) {
        return false;
    }
    if (cfg_.total_video_frames > 0ull && target_frame >= cfg_.total_video_frames) {
        return false;
    }
    current_video_frame_ = target_frame;
    const double target_sec = (video_pts_ms(target_frame) / 1000.0);
    audio_samples_consumed_ = static_cast<uint64_t>(
        std::llround(target_sec * static_cast<double>(cfg_.audio_sample_rate))
    );
    return true;
}

void VjH4mAvSyncClock::consume_audio_samples(uint64_t sample_frames) noexcept {
    if (!playing_ || paused_) {
        return;
    }
    audio_samples_consumed_ += sample_frames;
}

double VjH4mAvSyncClock::frame_duration_ms() const noexcept {
    if (cfg_.video_fps_num == 0u) {
        return 33.3667;
    }
    return (1000.0 * static_cast<double>(cfg_.video_fps_den)) / static_cast<double>(cfg_.video_fps_num);
}

double VjH4mAvSyncClock::audio_master_pts_ms() const noexcept {
    if (cfg_.audio_sample_rate == 0u) {
        return 0.0;
    }
    return (1000.0 * static_cast<double>(audio_samples_consumed_)) / static_cast<double>(cfg_.audio_sample_rate);
}

double VjH4mAvSyncClock::video_pts_ms(uint64_t frame_index) const noexcept {
    return static_cast<double>(frame_index) * frame_duration_ms();
}

H4mSyncGopFrameKind VjH4mAvSyncClock::gop_frame_kind(uint64_t frame_index) const noexcept {
    const uint32_t gop = (cfg_.gop_size == 0u) ? 15u : cfg_.gop_size;
    const uint64_t pos = frame_index % static_cast<uint64_t>(gop);
    if (pos == 0ull) {
        return H4mSyncGopFrameKind::IFrame;
    }
    return ((pos % 3ull) == 0ull) ? H4mSyncGopFrameKind::PFrame : H4mSyncGopFrameKind::BFrame;
}

H4mSyncDecision VjH4mAvSyncClock::evaluate_video_step() noexcept {
    H4mSyncDecision d{};
    d.fmv_43_lock_active = playing_;
    d.audio_pts_ms       = audio_master_pts_ms();
    d.video_pts_ms       = video_pts_ms(current_video_frame_);
    d.drift_ms           = d.video_pts_ms - d.audio_pts_ms;

    if (!playing_) {
        d.action = H4mSyncFrameAction::Completed;
        return d;
    }

    if (cfg_.total_video_frames > 0ull && current_video_frame_ >= cfg_.total_video_frames) {
        playing_ = false;
        d.action = H4mSyncFrameAction::Completed;
        d.fmv_43_lock_active = false;
        return d;
    }

    const double frame_ms = frame_duration_ms();
    const uint64_t target_frame = (frame_ms > 0.0)
                                      ? static_cast<uint64_t>(std::floor(d.audio_pts_ms / frame_ms))
                                      : current_video_frame_;
    d.target_video_frame = target_frame;

    if (paused_) {
        d.action          = H4mSyncFrameAction::Hold;
        d.presented_frame = current_video_frame_;
        ++frames_held_;
        return d;
    }

    const double abs_drift = std::fabs(d.drift_ms);
    if (abs_drift > max_abs_drift_ms_) {
        max_abs_drift_ms_ = abs_drift;
    }

    if (d.drift_ms > cfg_.drift_tolerance_ms) {
        // Video is ahead of audio master clock -> hold current frame
        d.action          = H4mSyncFrameAction::Hold;
        d.presented_frame = current_video_frame_;
        ++frames_held_;
        return d;
    }

    if (d.drift_ms < -cfg_.drift_tolerance_ms && target_frame > current_video_frame_) {
        // Video lags behind audio master clock -> skip ahead to catch up
        const uint64_t clamped_target =
            (cfg_.total_video_frames > 0ull && target_frame >= cfg_.total_video_frames)
                ? (cfg_.total_video_frames - 1ull)
                : target_frame;
        const uint64_t skip_cnt = clamped_target - current_video_frame_;
        d.action          = H4mSyncFrameAction::Skip;
        d.frames_to_skip  = static_cast<uint32_t>(skip_cnt);
        d.presented_frame = clamped_target;
        frames_skipped_ += skip_cnt;
        current_video_frame_ = clamped_target + 1ull;
        ++frames_presented_;
        return d;
    }

    // Within drift tolerance -> present current frame and advance
    d.action          = H4mSyncFrameAction::Present;
    d.presented_frame = current_video_frame_;
    ++current_video_frame_;
    ++frames_presented_;
    return d;
}

H4mSyncViewportRect VjH4mAvSyncClock::compute_43_viewport(
    uint32_t output_width,
    uint32_t output_height
) const noexcept {
    H4mSyncViewportRect rect{};
    rect.fmv_43_locked = playing_;
    if (output_width == 0u || output_height == 0u) {
        return rect;
    }

    // Strict 4:3 aspect ratio box centered inside output surface (pillarbox on 16:9 / 21:9)
    const uint64_t target_w_from_h = (static_cast<uint64_t>(output_height) * 4ull) / 3ull;
    if (target_w_from_h <= static_cast<uint64_t>(output_width)) {
        rect.width            = static_cast<uint32_t>(target_w_from_h);
        rect.height           = output_height;
        rect.x                = (output_width - rect.width) / 2u;
        rect.y                = 0u;
        rect.pillarbox_active = (rect.width < output_width);
    } else {
        const uint64_t target_h_from_w = (static_cast<uint64_t>(output_width) * 3ull) / 4ull;
        rect.width            = output_width;
        rect.height           = static_cast<uint32_t>(target_h_from_w);
        rect.x                = 0u;
        rect.y                = (output_height - rect.height) / 2u;
        rect.pillarbox_active = false;
    }
    return rect;
}

H4mSyncStats VjH4mAvSyncClock::stats() const noexcept {
    H4mSyncStats st{};
    st.audio_samples_consumed = audio_samples_consumed_;
    st.frames_presented       = frames_presented_;
    st.frames_held            = frames_held_;
    st.frames_skipped         = frames_skipped_;
    st.max_abs_drift_ms       = max_abs_drift_ms_;
    st.playing                = playing_;
    st.paused                 = paused_;
    st.fmv_43_locked          = playing_;
    return st;
}

} // namespace vj::runtime
