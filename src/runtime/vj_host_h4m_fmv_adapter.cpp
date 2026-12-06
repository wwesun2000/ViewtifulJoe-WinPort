#include "runtime/vj_host_h4m_fmv_adapter.hpp"

namespace vj::runtime {

void VjHostH4mFmvAdapter::reset() {
    player_.close();
    sync_clock_.reset();
    audio_stream_.reset();
    subtitles_.clear_track();
    cfg_ = H4mFmvConfig{};
    active_ = false;
    paused_ = false;
    skipped_ = false;
    eof_reached_ = false;
    last_presented_frame_ = 0ull;
    total_audio_decoded_ = 0u;
}

bool VjHostH4mFmvAdapter::begin_fmv(const H4mFmvConfig& cfg) {
    reset();
    cfg_ = cfg;
    cfg_.enforce_43_pillarbox = true; // DEC-022: FMV is strictly 4:3 pillarboxed, never stretched

    if (cfg_.output_width == 0u) {
        cfg_.output_width = 1920u;
    }
    if (cfg_.output_height == 0u) {
        cfg_.output_height = 1080u;
    }

    if (!sync_clock_.begin_movie(cfg_.sync_cfg)) {
        return false;
    }

    subtitles_.begin_sequence(
        vj::l10n::SubTimelineTrackKind::FmvH4m,
        cfg_.output_width,
        cfg_.output_height
    );
    subtitles_.set_locale(cfg_.subtitle_locale);

    active_ = true;
    paused_ = false;
    skipped_ = false;
    eof_reached_ = false;
    last_presented_frame_ = 0ull;
    total_audio_decoded_ = 0u;
    return true;
}

bool VjHostH4mFmvAdapter::open_h4m_stream(std::span<const uint8_t> h4m_stream) {
    return player_.open(h4m_stream);
}

void VjHostH4mFmvAdapter::set_output_dimensions(uint32_t output_width, uint32_t output_height) noexcept {
    if (output_width == 0u || output_height == 0u) {
        return;
    }
    cfg_.output_width = output_width;
    cfg_.output_height = output_height;
    subtitles_.set_output_dimensions(output_width, output_height);
}

void VjHostH4mFmvAdapter::set_subtitle_locale(vj::l10n::SubTimelineLocale locale) noexcept {
    cfg_.subtitle_locale = locale;
    subtitles_.set_locale(locale);
}

bool VjHostH4mFmvAdapter::add_subtitle_cue(const vj::l10n::SubTimelineCue& cue) {
    return subtitles_.add_cue(cue);
}

void VjHostH4mFmvAdapter::pause() noexcept {
    if (!active_ || skipped_) {
        return;
    }
    paused_ = true;
    sync_clock_.pause();
    subtitles_.pause();
}

void VjHostH4mFmvAdapter::resume() noexcept {
    if (!active_ || skipped_) {
        return;
    }
    paused_ = false;
    sync_clock_.resume();
    subtitles_.resume();
}

bool VjHostH4mFmvAdapter::seek_to_frame(uint64_t target_frame) noexcept {
    if (!active_ || skipped_) {
        return false;
    }
    if (!sync_clock_.seek_to_frame(target_frame)) {
        return false;
    }
    subtitles_.seek_frame(target_frame);
    last_presented_frame_ = target_frame;
    return true;
}

void VjHostH4mFmvAdapter::skip_fmv() noexcept {
    player_.skip_and_reset(true);
    sync_clock_.end_movie();
    (void)audio_stream_.flush_eof();
    subtitles_.trigger_start_skip();
    active_ = false;
    paused_ = false;
    skipped_ = true;
    eof_reached_ = true;
}

bool VjHostH4mFmvAdapter::decode_audio_packet(
    const H4mAudPacketHeader& hdr,
    std::span<const uint8_t> payload,
    std::vector<StereoFrame>& out_frames
) {
    if (!active_ || skipped_) {
        out_frames.clear();
        return false;
    }
    if (!audio_stream_.decode_packet(hdr, payload, out_frames)) {
        return false;
    }
    total_audio_decoded_ += out_frames.size();
    if (!paused_) {
        sync_clock_.consume_audio_samples(static_cast<uint64_t>(out_frames.size()));
    }
    return true;
}

H4mFmvPresentationState VjHostH4mFmvAdapter::step_planar_frame(
    const H4mYuvPlanarFrame* planar_frame,
    std::vector<uint8_t>& out_rgba8
) {
    H4mFmvPresentationState st{};
    st.active = active_;
    st.paused = paused_;
    st.skipped = skipped_;
    st.eof_reached = eof_reached_;
    st.force_43_pillarbox = cfg_.enforce_43_pillarbox;
    st.audio_frames_decoded = total_audio_decoded_;
    st.sync_viewport = sync_clock_.compute_43_viewport(cfg_.output_width, cfg_.output_height);
    st.yuv_mask = VjH4mYuvPlanarDecoder::compute_fmv_4x3_mask(cfg_.output_width, cfg_.output_height);
    st.composite_rect = vj::media::compute_h4m_pillarbox_rect(
        cfg_.output_width, cfg_.output_height, 4.0f / 3.0f
    );

    if (!active_ || skipped_) {
        st.subtitles = subtitles_.current_snapshot();
        return st;
    }

    const H4mSyncDecision dec = sync_clock_.evaluate_video_step();
    st.sync_action = dec.action;
    st.audio_pts_ms = dec.audio_pts_ms;
    st.video_pts_ms = dec.video_pts_ms;
    st.drift_ms = dec.drift_ms;
    st.presented_frame = dec.presented_frame;

    if (dec.action == H4mSyncFrameAction::Completed) {
        eof_reached_ = true;
        active_ = false;
        st.eof_reached = true;
        st.active = false;
        (void)audio_stream_.flush_eof();
    } else if (!paused_ &&
               (dec.action == H4mSyncFrameAction::Present || dec.action == H4mSyncFrameAction::Skip)) {
        last_presented_frame_ = dec.presented_frame;
        subtitles_.advance_to_frame(dec.presented_frame);
        if (planar_frame != nullptr) {
            const H4mYuvConvertResult conv = VjH4mYuvPlanarDecoder::convert_to_rgba8(
                *planar_frame, out_rgba8, cfg_.output_width, cfg_.output_height
            );
            st.frame_converted_rgba8 = conv.ok;
            st.yuv_mask = conv.fmv_mask;
        }
    }

    st.subtitles = subtitles_.current_snapshot();
    return st;
}

H4mFmvPresentationState VjHostH4mFmvAdapter::step_container_usec(
    uint64_t target_usec,
    std::vector<int16_t>& out_stereo_pcm,
    std::vector<uint8_t>& out_masked_rgba8
) {
    H4mFmvPresentationState st = current_state();
    if (!active_ || skipped_ || paused_ || !player_.is_open()) {
        return st;
    }

    const vj::media::H4mPlaybackTickResult tick = player_.step_to_time_usec(target_usec, out_stereo_pcm);
    if (tick.audio_stereo_frames_decoded > 0u) {
        total_audio_decoded_ += tick.audio_stereo_frames_decoded;
        sync_clock_.consume_audio_samples(tick.audio_stereo_frames_decoded);
    }

    if (tick.video_frame_updated) {
        last_presented_frame_ = tick.video_frame_index;
        subtitles_.advance_to_frame(tick.video_frame_index);
        st.composite_rect = player_.composite_masked_rgba8(
            cfg_.output_width, cfg_.output_height, out_masked_rgba8, cfg_.mask_style
        );
        st.frame_converted_rgba8 = !out_masked_rgba8.empty();
    }

    st.presented_frame = tick.video_frame_index;
    st.audio_pts_ms = static_cast<double>(tick.audio_pts_usec) / 1000.0;
    st.video_pts_ms = static_cast<double>(tick.video_pts_usec) / 1000.0;
    st.drift_ms = static_cast<double>(tick.av_drift_usec) / 1000.0;
    st.audio_frames_decoded = total_audio_decoded_;

    if (tick.eof_reached) {
        eof_reached_ = true;
        active_ = false;
        st.eof_reached = true;
        st.active = false;
        st.sync_action = H4mSyncFrameAction::Completed;
    } else {
        st.sync_action = tick.video_frame_updated ? H4mSyncFrameAction::Present : H4mSyncFrameAction::Hold;
    }

    st.subtitles = subtitles_.current_snapshot();
    return st;
}

H4mFmvPresentationState VjHostH4mFmvAdapter::current_state() const {
    H4mFmvPresentationState st{};
    st.active = active_;
    st.paused = paused_;
    st.skipped = skipped_;
    st.eof_reached = eof_reached_;
    st.force_43_pillarbox = cfg_.enforce_43_pillarbox;
    st.presented_frame = last_presented_frame_;
    st.audio_pts_ms = sync_clock_.audio_master_pts_ms();
    st.video_pts_ms = sync_clock_.video_pts_ms(last_presented_frame_);
    st.drift_ms = st.video_pts_ms - st.audio_pts_ms;
    st.sync_viewport = sync_clock_.compute_43_viewport(cfg_.output_width, cfg_.output_height);
    st.yuv_mask = VjH4mYuvPlanarDecoder::compute_fmv_4x3_mask(cfg_.output_width, cfg_.output_height);
    st.composite_rect = vj::media::compute_h4m_pillarbox_rect(
        cfg_.output_width, cfg_.output_height, 4.0f / 3.0f
    );
    st.audio_frames_decoded = total_audio_decoded_;
    st.subtitles = subtitles_.current_snapshot();
    return st;
}

} // namespace vj::runtime
