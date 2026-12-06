#include "vj_subtitle_timeline_sync.hpp"

#include <algorithm>
#include <cmath>

namespace vj::l10n {

void VjSubtitleTimelineSync::clear_track() noexcept {
    cues_.clear();
    current_frame_ = 0ull;
    active_ = false;
    paused_ = false;
    skipped_ = false;
}

void VjSubtitleTimelineSync::begin_sequence(SubTimelineTrackKind kind,
                                            uint32_t output_width,
                                            uint32_t output_height) noexcept {
    track_kind_ = kind;
    output_width_ = (output_width == 0u) ? 640u : output_width;
    output_height_ = (output_height == 0u) ? 480u : output_height;
    current_frame_ = 0ull;
    active_ = true;
    paused_ = false;
    skipped_ = false;
}

void VjSubtitleTimelineSync::set_output_dimensions(uint32_t output_width,
                                                   uint32_t output_height) noexcept {
    if (output_width > 0u) {
        output_width_ = output_width;
    }
    if (output_height > 0u) {
        output_height_ = output_height;
    }
}

bool VjSubtitleTimelineSync::add_cue(const SubTimelineCue& cue) {
    if (cue.start_frame >= cue.end_frame) {
        return false;
    }
    if (cue.text_zh_cn.empty() && cue.text_en_us.empty() && cue.text_ja_jp.empty()) {
        return false;
    }
    cues_.push_back(cue);
    sort_cues();
    return true;
}

void VjSubtitleTimelineSync::sort_cues() {
    std::stable_sort(cues_.begin(), cues_.end(),
                     [](const SubTimelineCue& a, const SubTimelineCue& b) {
                         if (a.start_frame != b.start_frame) {
                             return a.start_frame < b.start_frame;
                         }
                         if (a.priority != b.priority) {
                             return a.priority > b.priority;
                         }
                         return a.cue_id < b.cue_id;
                     });
}

void VjSubtitleTimelineSync::seek_frame(uint64_t frame) noexcept {
    current_frame_ = frame;
    if (skipped_) {
        skipped_ = false;
        active_ = true;
    }
}

void VjSubtitleTimelineSync::advance_to_frame(uint64_t frame) noexcept {
    if (!active_ || paused_ || skipped_) {
        return;
    }
    current_frame_ = frame;
}

void VjSubtitleTimelineSync::trigger_start_skip() noexcept {
    skipped_ = true;
    active_ = false;
    paused_ = false;
}

SubTimelineRect VjSubtitleTimelineSync::compute_viewport_rect(uint32_t output_width,
                                                              uint32_t output_height,
                                                              bool lock_43) noexcept {
    const float ow = static_cast<float>((output_width == 0u) ? 640u : output_width);
    const float oh = static_cast<float>((output_height == 0u) ? 480u : output_height);

    SubTimelineRect vp{};
    if (!lock_43) {
        vp.x = 0.0f;
        vp.y = 0.0f;
        vp.width = ow;
        vp.height = oh;
        vp.pillarbox_active = false;
        return vp;
    }

    // Strict 4:3 centered viewport inside wider (16:9 / 21:9) or taller surfaces
    const float target_aspect = 4.0f / 3.0f;
    const float out_aspect = ow / oh;
    if (out_aspect > target_aspect + 0.005f) {
        const float w43 = std::floor(oh * target_aspect);
        vp.width = w43;
        vp.height = oh;
        vp.x = std::floor((ow - w43) * 0.5f);
        vp.y = 0.0f;
        vp.pillarbox_active = true;
    } else if (out_aspect < target_aspect - 0.005f) {
        const float h43 = std::floor(ow / target_aspect);
        vp.width = ow;
        vp.height = h43;
        vp.x = 0.0f;
        vp.y = std::floor((oh - h43) * 0.5f);
        vp.pillarbox_active = false;
    } else {
        vp.x = 0.0f;
        vp.y = 0.0f;
        vp.width = ow;
        vp.height = oh;
        vp.pillarbox_active = false;
    }
    return vp;
}

const std::string& VjSubtitleTimelineSync::pick_locale_text(const SubTimelineCue& cue) const noexcept {
    switch (locale_) {
        case SubTimelineLocale::ZhCn:
            if (!cue.text_zh_cn.empty()) return cue.text_zh_cn;
            if (!cue.text_en_us.empty()) return cue.text_en_us;
            return cue.text_ja_jp;
        case SubTimelineLocale::EnUs:
            if (!cue.text_en_us.empty()) return cue.text_en_us;
            if (!cue.text_zh_cn.empty()) return cue.text_zh_cn;
            return cue.text_ja_jp;
        case SubTimelineLocale::JaJp:
            if (!cue.text_ja_jp.empty()) return cue.text_ja_jp;
            if (!cue.text_en_us.empty()) return cue.text_en_us;
            return cue.text_zh_cn;
    }
    return cue.text_en_us;
}

SubTimelineSnapshot VjSubtitleTimelineSync::query_at_frame(uint64_t frame) const {
    SubTimelineSnapshot snap{};
    snap.current_frame = frame;
    snap.active = active_;
    snap.paused = paused_;
    snap.skipped = skipped_;
    snap.track_kind = track_kind_;
    snap.locale = locale_;

    const bool lock_43 = (track_kind_ == SubTimelineTrackKind::FmvH4m);
    snap.viewport_rect = compute_viewport_rect(output_width_, output_height_, lock_43);

    if (skipped_) {
        return snap;
    }

    // Collect all cues covering [start_frame, end_frame)
    std::vector<const SubTimelineCue*> matched;
    for (const auto& cue : cues_) {
        if (frame >= cue.start_frame && frame < cue.end_frame) {
            matched.push_back(&cue);
        }
    }

    // Deterministic ordering for overlapping cues:
    // priority descending -> start_frame ascending -> cue_id ascending
    std::stable_sort(matched.begin(), matched.end(),
                     [](const SubTimelineCue* a, const SubTimelineCue* b) {
                         if (a->priority != b->priority) {
                             return a->priority > b->priority;
                         }
                         if (a->start_frame != b->start_frame) {
                             return a->start_frame < b->start_frame;
                         }
                         return a->cue_id < b->cue_id;
                     });

    // Stack overlapping subtitle rects cleanly from the bottom of the 4:3 safe area upward
    const float margin_x = std::max<float>(16.0f, snap.viewport_rect.width * 0.06f);
    const float margin_bottom = std::max<float>(18.0f, snap.viewport_rect.height * 0.06f);
    const float band_h = std::max<float>(28.0f, snap.viewport_rect.height * 0.10f);
    const float band_gap = 6.0f;
    const float band_w = std::max<float>(64.0f, snap.viewport_rect.width - 2.0f * margin_x);

    snap.active_cues.reserve(matched.size());
    for (std::size_t idx = 0u; idx < matched.size(); ++idx) {
        const SubTimelineCue* c = matched[idx];
        SubTimelineActiveCue ac{};
        ac.cue_id = c->cue_id;
        ac.start_frame = c->start_frame;
        ac.end_frame = c->end_frame;
        ac.priority = c->priority;
        ac.speaker_utf8 = c->speaker_utf8;
        ac.resolved_text = pick_locale_text(*c);

        const uint64_t span = c->end_frame - c->start_frame;
        ac.progress_01 = (span > 0ull)
            ? std::clamp<float>(static_cast<float>(frame - c->start_frame) / static_cast<float>(span),
                                0.0f, 1.0f)
            : 0.0f;

        const float y_bottom = snap.viewport_rect.bottom() - margin_bottom -
                               static_cast<float>(idx) * (band_h + band_gap);
        const float clamped_y = std::max<float>(snap.viewport_rect.y + 8.0f, y_bottom - band_h);
        ac.subtitle_rect.x = snap.viewport_rect.x + margin_x;
        ac.subtitle_rect.y = clamped_y;
        ac.subtitle_rect.width = band_w;
        ac.subtitle_rect.height = band_h;
        ac.subtitle_rect.pillarbox_active = snap.viewport_rect.pillarbox_active;

        snap.active_cues.push_back(std::move(ac));
    }

    return snap;
}

SubTimelineSnapshot VjSubtitleTimelineSync::current_snapshot() const {
    return query_at_frame(current_frame_);
}

} // namespace vj::l10n
