#include "runtime/vj_prod_h4m_cutscene_theater.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

void VjProdH4mCutsceneTheater::reset() noexcept {
    mode_                  = ProdTheaterMode::Idle;
    fmv_cfg_               = ProdTheaterFmvConfig{};
    cutscene_script_       = vj::decompiled::CutDirScript{};
    output_width_          = 1920u;
    output_height_         = 1080u;
    locale_                = vj::l10n::SubTimelineLocale::ZhCn;
    active_                = false;
    paused_                = false;
    skipped_               = false;
    finished_              = false;
    current_frame_         = 0ull;
    audio_pts_ms_          = 0.0;
    video_pts_ms_          = 0.0;
    drift_clamp_count_     = 0ull;
    start_hold_frames_     = 0u;
    next_kf_idx_           = 0u;
    active_letterbox_      = vj::decompiled::CutDirLetterboxMode::Letterbox4x3;
    active_camera_cue_     = 0u;
    active_subtitle_cue_   = 0u;
    active_subtitle_page_  = 0u;
    total_keyframes_fired_ = 0u;
    subtitle_cues_.clear();
}

bool VjProdH4mCutsceneTheater::begin_fmv(const ProdTheaterFmvConfig& cfg) {
    if (cfg.total_video_frames == 0u || cfg.fps <= 0.0 || cfg.output_width == 0u || cfg.output_height == 0u) {
        return false;
    }
    fmv_cfg_               = cfg;
    mode_                  = ProdTheaterMode::PreRenderedH4mFmv;
    output_width_          = cfg.output_width;
    output_height_         = cfg.output_height;
    locale_                = cfg.subtitle_locale;
    active_                = true;
    paused_                = false;
    skipped_               = false;
    finished_              = false;
    current_frame_         = 0ull;
    audio_pts_ms_          = 0.0;
    video_pts_ms_          = 0.0;
    drift_clamp_count_     = 0ull;
    start_hold_frames_     = 0u;
    active_letterbox_      = vj::decompiled::CutDirLetterboxMode::Letterbox4x3;
    return true;
}

bool VjProdH4mCutsceneTheater::begin_in_engine_cutscene(
    const vj::decompiled::CutDirScript& script,
    uint32_t output_width,
    uint32_t output_height,
    vj::l10n::SubTimelineLocale locale
) {
    if (script.duration_frames == 0u || output_width == 0u || output_height == 0u) {
        return false;
    }
    cutscene_script_ = script;
    std::stable_sort(
        cutscene_script_.keyframes.begin(),
        cutscene_script_.keyframes.end(),
        [](const vj::decompiled::CutDirKeyframe& a, const vj::decompiled::CutDirKeyframe& b) {
            return a.trigger_frame < b.trigger_frame;
        }
    );
    mode_                  = ProdTheaterMode::InEngineCutscene;
    output_width_          = output_width;
    output_height_         = output_height;
    locale_                = locale;
    active_                = true;
    paused_                = false;
    skipped_               = false;
    finished_              = false;
    current_frame_         = 0ull;
    audio_pts_ms_          = 0.0;
    video_pts_ms_          = 0.0;
    start_hold_frames_     = 0u;
    next_kf_idx_           = 0u;
    active_letterbox_      = script.initial_mask;
    active_camera_cue_     = 0u;
    active_subtitle_cue_   = 0u;
    active_subtitle_page_  = 0u;
    total_keyframes_fired_ = 0u;
    return true;
}

void VjProdH4mCutsceneTheater::set_output_dimensions(uint32_t output_width, uint32_t output_height) noexcept {
    if (output_width > 0u && output_height > 0u) {
        output_width_  = output_width;
        output_height_ = output_height;
    }
}

void VjProdH4mCutsceneTheater::set_subtitle_locale(vj::l10n::SubTimelineLocale locale) noexcept {
    locale_ = locale;
}

bool VjProdH4mCutsceneTheater::add_subtitle_cue(const vj::l10n::SubTimelineCue& cue) {
    if (cue.end_frame <= cue.start_frame) {
        return false;
    }
    subtitle_cues_.push_back(cue);
    std::stable_sort(
        subtitle_cues_.begin(),
        subtitle_cues_.end(),
        [](const vj::l10n::SubTimelineCue& a, const vj::l10n::SubTimelineCue& b) {
            if (a.start_frame != b.start_frame) {
                return a.start_frame < b.start_frame;
            }
            return a.priority > b.priority;
        }
    );
    return true;
}

