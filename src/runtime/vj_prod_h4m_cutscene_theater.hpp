#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production HVQM4 FMV Theater + In-Engine Cutscene
// Director + Strict 4:3 Pillarbox Mask + Audio-Master Clock + Trilingual Subtitles
// Standalone C++20, zero <windows.h>, MSVC /W4 clean.
// ============================================================================

#include "decompiled/vj_decomp_cutscene_director.hpp"
#include "l10n/vj_subtitle_timeline_sync.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

enum class ProdTheaterMode : uint8_t {
    Idle              = 0u,
    PreRenderedH4mFmv = 1u,
    InEngineCutscene  = 2u
};

enum class ProdTheaterMaskStyle : uint8_t {
    SolidBlack      = 0u,
    CinemaFilmStrip = 1u
};

enum class ProdTheaterSyncAction : uint8_t {
    Hold        = 0u,
    Present     = 1u,
    DropCatchup = 2u
};

struct ProdTheaterMaskRect {
    uint32_t output_w         = 1920u;
    uint32_t output_h         = 1080u;
    uint32_t content_x        = 240u;
    uint32_t content_y        = 0u;
    uint32_t content_w        = 1440u;
    uint32_t content_h        = 1080u;
    uint32_t left_bar_w       = 240u;
    uint32_t right_bar_x      = 1680u;
    uint32_t right_bar_w      = 240u;
    bool     pillarbox_active = true;
};

struct ProdTheaterFmvConfig {
    uint32_t                     video_width        = 640u;
    uint32_t                     video_height       = 480u;
    uint32_t                     total_video_frames = 300u;
    double                       fps                = 29.97;
    uint32_t                     audio_rate_hz      = 32000u;
    uint32_t                     output_width       = 1920u;
    uint32_t                     output_height      = 1080u;
    ProdTheaterMaskStyle         mask_style         = ProdTheaterMaskStyle::CinemaFilmStrip;
    vj::l10n::SubTimelineLocale  subtitle_locale    = vj::l10n::SubTimelineLocale::ZhCn;
    bool                         enforce_43_mask    = true;
    bool                         skippable          = true;
    uint32_t                     skip_hold_frames   = 2u;
};

struct ProdTheaterStepReport {
    ProdTheaterMode                           mode                 = ProdTheaterMode::Idle;
    bool                                      active               = false;
    bool                                      paused               = false;
    bool                                      skipped              = false;
    bool                                      finished             = false;
    uint64_t                                  current_frame        = 0ull;
    ProdTheaterSyncAction                     sync_action          = ProdTheaterSyncAction::Hold;
    double                                    audio_pts_ms         = 0.0;
    double                                    video_pts_ms         = 0.0;
    double                                    drift_ms             = 0.0;
    bool                                      drift_clamped        = false;
    ProdTheaterMaskRect                       mask_rect{};
    vj::decompiled::CutDirLetterboxMode       active_letterbox     = vj::decompiled::CutDirLetterboxMode::Letterbox4x3;
    uint32_t                                  active_camera_cue    = 0u;
    uint32_t                                  active_subtitle_cue  = 0u;
    uint32_t                                  active_subtitle_page = 0u;
    std::vector<vj::decompiled::CutDirKeyframe> fired_keyframes{};
    vj::l10n::SubTimelineSnapshot             subtitles{};
};

class VjProdH4mCutsceneTheater {
public:
    static constexpr double kMaxAvDriftMs = 80.0;

    VjProdH4mCutsceneTheater() = default;

    void reset() noexcept;

    // ---- Session Start: Pre-rendered HVQM4 FMV or In-Engine Cutscene ----
    bool begin_fmv(const ProdTheaterFmvConfig& cfg);
    bool begin_in_engine_cutscene(
        const vj::decompiled::CutDirScript& script,
        uint32_t output_width,
        uint32_t output_height,
        vj::l10n::SubTimelineLocale locale = vj::l10n::SubTimelineLocale::ZhCn
    );

