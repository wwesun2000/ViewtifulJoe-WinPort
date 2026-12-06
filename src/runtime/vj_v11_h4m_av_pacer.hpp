#pragma once

#include <cstdint>

namespace vj {

// Audio-Clock-Driven H4M Opening Movie Frame Pacer & Single-Present Deduplication Guard (VjV11).
// Header-clean (zero Win32 includes); zero timers/animations (DEC-004).

enum class VjV11AvAction : uint8_t {
    RepeatLastFrame = 0u,
    DecodeAndPresent = 1u,
    DropAndCatchUp = 2u
};

struct VjV11AvPacerConfig {
    uint32_t video_usec_per_frame = 33367u;  // ~29.97 fps
    int64_t repeat_threshold_usec = -16000;  // video ahead of audio by >16ms -> hold/repeat
    int64_t drop_threshold_usec = 50000;     // video behind audio by >50ms -> drop 1 frame
    uint32_t max_drop_per_tick = 2u;
};

struct VjV11AvPacerDecision {
    VjV11AvAction action = VjV11AvAction::RepeatLastFrame;
    uint32_t frames_to_drop = 0u;
    bool present_permitted = false;
    int64_t av_drift_usec = 0;
};

struct VjV11AvPacerStats {
    uint64_t presents_granted = 0ull;
    uint64_t duplicate_presents_blocked = 0ull;
    uint64_t frames_decoded = 0ull;
    uint64_t frames_repeated = 0ull;
    uint64_t frames_dropped = 0ull;
};

class VjV11H4mAvPacer {
public:
    explicit VjV11H4mAvPacer(const VjV11AvPacerConfig& cfg = VjV11AvPacerConfig{}) noexcept;

    void reset() noexcept;

    // Single-Present deduplication guard shared by H4M movie playback and GXCopyDisp.
    [[nodiscard]] bool try_claim_present_for_vi_field(uint64_t vi_field_index) noexcept;

    [[nodiscard]] bool can_present_for_vi_field(uint64_t vi_field_index) noexcept;
    void record_present_for_vi_field(uint64_t vi_field_index) noexcept;

    // Computes audio-clock-driven decode/drop/repeat decision for the current VI field.
    [[nodiscard]] VjV11AvPacerDecision evaluate_tick(
        uint64_t vi_field_index,
        uint64_t video_pts_usec,
        uint64_t audio_clock_usec) noexcept;

    [[nodiscard]] const VjV11AvPacerStats& stats() const noexcept { return stats_; }

private:
    VjV11AvPacerConfig cfg_{};
    VjV11AvPacerStats stats_{};
    uint64_t last_presented_vi_field_ = 0u;
    bool has_presented_ = false;
};

} // namespace vj