void VjProdH4mCutsceneTheater::pause() noexcept {
    paused_ = true;
}

void VjProdH4mCutsceneTheater::resume() noexcept {
    paused_ = false;
}

bool VjProdH4mCutsceneTheater::seek_to_frame(uint64_t target_frame) noexcept {
    if (mode_ == ProdTheaterMode::Idle) {
        return false;
    }
    if (mode_ == ProdTheaterMode::PreRenderedH4mFmv) {
        const uint64_t clamped = (std::min)(target_frame, static_cast<uint64_t>(fmv_cfg_.total_video_frames));
        current_frame_ = clamped;
        const double ms_per_frame = 1000.0 / fmv_cfg_.fps;
        video_pts_ms_  = static_cast<double>(clamped) * ms_per_frame;
        audio_pts_ms_  = video_pts_ms_;
        finished_      = (clamped >= static_cast<uint64_t>(fmv_cfg_.total_video_frames));
        active_        = !finished_ && !skipped_;
        return true;
    }

    const uint64_t clamped = (std::min)(target_frame, static_cast<uint64_t>(cutscene_script_.duration_frames));
    current_frame_         = clamped;
    active_letterbox_      = cutscene_script_.initial_mask;
    active_camera_cue_     = 0u;
    active_subtitle_cue_   = 0u;
    active_subtitle_page_  = 0u;
    next_kf_idx_           = 0u;
    while (next_kf_idx_ < cutscene_script_.keyframes.size() &&
           cutscene_script_.keyframes[next_kf_idx_].trigger_frame < clamped) {
        apply_cutscene_keyframe(cutscene_script_.keyframes[next_kf_idx_]);
        ++next_kf_idx_;
    }
    finished_ = (clamped >= static_cast<uint64_t>(cutscene_script_.duration_frames));
    active_   = !finished_ && !skipped_;
    return true;
}

void VjProdH4mCutsceneTheater::trigger_start_skip_immediate() noexcept {
    skipped_  = true;
    finished_ = true;
    active_   = false;
}

void VjProdH4mCutsceneTheater::advance_audio_master_samples(
    uint32_t stereo_frames,
    uint32_t sample_rate_hz
) noexcept {
    if (paused_ || !active_ || mode_ != ProdTheaterMode::PreRenderedH4mFmv) {
        return;
    }
    const uint32_t rate = (sample_rate_hz > 0u) ? sample_rate_hz : fmv_cfg_.audio_rate_hz;
    if (rate == 0u) {
        return;
    }
    audio_pts_ms_ += (static_cast<double>(stereo_frames) * 1000.0) / static_cast<double>(rate);
}

ProdTheaterMaskRect VjProdH4mCutsceneTheater::compute_43_pillarbox_rect(
    uint32_t output_w,
    uint32_t output_h,
    bool enforce_43
) noexcept {
    ProdTheaterMaskRect r{};
    r.output_w = output_w;
    r.output_h = output_h;
    if (output_w == 0u || output_h == 0u) {
        return r;
    }

    if (!enforce_43) {
        r.content_x        = 0u;
        r.content_y        = 0u;
        r.content_w        = output_w;
        r.content_h        = output_h;
        r.left_bar_w       = 0u;
        r.right_bar_x      = output_w;
        r.right_bar_w      = 0u;
        r.pillarbox_active = false;
        return r;
    }

    const double out_aspect = static_cast<double>(output_w) / static_cast<double>(output_h);
    constexpr double kTarget43 = 4.0 / 3.0;
    if (out_aspect <= kTarget43 + 0.005) {
        r.content_x        = 0u;
        r.content_y        = 0u;
        r.content_w        = output_w;
        r.content_h        = output_h;
        r.left_bar_w       = 0u;
        r.right_bar_x      = output_w;
        r.right_bar_w      = 0u;
        r.pillarbox_active = false;
        return r;
    }

    uint32_t cw = static_cast<uint32_t>(std::lround(static_cast<double>(output_h) * kTarget43));
    cw &= ~1u; // Snap to even pixel boundary (8-byte RGBA8 / 4:2:2 YUV alignment)
    cw = (std::min)(output_w, (std::max)(2u, cw));
    uint32_t cx = ((output_w - cw) / 2u) & ~1u;

    r.content_x        = cx;
    r.content_y        = 0u;
    r.content_w        = cw;
    r.content_h        = output_h;
    r.left_bar_w       = cx;
    r.right_bar_x      = cx + cw;
    r.right_bar_w      = (output_w > r.right_bar_x) ? (output_w - r.right_bar_x) : 0u;
    r.pillarbox_active = (r.left_bar_w > 0u || r.right_bar_w > 0u);
    return r;
}