    // ---- Dynamic Resize (4:3 / 16:9 / 21:9), Locale & Subtitles ----
    void set_output_dimensions(uint32_t output_width, uint32_t output_height) noexcept;
    void set_subtitle_locale(vj::l10n::SubTimelineLocale locale) noexcept;
    bool add_subtitle_cue(const vj::l10n::SubTimelineCue& cue);

    // ---- Pause, Resume, Seek & Start-Button Skip ----
    void pause() noexcept;
    void resume() noexcept;
    bool seek_to_frame(uint64_t target_frame) noexcept;
    void trigger_start_skip_immediate() noexcept;

    // ---- Audio-Master Clock Feeder (FMV mode) ----
    void advance_audio_master_samples(uint32_t stereo_frames, uint32_t sample_rate_hz = 0u) noexcept;

    // ---- Frame Step ----
    ProdTheaterStepReport step_fmv_frame(bool start_held = false);
    ProdTheaterStepReport step_cutscene_frame(const vj::decompiled::CutDirInput& input);

    // ---- Strict 4:3 Centered Pillarbox Geometry & RGBA8 Compositor ----
    [[nodiscard]] static ProdTheaterMaskRect compute_43_pillarbox_rect(
        uint32_t output_w,
        uint32_t output_h,
        bool enforce_43 = true
    ) noexcept;

    [[nodiscard]] ProdTheaterMaskRect composite_43_masked_rgba8(
        std::span<const uint8_t> src_rgba8,
        uint32_t src_w,
        uint32_t src_h,
        std::vector<uint8_t>& out_rgba8
    ) const;

    [[nodiscard]] ProdTheaterMode mode() const noexcept { return mode_; }
    [[nodiscard]] bool is_active() const noexcept { return active_; }
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }
    [[nodiscard]] bool was_skipped() const noexcept { return skipped_; }
    [[nodiscard]] bool is_finished() const noexcept { return finished_; }
    [[nodiscard]] uint64_t current_frame() const noexcept { return current_frame_; }
    [[nodiscard]] double audio_pts_ms() const noexcept { return audio_pts_ms_; }
    [[nodiscard]] uint64_t drift_clamp_count() const noexcept { return drift_clamp_count_; }
    [[nodiscard]] uint32_t total_keyframes_fired() const noexcept { return total_keyframes_fired_; }
    [[nodiscard]] size_t subtitle_cue_count() const noexcept { return subtitle_cues_.size(); }

private:
    vj::l10n::SubTimelineSnapshot build_subtitle_snapshot(uint64_t frame) const;
    const std::string& pick_locale_text(const vj::l10n::SubTimelineCue& cue) const noexcept;
    void apply_cutscene_keyframe(const vj::decompiled::CutDirKeyframe& kf) noexcept;

    ProdTheaterMode                        mode_                  = ProdTheaterMode::Idle;
    ProdTheaterFmvConfig                   fmv_cfg_{};
    vj::decompiled::CutDirScript           cutscene_script_{};
    uint32_t                               output_width_          = 1920u;
    uint32_t                               output_height_         = 1080u;
    vj::l10n::SubTimelineLocale            locale_                = vj::l10n::SubTimelineLocale::ZhCn;

    bool                                   active_                = false;
    bool                                   paused_                = false;
    bool                                   skipped_               = false;
    bool                                   finished_              = false;

    uint64_t                               current_frame_         = 0ull;
    double                                 audio_pts_ms_          = 0.0;
    double                                 video_pts_ms_          = 0.0;
    uint64_t                               drift_clamp_count_     = 0ull;

    uint32_t                               start_hold_frames_     = 0u;
    size_t                                 next_kf_idx_           = 0u;
    vj::decompiled::CutDirLetterboxMode    active_letterbox_      = vj::decompiled::CutDirLetterboxMode::Letterbox4x3;
    uint32_t                               active_camera_cue_     = 0u;
    uint32_t                               active_subtitle_cue_   = 0u;
    uint32_t                               active_subtitle_page_  = 0u;
    uint32_t                               total_keyframes_fired_ = 0u;

    std::vector<vj::l10n::SubTimelineCue>  subtitle_cues_{};
};

} // namespace vj::runtime
