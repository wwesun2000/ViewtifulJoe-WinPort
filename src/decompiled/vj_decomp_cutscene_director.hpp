#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Storyboard Cutscene Timeline, Letterbox 4:3 Mask
// & START Skip Router
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct CutDir* identifiers to coexist cleanly with
// vj_decomp_abi_types.hpp and vj_decomp_title_fsm.hpp.
// ============================================================================

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::decompiled {

inline constexpr uint32_t kCutDirFastTitleSkipBit = 0x00000002u;

enum class CutDirLetterboxMode : uint8_t {
    None            = 0u,
    Letterbox4x3    = 1u,
    Widescreen16x9  = 2u
};

enum class CutDirCueKind : uint8_t {
    CameraShot      = 0u,
    SubtitleCtrl04  = 1u,
    LetterboxChange = 2u,
    AudioStinger    = 3u
};

struct CutDirKeyframe {
    uint32_t            trigger_frame  = 0u;
    CutDirCueKind       kind           = CutDirCueKind::CameraShot;
    uint32_t            cue_id         = 0u;
    uint32_t            subtitle_page  = 0u; // <04> page index
    CutDirLetterboxMode letterbox_mode = CutDirLetterboxMode::Letterbox4x3;
    std::string         tag;
};

struct CutDirScript {
    uint32_t                    cutscene_id      = 0u;
    uint32_t                    duration_frames  = 60u;
    bool                        skippable        = true;
    uint32_t                    skip_hold_frames = 3u;
    CutDirLetterboxMode         initial_mask     = CutDirLetterboxMode::Letterbox4x3;
    std::vector<CutDirKeyframe> keyframes;
};

struct CutDirInput {
    bool     start_held          = false;
    bool     start_pressed       = false;
    uint32_t g_sys_flags         = 0u; // Checks kCutDirFastTitleSkipBit
};

struct CutDirStepResult {
    uint32_t                    current_frame        = 0u;
    bool                        playing              = false;
    bool                        finished             = false;
    bool                        skipped              = false;
    CutDirLetterboxMode         active_letterbox     = CutDirLetterboxMode::None;
    uint32_t                    active_camera_cue    = 0u;
    uint32_t                    active_subtitle_cue  = 0u;
    uint32_t                    active_subtitle_page = 0u;
    std::vector<CutDirKeyframe> fired_this_frame;
};

class VjDecompCutsceneDirector {
public:
    VjDecompCutsceneDirector() = default;

    void reset() noexcept;
    bool start_cutscene(const CutDirScript& script);

    [[nodiscard]] CutDirStepResult step_frame(const CutDirInput& input);

    [[nodiscard]] bool is_playing() const noexcept { return playing_; }
    [[nodiscard]] bool is_finished() const noexcept { return finished_; }
    [[nodiscard]] bool was_skipped() const noexcept { return skipped_; }
    [[nodiscard]] uint32_t current_frame() const noexcept { return current_frame_; }
    [[nodiscard]] uint32_t skip_rejections() const noexcept { return skip_rejections_; }
    [[nodiscard]] CutDirLetterboxMode active_letterbox() const noexcept { return active_letterbox_; }
    [[nodiscard]] uint32_t total_cues_fired() const noexcept { return total_cues_fired_; }
    [[nodiscard]] static std::string_view letterbox_to_string(CutDirLetterboxMode mode) noexcept;

private:
    void apply_keyframe(const CutDirKeyframe& kf) noexcept;

    CutDirScript        script_{};
    bool                playing_              = false;
    bool                finished_             = false;
    bool                skipped_              = false;
    uint32_t            current_frame_        = 0u;
    uint32_t            start_hold_counter_   = 0u;
    uint32_t            skip_rejections_      = 0u;
    size_t              next_kf_index_        = 0u;
    CutDirLetterboxMode active_letterbox_     = CutDirLetterboxMode::None;
    uint32_t            active_camera_cue_    = 0u;
    uint32_t            active_subtitle_cue_  = 0u;
    uint32_t            active_subtitle_page_ = 0u;
    uint32_t            total_cues_fired_     = 0u;
};

} // namespace vj::decompiled