ProdTheaterMaskRect VjProdH4mCutsceneTheater::composite_43_masked_rgba8(
    std::span<const uint8_t> src_rgba8,
    uint32_t src_w,
    uint32_t src_h,
    std::vector<uint8_t>& out_rgba8
) const {
    const bool enforce_43 = (mode_ == ProdTheaterMode::PreRenderedH4mFmv)
        ? fmv_cfg_.enforce_43_mask
        : (active_letterbox_ == vj::decompiled::CutDirLetterboxMode::Letterbox4x3);
    const ProdTheaterMaskRect rect = compute_43_pillarbox_rect(output_width_, output_height_, enforce_43);

    const size_t total_bytes = static_cast<size_t>(output_width_) * static_cast<size_t>(output_height_) * 4u;
    out_rgba8.assign(total_bytes, 0u);

    // Fill alpha=0xFF across entire output; add cinema film strip sprocket accents on pillarbox bars if configured.
    for (uint32_t y = 0u; y < output_height_; ++y) {
        for (uint32_t x = 0u; x < output_width_; ++x) {
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(output_width_) + static_cast<size_t>(x)) * 4u;
            const bool in_bar = (x < rect.content_x) || (x >= rect.right_bar_x);
            if (in_bar && fmv_cfg_.mask_style == ProdTheaterMaskStyle::CinemaFilmStrip &&
                ((y % 32u) >= 8u && (y % 32u) < 20u) &&
                ((x >= 8u && x < 24u) || (x + 24u >= output_width_ && x + 8u < output_width_))) {
                out_rgba8[idx + 0u] = 24u;
                out_rgba8[idx + 1u] = 24u;
                out_rgba8[idx + 2u] = 28u;
                out_rgba8[idx + 3u] = 255u;
            } else {
                out_rgba8[idx + 0u] = 0u;
                out_rgba8[idx + 1u] = 0u;
                out_rgba8[idx + 2u] = 0u;
                out_rgba8[idx + 3u] = 255u;
            }
        }
    }

    const size_t need_src = static_cast<size_t>(src_w) * static_cast<size_t>(src_h) * 4u;
    if (src_w == 0u || src_h == 0u || src_rgba8.size() < need_src || rect.content_w == 0u || rect.content_h == 0u) {
        return rect;
    }

    // Nearest-neighbor centered blit strictly inside [content_x, content_x + content_w) with zero bleed into bars.
    for (uint32_t dy = 0u; dy < rect.content_h; ++dy) {
        const uint32_t sy = (dy * src_h) / rect.content_h;
        for (uint32_t dx = 0u; dx < rect.content_w; ++dx) {
            const uint32_t sx = (dx * src_w) / rect.content_w;
            const size_t sidx = (static_cast<size_t>(sy) * static_cast<size_t>(src_w) + static_cast<size_t>(sx)) * 4u;
            const size_t didx = (static_cast<size_t>(rect.content_y + dy) * static_cast<size_t>(output_width_) +
                                 static_cast<size_t>(rect.content_x + dx)) * 4u;
            out_rgba8[didx + 0u] = src_rgba8[sidx + 0u];
            out_rgba8[didx + 1u] = src_rgba8[sidx + 1u];
            out_rgba8[didx + 2u] = src_rgba8[sidx + 2u];
            out_rgba8[didx + 3u] = 255u;
        }
    }

    return rect;
}

const std::string& VjProdH4mCutsceneTheater::pick_locale_text(
    const vj::l10n::SubTimelineCue& cue
) const noexcept {
    switch (locale_) {
        case vj::l10n::SubTimelineLocale::ZhCn:
            return !cue.text_zh_cn.empty() ? cue.text_zh_cn : cue.text_en_us;
        case vj::l10n::SubTimelineLocale::EnUs:
            return !cue.text_en_us.empty() ? cue.text_en_us : cue.text_zh_cn;
        case vj::l10n::SubTimelineLocale::JaJp:
            return !cue.text_ja_jp.empty() ? cue.text_ja_jp : cue.text_en_us;
    }
    return cue.text_zh_cn;
}

