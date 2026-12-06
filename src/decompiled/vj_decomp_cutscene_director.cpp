#include "vj_decomp_cutscene_director.hpp"

#include <algorithm>

namespace vj::decompiled {

void VjDecompCutsceneDirector::reset() noexcept {
    script_               = {};
    playing_              = false;
    finished_             = false;
    skipped_              = false;
    current_frame_        = 0u;
    start_hold_counter_   = 0u;
    skip_rejections_      = 0u;
    next_kf_index_        = 0u;
    active_letterbox_     = CutDirLetterboxMode::None;
    active_camera_cue_    = 0u;
    active_subtitle_cue_  = 0u;
    active_subtitle_page_ = 0u;
    total_cues_fired_     = 0u;
}

bool VjDecompCutsceneDirector::start_cutscene(const CutDirScript& script) {
    if (script.duration_frames == 0u) {
        return false;
    }
    reset();
    script_ = script;
    std::stable_sort(
        script_.keyframes.begin(),
        script_.keyframes.end(),
        [](const CutDirKeyframe& a, const CutDirKeyframe& b) {
            return a.trigger_frame < b.trigger_frame;
        }
    );
    playing_          = true;
    active_letterbox_ = script_.initial_mask;
    return true;
}

CutDirStepResult VjDecompCutsceneDirector::step_frame(const CutDirInput& input) {
    CutDirStepResult res{};
    if (!playing_ || finished_) {
        res.current_frame        = current_frame_;
        res.playing              = playing_;
        res.finished             = finished_;
        res.skipped              = skipped_;
        res.active_letterbox     = active_letterbox_;
        res.active_camera_cue    = active_camera_cue_;
        res.active_subtitle_cue  = active_subtitle_cue_;
        res.active_subtitle_page = active_subtitle_page_;
        return res;
    }

    const bool fast_skip_enabled = (input.g_sys_flags & kCutDirFastTitleSkipBit) != 0u;
    bool trigger_skip = false;

    if (input.start_pressed || input.start_held) {
        if (!script_.skippable) {
            if (input.start_pressed) {
                skip_rejections_ += 1u;
            }
        } else {
            if (fast_skip_enabled && input.start_pressed) {
                trigger_skip = true;
            } else {
                start_hold_counter_ += 1u;
                const uint32_t req = (script_.skip_hold_frames > 0u) ? script_.skip_hold_frames : 1u;
                if (start_hold_counter_ >= req) {
                    trigger_skip = true;
                }
            }
        }
    } else {
        start_hold_counter_ = 0u;
    }

    if (trigger_skip) {
        // Jump cleanly to end state, applying final letterbox/camera state without firing skipped dialogue cues
        while (next_kf_index_ < script_.keyframes.size()) {
            const auto& kf = script_.keyframes[next_kf_index_++];
            if (kf.kind == CutDirCueKind::LetterboxChange) {
                active_letterbox_ = kf.letterbox_mode;
            }
        }
        current_frame_    = script_.duration_frames;
        playing_          = false;
        finished_         = true;
        skipped_          = true;
        active_letterbox_ = CutDirLetterboxMode::None;
    } else {
        // Fire all keyframes scheduled at current_frame_
        while (next_kf_index_ < script_.keyframes.size() &&
               script_.keyframes[next_kf_index_].trigger_frame <= current_frame_) {
            const auto& kf = script_.keyframes[next_kf_index_++];
            apply_keyframe(kf);
            res.fired_this_frame.push_back(kf);
            total_cues_fired_ += 1u;
        }

        current_frame_ += 1u;
        if (current_frame_ >= script_.duration_frames) {
            playing_          = false;
            finished_         = true;
            active_letterbox_ = CutDirLetterboxMode::None;
        }
    }

    res.current_frame        = current_frame_;
    res.playing              = playing_;
    res.finished             = finished_;
    res.skipped              = skipped_;
    res.active_letterbox     = active_letterbox_;
    res.active_camera_cue    = active_camera_cue_;
    res.active_subtitle_cue  = active_subtitle_cue_;
    res.active_subtitle_page = active_subtitle_page_;
    return res;
}

std::string_view VjDecompCutsceneDirector::letterbox_to_string(CutDirLetterboxMode mode) noexcept {
    switch (mode) {
        case CutDirLetterboxMode::None:           return "None";
        case CutDirLetterboxMode::Letterbox4x3:   return "Letterbox4x3";
        case CutDirLetterboxMode::Widescreen16x9: return "Widescreen16x9";
        default:                                  return "Unknown";
    }
}

void VjDecompCutsceneDirector::apply_keyframe(const CutDirKeyframe& kf) noexcept {
    switch (kf.kind) {
        case CutDirCueKind::CameraShot:
            active_camera_cue_ = kf.cue_id;
            break;
        case CutDirCueKind::SubtitleCtrl04:
            active_subtitle_cue_  = kf.cue_id;
            active_subtitle_page_ = kf.subtitle_page;
            break;
        case CutDirCueKind::LetterboxChange:
            active_letterbox_ = kf.letterbox_mode;
            break;
        case CutDirCueKind::AudioStinger:
        default:
            break;
    }
}

} // namespace vj::decompiled
