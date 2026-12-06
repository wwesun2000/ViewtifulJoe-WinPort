#pragma once

// ============================================================================
// Viewtiful Joe WinPort — VFX Time-Dilation Skeletal Animation State Blender
// & Mach Speed Afterimage Pose Ring
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct AnimBlend* identifiers to coexist cleanly with
// vj_decomp_vfx_combat_sim.hpp and vj_decomp_math_mtx.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vj::decompiled {

enum class AnimBlendVfxScale : uint8_t {
    Normal    = 0u, // 1.00x
    Slow      = 1u, // 0.35x
    MachSpeed = 2u  // 2.00x
};

struct AnimBlendClip {
    uint32_t clip_id         = 0u;
    float    duration_frames = 30.0f;
    float    hit_start_frame = 0.0f;
    float    hit_end_frame   = 0.0f; // 0 = no attack hit window
    bool     looping         = false;
};

struct AnimBlendPoseSnapshot {
    uint32_t clip_id         = 0u;
    float    clip_frame      = 0.0f;
    float    root_x          = 0.0f;
    float    root_y          = 0.0f;
    float    alpha           = 1.0f;
    uint64_t captured_tick   = 0ull;
};

struct AnimBlendStepResult {
    uint32_t active_clip_id     = 0u;
    uint32_t prev_clip_id       = 0u;
    float    current_frame      = 0.0f;
    float    blend_weight       = 1.0f; // [0.0 .. 1.0] weight of active clip
    float    effective_dt       = 1.0f;
    bool     in_hit_window      = false;
    bool     hit_window_entered = false;
    bool     clip_completed     = false;
    bool     afterimage_pushed  = false;
};

class VjDecompAnimStateBlender {
public:
    static constexpr size_t kAfterimageRingCapacity = 8u;
    static constexpr float  kSlowTimeScale          = 0.35f;
    static constexpr float  kNormalTimeScale        = 1.00f;
    static constexpr float  kMachTimeScale          = 2.00f;

    VjDecompAnimStateBlender() noexcept = default;

    void reset() noexcept;

    // Starts a new animation clip with optional crossfade duration in frames.
    void play_clip(const AnimBlendClip& clip, float crossfade_frames = 0.0f) noexcept;

    // Steps the fractional timeline by VFX time dilation and updates crossfade + afterimages.
    [[nodiscard]] AnimBlendStepResult step_frame(
        AnimBlendVfxScale vfx_scale,
        float root_x = 0.0f,
        float root_y = 0.0f
    ) noexcept;

    [[nodiscard]] static float scale_to_factor(AnimBlendVfxScale vfx_scale) noexcept;

    [[nodiscard]] const AnimBlendClip& active_clip() const noexcept { return active_clip_; }
    [[nodiscard]] float current_frame() const noexcept { return current_frame_; }
    [[nodiscard]] float blend_weight() const noexcept { return blend_weight_; }
    [[nodiscard]] size_t afterimage_count() const noexcept { return afterimage_count_; }
    [[nodiscard]] std::vector<AnimBlendPoseSnapshot> afterimage_snapshots() const;
    [[nodiscard]] uint64_t total_afterimages_recorded() const noexcept { return total_afterimages_; }

private:
    void push_afterimage(float root_x, float root_y) noexcept;

    AnimBlendClip                                          active_clip_{};
    AnimBlendClip                                          prev_clip_{};
    float                                                  current_frame_         = 0.0f;
    float                                                  blend_weight_          = 1.0f;
    float                                                  crossfade_duration_    = 0.0f;
    float                                                  crossfade_elapsed_     = 0.0f;
    bool                                                   was_in_hit_window_     = false;
    uint64_t                                               tick_counter_          = 0ull;
    std::array<AnimBlendPoseSnapshot, kAfterimageRingCapacity> afterimage_ring_{};
    size_t                                                 afterimage_head_       = 0u;
    size_t                                                 afterimage_count_      = 0u;
    uint64_t                                               total_afterimages_     = 0ull;
};

} // namespace vj::decompiled