vj::l10n::SubTimelineSnapshot VjProdH4mCutsceneTheater::build_subtitle_snapshot(uint64_t frame) const {
    vj::l10n::SubTimelineSnapshot snap{};
    snap.current_frame = frame;
    snap.active        = active_;
    snap.paused        = paused_;
    snap.skipped       = skipped_;
    snap.track_kind    = (mode_ == ProdTheaterMode::PreRenderedH4mFmv)
        ? vj::l10n::SubTimelineTrackKind::FmvH4m
        : vj::l10n::SubTimelineTrackKind::StageIntroCutscene;
    snap.locale        = locale_;

    const bool enforce_43 = (mode_ == ProdTheaterMode::PreRenderedH4mFmv)
        ? fmv_cfg_.enforce_43_mask
        : (active_letterbox_ == vj::decompiled::CutDirLetterboxMode::Letterbox4x3);
    const ProdTheaterMaskRect mr = compute_43_pillarbox_rect(output_width_, output_height_, enforce_43);

    snap.viewport_rect.x                = static_cast<float>(mr.content_x);
    snap.viewport_rect.y                = static_cast<float>(mr.content_y);
    snap.viewport_rect.width            = static_cast<float>(mr.content_w);
    snap.viewport_rect.height           = static_cast<float>(mr.content_h);
    snap.viewport_rect.pillarbox_active = mr.pillarbox_active;

    if (skipped_ || finished_) {
        return snap;
    }

    float bottom_cursor = snap.viewport_rect.y + snap.viewport_rect.height * 0.88f;
    const float cue_h   = snap.viewport_rect.height * 0.08f;
    const float margin_x = snap.viewport_rect.width * 0.06f;

    for (const auto& cue : subtitle_cues_) {
        if (frame >= cue.start_frame && frame < cue.end_frame) {
            vj::l10n::SubTimelineActiveCue ac{};
            ac.cue_id        = cue.cue_id;
            ac.start_frame   = cue.start_frame;
            ac.end_frame     = cue.end_frame;
            ac.priority      = cue.priority;
            ac.speaker_utf8  = cue.speaker_utf8;
            ac.resolved_text = pick_locale_text(cue);
            ac.progress_01   = static_cast<float>(frame - cue.start_frame) /
                               static_cast<float>((std::max)(uint64_t{ 1ull }, cue.end_frame - cue.start_frame));
            ac.subtitle_rect.x                = snap.viewport_rect.x + margin_x;
            ac.subtitle_rect.y                = bottom_cursor - cue_h;
            ac.subtitle_rect.width            = snap.viewport_rect.width - (margin_x * 2.0f);
            ac.subtitle_rect.height           = cue_h;
            ac.subtitle_rect.pillarbox_active = mr.pillarbox_active;
            bottom_cursor -= (cue_h + 6.0f);
            snap.active_cues.push_back(std::move(ac));
        }
    }
    return snap;
}

void VjProdH4mCutsceneTheater::apply_cutscene_keyframe(
    const vj::decompiled::CutDirKeyframe& kf
) noexcept {
    switch (kf.kind) {
        case vj::decompiled::CutDirCueKind::CameraShot:
            active_camera_cue_ = kf.cue_id;
            break;
        case vj::decompiled::CutDirCueKind::SubtitleCtrl04:
            active_subtitle_cue_  = kf.cue_id;
            active_subtitle_page_ = kf.subtitle_page;
            break;
        case vj::decompiled::CutDirCueKind::LetterboxChange:
            active_letterbox_ = kf.letterbox_mode;
            break;
        case vj::decompiled::CutDirCueKind::AudioStinger:
            break;
    }
    ++total_keyframes_fired_;
}

