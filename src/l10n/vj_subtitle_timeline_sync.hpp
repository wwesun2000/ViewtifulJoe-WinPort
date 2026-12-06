#pragma once

// ============================================================================
// Viewtiful Joe WinPort — FMV & Stage Intro Cutscene Frame-Timed Subtitle
// Track Sequencer (Trilingual zh_CN / en_US / ja_JP, 4:3 FMV Pillarbox Bounds,
// Pause/Seek Deterministic Lookup, and START-Button Skip Clearance)
// Standalone C++20, zero <windows.h> dependency, zero symbol collisions.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::l10n {

enum class SubTimelineLocale : uint8_t {
    ZhCn = 0u,
    EnUs = 1u,
    JaJp = 2u
};

enum class SubTimelineTrackKind : uint8_t {
    FmvH4m             = 0u,
    StageIntroCutscene = 1u
};

struct SubTimelineCue {
    uint32_t    cue_id      = 0u;
    uint64_t    start_frame = 0ull;
    uint64_t    end_frame   = 0ull; // Half-open interval [start_frame, end_frame)
    uint8_t     priority    = 0u;   // Higher priority renders first / bottom-most
    std::string speaker_utf8{};
    std::string text_zh_cn{};
    std::string text_en_us{};
    std::string text_ja_jp{};
    bool        skippable   = true;
};

struct SubTimelineRect {
    float x                = 0.0f;
    float y                = 0.0f;
    float width            = 640.0f;
    float height           = 480.0f;
    bool  pillarbox_active = false;

    [[nodiscard]] constexpr float right() const noexcept { return x + width; }
    [[nodiscard]] constexpr float bottom() const noexcept { return y + height; }
};

struct SubTimelineActiveCue {
    uint32_t        cue_id        = 0u;
    uint64_t        start_frame   = 0ull;
    uint64_t        end_frame     = 0ull;
    uint8_t         priority      = 0u;
    std::string     speaker_utf8{};
    std::string     resolved_text{};
    SubTimelineRect subtitle_rect{};
    float           progress_01   = 0.0f;
};

struct SubTimelineSnapshot {
    uint64_t                          current_frame = 0ull;
    bool                              active        = false;
    bool                              paused        = false;
    bool                              skipped       = false;
    SubTimelineTrackKind              track_kind    = SubTimelineTrackKind::FmvH4m;
    SubTimelineLocale                 locale        = SubTimelineLocale::ZhCn;
    SubTimelineRect                   viewport_rect{};
    std::vector<SubTimelineActiveCue> active_cues{};
};

class VjSubtitleTimelineSync {
public:
    VjSubtitleTimelineSync() = default;

    // Resets track state and removes all cues.
    void clear_track() noexcept;

    // Starts a new FMV or stage-intro cutscene subtitle sequence.
    void begin_sequence(SubTimelineTrackKind kind,
                        uint32_t output_width,
                        uint32_t output_height) noexcept;

    // Updates output surface dimensions (e.g. window resize between 4:3, 16:9, 21:9).
    void set_output_dimensions(uint32_t output_width, uint32_t output_height) noexcept;

    // Sets active subtitle locale (zh_CN / en_US / ja_JP).
    void set_locale(SubTimelineLocale locale) noexcept { locale_ = locale; }
    [[nodiscard]] SubTimelineLocale locale() const noexcept { return locale_; }

    // Adds a trilingual subtitle cue [start_frame, end_frame). Returns false if invalid.
    bool add_cue(const SubTimelineCue& cue);

    // Playback state controls synchronized to H4M / cutscene frame counters.
    void pause() noexcept { paused_ = true; }
    void resume() noexcept { paused_ = false; }
    void seek_frame(uint64_t frame) noexcept;
    void advance_to_frame(uint64_t frame) noexcept;

    // Handles player START button press: clears active subtitles immediately.
    void trigger_start_skip() noexcept;

    // Computes strict 4:3 centered pillarbox viewport (when lock_43 is true)
    // or full output surface (when false).
    [[nodiscard]] static SubTimelineRect compute_viewport_rect(uint32_t output_width,
                                                               uint32_t output_height,
                                                               bool lock_43) noexcept;

    // Pure deterministic lookup of active cues at an arbitrary frame index.
    [[nodiscard]] SubTimelineSnapshot query_at_frame(uint64_t frame) const;

    // Snapshot for the current internal playback state.
    [[nodiscard]] SubTimelineSnapshot current_snapshot() const;

    [[nodiscard]] std::size_t cue_count() const noexcept { return cues_.size(); }
    [[nodiscard]] uint64_t current_frame() const noexcept { return current_frame_; }
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }
    [[nodiscard]] bool is_skipped() const noexcept { return skipped_; }

private:
    [[nodiscard]] const std::string& pick_locale_text(const SubTimelineCue& cue) const noexcept;
    void sort_cues();

    std::vector<SubTimelineCue> cues_{};
    SubTimelineTrackKind        track_kind_    = SubTimelineTrackKind::FmvH4m;
    SubTimelineLocale           locale_        = SubTimelineLocale::ZhCn;
    uint32_t                    output_width_  = 1280u;
    uint32_t                    output_height_ = 720u;
    uint64_t                    current_frame_ = 0ull;
    bool                        active_        = false;
    bool                        paused_        = false;
    bool                        skipped_       = false;
};

} // namespace vj::l10n
