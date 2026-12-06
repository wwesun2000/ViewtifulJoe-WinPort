#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Heavy Presentation Director
// Synchronizes 3D widescreen camera shakes/zooms, storyboard cutscenes,
// VFX time-dilated skeletal animation blending, comic particle bursts,
// and gameplay audio trigger routing.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

#include "vj_decomp_anim_state_blender.hpp"
#include "vj_decomp_camera_director.hpp"
#include "vj_decomp_cutscene_director.hpp"
#include "vj_decomp_effect_particles.hpp"
#include "vj_decomp_sound_trigger_router.hpp"

namespace vj::decompiled {

enum class CamCineVfxMode : uint8_t {
    Normal    = 0u,
    Slow      = 1u,
    MachSpeed = 2u,
    ZoomIn    = 3u
};

struct CamCineConfig {
    CameraDirectorConfig camera_config{};
    ArenaCameraBounds    arena_bounds{};
    size_t               particle_capacity        = kDefaultComicParticleCapacity;
    size_t               max_sound_cues_per_frame = VjDecompSoundTriggerRouter::kDefaultMaxCuesPerFrame;
    float                hd_scale_factor          = 1.0f;
    float                fixed_dt_seconds         = 1.0f / 60.0f;
};

struct CamCineImpactRequest {
    float           shake_amplitude      = 0.65f;
    uint32_t        hit_stop_frames      = 4u;
    ComicEffectKind effect_kind          = ComicEffectKind::ImpactStarburst;
    uint32_t        particle_burst_count = 4u;
    float           world_x              = 0.0f;
    float           world_y              = 2.0f;
    float           base_radius_px       = 28.0f;
    float           particle_lifetime    = 0.45f;
    uint32_t        particle_rgba        = kComicColorVfxGold;
    SndTrigCue      sound_cue            = SndTrigCue::ZoomStrike;
    float           sound_gain_scale     = 1.0f;
    bool            spawn_henshin_ring   = false;
};

struct CamCineFrameInput {
    CameraFrameInput camera_input{};
    CutDirInput      cutscene_input{};
    CamCineVfxMode   vfx_mode                          = CamCineVfxMode::Normal;
    float            anim_root_x                       = 0.0f;
    float            anim_root_y                       = 0.0f;
    bool             suppress_particles_in_letterbox   = false;
};

struct CamCineFrameOutput {
    uint64_t                          frame_index             = 0ull;
    CameraFrameOutput                 camera{};
    CutDirStepResult                  cutscene{};
    AnimBlendStepResult               animation{};
    std::vector<ProjectedParticleNdc> projected_particles{};
    std::vector<SndTrigCommand>       sound_commands{};
    CamCineVfxMode                    active_vfx_mode         = CamCineVfxMode::Normal;
    float                             effective_time_scale    = 1.0f;
    uint32_t                          active_particle_count   = 0u;
    bool                              cutscene_active         = false;
    bool                              hit_stop_frozen         = false;
    bool                              camera_bounds_valid     = true;
};

struct CamCineStats {
    uint64_t frames_stepped        = 0ull;
    uint64_t hit_stop_frames_total = 0ull;
    uint64_t synchronized_impacts  = 0ull;
    uint64_t cutscene_audio_cues   = 0ull;
    uint64_t afterimage_particles  = 0ull;
};

struct CamCineVirtualPoint {
    float x = kVirtualCanvasWidth * 0.5f;
    float y = kVirtualCanvasHeight * 0.5f;
};

[[nodiscard]] AnimBlendVfxScale cam_cine_to_anim_scale(CamCineVfxMode mode) noexcept;
[[nodiscard]] SndTrigVfxPitchMode cam_cine_to_sound_mode(CamCineVfxMode mode) noexcept;
[[nodiscard]] CamCineVirtualPoint project_world_to_virtual_canvas(
    float world_x,
    float world_y,
    const CameraFrameOutput& camera_state
) noexcept;

class VjDecompCameraCinematicsMgr {
public:
    VjDecompCameraCinematicsMgr();
    explicit VjDecompCameraCinematicsMgr(const CamCineConfig& config);

    void reset(float initial_x = 0.0f, float initial_y = 2.0f) noexcept;

    void set_aspect_preset(CameraAspectPreset preset) noexcept;
    void set_arena_bounds(const ArenaCameraBounds& bounds) noexcept;
    void set_hd_scale_factor(float hd_scale_factor) noexcept;
    void set_sound_cue_cooldown(SndTrigCue cue, uint32_t cooldown_frames) noexcept;

    [[nodiscard]] bool start_cutscene(const CutDirScript& script);
    void play_anim_clip(const AnimBlendClip& clip, float crossfade_frames = 0.0f) noexcept;

    // Triggers a synchronized hit-stop camera shake, particle burst, and audio cue.
    // Returns the number of particles spawned for this impact.
    [[nodiscard]] uint32_t trigger_synchronized_impact(const CamCineImpactRequest& request);

    // Advances all five presentation subsystems in lockstep for one 60Hz frame.
    [[nodiscard]] CamCineFrameOutput step_frame(const CamCineFrameInput& input);

    [[nodiscard]] const CameraDirectorModel& camera_director() const noexcept { return camera_; }
    [[nodiscard]] const VjDecompCutsceneDirector& cutscene_director() const noexcept { return cutscene_; }
    [[nodiscard]] const VjDecompAnimStateBlender& anim_blender() const noexcept { return anim_blender_; }
    [[nodiscard]] const ComicParticlePool& particle_pool() const noexcept { return particles_; }
    [[nodiscard]] const VjDecompSoundTriggerRouter& sound_router() const noexcept { return sound_router_; }
    [[nodiscard]] const CamCineStats& stats() const noexcept { return stats_; }
    [[nodiscard]] const CameraFrameOutput& last_camera_output() const noexcept { return last_camera_output_; }
    [[nodiscard]] float hd_scale_factor() const noexcept { return hd_scale_factor_; }
    [[nodiscard]] uint64_t frame_count() const noexcept { return frame_count_; }

private:
    static SndTrigCue resolve_cutscene_stinger_cue(uint32_t cue_id) noexcept;
    bool verify_camera_bounds(const CameraFrameOutput& cam) const noexcept;

    CamCineConfig              config_{};
    CameraDirectorModel        camera_{};
    VjDecompCutsceneDirector   cutscene_{};
    VjDecompAnimStateBlender   anim_blender_{};
    ComicParticlePool          particles_{};
    VjDecompSoundTriggerRouter sound_router_{};
    CameraFrameOutput          last_camera_output_{};
    CamCineVfxMode             prev_vfx_mode_    = CamCineVfxMode::Normal;
    float                      hd_scale_factor_  = 1.0f;
    uint64_t                   frame_count_      = 0ull;
    CamCineStats               stats_{};
};

} // namespace vj::decompiled
