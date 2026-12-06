#include "vj_v11_h4m_av_pacer.hpp"

#include <algorithm>
#include <limits>

namespace vj {

VjV11H4mAvPacer::VjV11H4mAvPacer(const VjV11AvPacerConfig& cfg) noexcept : cfg_(cfg) {
    if (cfg_.video_usec_per_frame == 0u) {
        cfg_.video_usec_per_frame = 33367u;
    }
}

void VjV11H4mAvPacer::reset() noexcept {
    stats_ = VjV11AvPacerStats{};
    has_presented_ = false;
}

bool VjV11H4mAvPacer::try_claim_present_for_vi_field(uint64_t vi_field_index) noexcept {
    if (!can_present_for_vi_field(vi_field_index)) return false;
    record_present_for_vi_field(vi_field_index);
    return true;
}

bool VjV11H4mAvPacer::can_present_for_vi_field(uint64_t vi_field_index) noexcept {
    if (!has_presented_ || vi_field_index != last_presented_vi_field_) return true;
    ++stats_.duplicate_presents_blocked;
    return false;
}

void VjV11H4mAvPacer::record_present_for_vi_field(uint64_t vi_field_index) noexcept {
    has_presented_ = true;
    last_presented_vi_field_ = vi_field_index;
    ++stats_.presents_granted;
}

VjV11AvPacerDecision VjV11H4mAvPacer::evaluate_tick(
    uint64_t vi_field_index,
    uint64_t video_pts_usec,
    uint64_t audio_clock_usec) noexcept {
    VjV11AvPacerDecision d{};
    constexpr auto kMaxDrift = static_cast<uint64_t>((std::numeric_limits<int64_t>::max)());
    const bool audio_ahead = audio_clock_usec >= video_pts_usec;
    const uint64_t gap = audio_ahead ? audio_clock_usec - video_pts_usec : video_pts_usec - audio_clock_usec;
    const int64_t magnitude = static_cast<int64_t>((std::min)(gap, kMaxDrift));
    const int64_t drift = audio_ahead ? magnitude : (gap > kMaxDrift ? (std::numeric_limits<int64_t>::min)() : -magnitude);
    d.av_drift_usec = drift;

    if (drift < cfg_.repeat_threshold_usec) {
        // Video is ahead of audio clock -> hold/repeat last frame
        d.action = VjV11AvAction::RepeatLastFrame;
        d.present_permitted = try_claim_present_for_vi_field(vi_field_index);
        ++stats_.frames_repeated;
        return d;
    }

    if (drift > cfg_.drop_threshold_usec) {
        // Video lags audio clock -> drop bounded number of frames to resync smoothly
        const uint64_t behind_frames = static_cast<uint64_t>(drift) / static_cast<uint64_t>(cfg_.video_usec_per_frame);
        const uint32_t drops = static_cast<uint32_t>(
            std::min<uint64_t>(static_cast<uint64_t>(cfg_.max_drop_per_tick), std::max<uint64_t>(1ull, behind_frames)));
        d.action = VjV11AvAction::DropAndCatchUp;
        d.frames_to_drop = drops;
        d.present_permitted = try_claim_present_for_vi_field(vi_field_index);
        stats_.frames_dropped += drops;
        ++stats_.frames_decoded;
        return d;
    }

    d.action = VjV11AvAction::DecodeAndPresent;
    d.present_permitted = try_claim_present_for_vi_field(vi_field_index);
    ++stats_.frames_decoded;
    return d;
}

} // namespace vj