ProdTheaterStepReport VjProdH4mCutsceneTheater::step_fmv_frame(bool start_held) {
    ProdTheaterStepReport rep{};
    rep.mode = mode_;

    if (mode_ != ProdTheaterMode::PreRenderedH4mFmv) {
        return rep;
    }

    if (active_ && !paused_ && fmv_cfg_.skippable) {
        if (start_held) {
            ++start_hold_frames_;
            if (start_hold_frames_ >= (std::max)(1u, fmv_cfg_.skip_hold_frames)) {
                trigger_start_skip_immediate();
            }
        } else {
            start_hold_frames_ = 0u;
        }
    }

    const double ms_per_frame = 1000.0 / fmv_cfg_.fps;
    double drift = audio_pts_ms_ - video_pts_ms_;
    bool clamped = false;

    if (active_ && !paused_) {
        if (std::fabs(drift) > kMaxAvDriftMs) {
            clamped = true;
            ++drift_clamp_count_;
            video_pts_ms_ = audio_pts_ms_;
            current_frame_ = static_cast<uint64_t>(std::floor(video_pts_ms_ / ms_per_frame));
            drift = 0.0;
            rep.sync_action = ProdTheaterSyncAction::DropCatchup;
        } else if (drift >= ms_per_frame * 1.5) {
            ++current_frame_;
            video_pts_ms_ = static_cast<double>(current_frame_) * ms_per_frame;
            rep.sync_action = ProdTheaterSyncAction::DropCatchup;
        } else if (drift >= ms_per_frame * 0.5) {
            ++current_frame_;
            video_pts_ms_ = static_cast<double>(current_frame_) * ms_per_frame;
            rep.sync_action = ProdTheaterSyncAction::Present;
        } else {
            rep.sync_action = ProdTheaterSyncAction::Hold;
        }

        if (current_frame_ >= static_cast<uint64_t>(fmv_cfg_.total_video_frames)) {
            current_frame_ = static_cast<uint64_t>(fmv_cfg_.total_video_frames);
            finished_      = true;
            active_        = false;
        }
    }

    rep.active           = active_;
    rep.paused           = paused_;
    rep.skipped          = skipped_;
    rep.finished         = finished_;
    rep.current_frame    = current_frame_;
    rep.audio_pts_ms     = audio_pts_ms_;
    rep.video_pts_ms     = video_pts_ms_;
    rep.drift_ms         = audio_pts_ms_ - video_pts_ms_;
    rep.drift_clamped    = clamped;
    rep.mask_rect        = compute_43_pillarbox_rect(output_width_, output_height_, fmv_cfg_.enforce_43_mask);
    rep.active_letterbox = active_letterbox_;
    rep.subtitles        = build_subtitle_snapshot(current_frame_);
    return rep;
}

ProdTheaterStepReport VjProdH4mCutsceneTheater::step_cutscene_frame(
    const vj::decompiled::CutDirInput& input
) {
    ProdTheaterStepReport rep{};
    rep.mode = mode_;

    if (mode_ != ProdTheaterMode::InEngineCutscene) {
        return rep;
    }

    if (active_ && !paused_) {
        const bool fast_skip = (input.g_sys_flags & vj::decompiled::kCutDirFastTitleSkipBit) != 0u;
        if (cutscene_script_.skippable) {
            if (fast_skip && (input.start_pressed || input.start_held)) {
                trigger_start_skip_immediate();
            } else if (input.start_held) {
                ++start_hold_frames_;
                if (start_hold_frames_ >= (std::max)(1u, cutscene_script_.skip_hold_frames)) {
                    trigger_start_skip_immediate();
                }
            } else {
                start_hold_frames_ = 0u;
            }
        }
    }

    if (active_ && !paused_) {
        while (next_kf_idx_ < cutscene_script_.keyframes.size() &&
               cutscene_script_.keyframes[next_kf_idx_].trigger_frame <= current_frame_) {
            const auto& kf = cutscene_script_.keyframes[next_kf_idx_];
            apply_cutscene_keyframe(kf);
            rep.fired_keyframes.push_back(kf);
            ++next_kf_idx_;
        }

        ++current_frame_;
        if (current_frame_ >= static_cast<uint64_t>(cutscene_script_.duration_frames)) {
            finished_ = true;
            active_   = false;
        }
    }

    const bool enforce_43 = (active_letterbox_ == vj::decompiled::CutDirLetterboxMode::Letterbox4x3);
    rep.active               = active_;
    rep.paused               = paused_;
    rep.skipped              = skipped_;
    rep.finished             = finished_;
    rep.current_frame        = current_frame_;
    rep.mask_rect            = compute_43_pillarbox_rect(output_width_, output_height_, enforce_43);
    rep.active_letterbox     = active_letterbox_;
    rep.active_camera_cue    = active_camera_cue_;
    rep.active_subtitle_cue  = active_subtitle_cue_;
    rep.active_subtitle_page = active_subtitle_page_;
    rep.subtitles            = build_subtitle_snapshot(current_frame_);
    return rep;
}

} // namespace vj::runtime
