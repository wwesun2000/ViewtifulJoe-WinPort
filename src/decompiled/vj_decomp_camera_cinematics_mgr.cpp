#include "vj_decomp_camera_cinematics_mgr.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kBoundsTolerance = 0.05f;

} // namespace

AnimBlendVfxScale cam_cine_to_anim_scale(CamCineVfxMode mode) noexcept {
    switch (mode) {
        case CamCineVfxMode::Slow:
            return AnimBlendVfxScale::Slow;
        case CamCineVfxMode::MachSpeed:
            return AnimBlendVfxScale::MachSpeed;
        case CamCineVfxMode::Normal:
        case CamCineVfxMode::ZoomIn:
        default:
            return AnimBlendVfxScale::Normal;
    }
}

SndTrigVfxPitchMode cam_cine_to_sound_mode(CamCineVfxMode mode) noexcept {
    switch (mode) {
        case CamCineVfxMode::Slow:
            return SndTrigVfxPitchMode::Slow;
        case CamCineVfxMode::MachSpeed:
            return SndTrigVfxPitchMode::MachSpeed;
        case CamCineVfxMode::Normal:
        case CamCineVfxMode::ZoomIn:
        default:
            return SndTrigVfxPitchMode::Normal;
    }
}

CamCineVirtualPoint project_world_to_virtual_canvas(
    float world_x,
    float world_y,
    const CameraFrameOutput& camera_state
) noexcept {
    const float half_w = (camera_state.half_visible_width > 0.01f)
        ? camera_state.half_visible_width
        : 12.0f;
    const float half_h = (camera_state.half_visible_height > 0.01f)
        ? camera_state.half_visible_height
        : 6.75f;

    const float norm_x = (world_x - camera_state.camera_x) / half_w;
    const float norm_y = (world_y - camera_state.camera_y) / half_h;

    const float vx = std::clamp<float>(
        (norm_x * 0.5f + 0.5f) * kVirtualCanvasWidth,
        0.0f,
        kVirtualCanvasWidth
    );
    const float vy = std::clamp<float>(
        (0.5f - norm_y * 0.5f) * kVirtualCanvasHeight,
        0.0f,
        kVirtualCanvasHeight
    );
    return CamCineVirtualPoint{vx, vy};
}

VjDecompCameraCinematicsMgr::VjDecompCameraCinematicsMgr()
    : VjDecompCameraCinematicsMgr(CamCineConfig{}) {}

VjDecompCameraCinematicsMgr::VjDecompCameraCinematicsMgr(const CamCineConfig& config)
    : config_(config)
    , camera_(config.camera_config, config.arena_bounds)
    , cutscene_()
    , anim_blender_()
    , particles_(config.particle_capacity > 0u ? config.particle_capacity : kDefaultComicParticleCapacity)
    , sound_router_(config.max_sound_cues_per_frame > 0u
                        ? config.max_sound_cues_per_frame
                        : VjDecompSoundTriggerRouter::kDefaultMaxCuesPerFrame)
    , hd_scale_factor_(std::clamp<float>(config.hd_scale_factor, 0.25f, 4.0f)) {
    reset();
}

void VjDecompCameraCinematicsMgr::reset(float initial_x, float initial_y) noexcept {
    camera_.reset(initial_x, initial_y);
    cutscene_.reset();
    anim_blender_.reset();
    particles_.clear();
    sound_router_.reset();

    last_camera_output_ = CameraFrameOutput{};
    last_camera_output_.camera_x = initial_x;
    last_camera_output_.camera_y = initial_y;
    last_camera_output_.camera_z = config_.camera_config.normal_distance_z;
    last_camera_output_.fovy_deg = config_.camera_config.normal_fovy_deg;
    last_camera_output_.aspect_ratio = camera_aspect_ratio_value(config_.camera_config.aspect_preset);
    last_camera_output_.half_visible_height =
        compute_half_visible_height(last_camera_output_.fovy_deg, last_camera_output_.camera_z);
    last_camera_output_.half_visible_width =
        compute_half_visible_width(
            last_camera_output_.fovy_deg,
            last_camera_output_.camera_z,
            last_camera_output_.aspect_ratio
        );
    last_camera_output_.visible_left_x = initial_x - last_camera_output_.half_visible_width;
    last_camera_output_.visible_right_x = initial_x + last_camera_output_.half_visible_width;

    prev_vfx_mode_ = CamCineVfxMode::Normal;
    frame_count_ = 0ull;
    stats_ = CamCineStats{};
}

void VjDecompCameraCinematicsMgr::set_aspect_preset(CameraAspectPreset preset) noexcept {
    config_.camera_config.aspect_preset = preset;
    camera_.set_aspect_preset(preset);
}

void VjDecompCameraCinematicsMgr::set_arena_bounds(const ArenaCameraBounds& bounds) noexcept {
    config_.arena_bounds = bounds;
    camera_.set_arena_bounds(bounds);
}

void VjDecompCameraCinematicsMgr::set_hd_scale_factor(float hd_scale_factor) noexcept {
    hd_scale_factor_ = std::clamp<float>(hd_scale_factor, 0.25f, 4.0f);
}

void VjDecompCameraCinematicsMgr::set_sound_cue_cooldown(SndTrigCue cue, uint32_t cooldown_frames) noexcept {
    sound_router_.set_cue_cooldown_frames(cue, cooldown_frames);
}

bool VjDecompCameraCinematicsMgr::start_cutscene(const CutDirScript& script) {
    return cutscene_.start_cutscene(script);
}

void VjDecompCameraCinematicsMgr::play_anim_clip(const AnimBlendClip& clip, float crossfade_frames) noexcept {
    anim_blender_.play_clip(clip, crossfade_frames);
}

uint32_t VjDecompCameraCinematicsMgr::trigger_synchronized_impact(const CamCineImpactRequest& request) {
    if (request.shake_amplitude > 0.0f || request.hit_stop_frames > 0u) {
        camera_.trigger_hit_stop_shake(request.shake_amplitude, request.hit_stop_frames);
    }

    const CamCineVirtualPoint vp =
        project_world_to_virtual_canvas(request.world_x, request.world_y, last_camera_output_);

    uint32_t spawned_count = 0u;
    if (request.spawn_henshin_ring) {
        const uint32_t ring_count = (request.particle_burst_count > 0u) ? request.particle_burst_count : 6u;
        spawned_count += particles_.spawn_henshin_burst(vp.x, vp.y, ring_count);
    } else {
        const uint32_t burst = request.particle_burst_count;
        for (uint32_t i = 0u; i < burst; ++i) {
            const float angle = (burst > 0u)
                ? (kTwoPi * static_cast<float>(i) / static_cast<float>(burst))
                : 0.0f;
            const float speed = 95.0f + 20.0f * static_cast<float>(i % 3u);

            ComicParticleSpawnDesc desc{};
            desc.kind = request.effect_kind;
            desc.virtual_x = vp.x;
            desc.virtual_y = vp.y;
            desc.velocity_x = std::cos(angle) * speed;
            desc.velocity_y = std::sin(angle) * speed;
            desc.base_radius_px = request.base_radius_px;
            desc.rotation_deg = static_cast<float>(i) * 45.0f;
            desc.angular_velocity_deg = (i % 2u == 0u) ? 180.0f : -180.0f;
            desc.lifetime_sec = (request.particle_lifetime > 0.05f) ? request.particle_lifetime : 0.45f;
            desc.rgba_color = request.particle_rgba;
            if (particles_.spawn(desc) != 0u) {
                ++spawned_count;
            }
        }
    }

    (void)sound_router_.submit_cue(request.sound_cue, request.sound_gain_scale);
    ++stats_.synchronized_impacts;
    return spawned_count;
}

SndTrigCue VjDecompCameraCinematicsMgr::resolve_cutscene_stinger_cue(uint32_t cue_id) noexcept {
    switch (cue_id % static_cast<uint32_t>(kSndTrigCueCount)) {
        case 0u: return SndTrigCue::Henshin;
        case 1u: return SndTrigCue::SlowEnter;
        case 2u: return SndTrigCue::MachIgnite;
        case 3u: return SndTrigCue::ZoomStrike;
        case 4u: return SndTrigCue::DodgeSkull;
        case 5u: return SndTrigCue::BossStun;
        case 6u: return SndTrigCue::CalloutViewtiful;
        case 7u:
        default: return SndTrigCue::MenuConfirm;
    }
}

bool VjDecompCameraCinematicsMgr::verify_camera_bounds(const CameraFrameOutput& cam) const noexcept {
    if (cam.ultrawide_center_locked) {
        return true;
    }
    const ArenaCameraBounds& b = camera_.bounds();
    const float allowed_left = b.left_x - kBoundsTolerance;
    const float allowed_right = b.right_x + kBoundsTolerance;
    return (cam.visible_left_x >= allowed_left) && (cam.visible_right_x <= allowed_right);
}

CamCineFrameOutput VjDecompCameraCinematicsMgr::step_frame(const CamCineFrameInput& input) {
    CamCineFrameOutput out{};
    ++frame_count_;
    ++stats_.frames_stepped;
    out.frame_index = frame_count_;
    out.active_vfx_mode = input.vfx_mode;

    // 1. Synchronize VFX pitch mode and submit transition audio cue when entering Slow/Mach.
    const SndTrigVfxPitchMode snd_mode = cam_cine_to_sound_mode(input.vfx_mode);
    sound_router_.set_vfx_pitch_mode(snd_mode);
    if (input.vfx_mode != prev_vfx_mode_) {
        if (input.vfx_mode == CamCineVfxMode::Slow) {
            (void)sound_router_.submit_cue(SndTrigCue::SlowEnter, 1.0f);
        } else if (input.vfx_mode == CamCineVfxMode::MachSpeed) {
            (void)sound_router_.submit_cue(SndTrigCue::MachIgnite, 1.0f);
        }
        prev_vfx_mode_ = input.vfx_mode;
    }

    // 2. Step cutscene director if active, routing AudioStinger keyframes to SoundTriggerRouter.
    if (cutscene_.is_playing()) {
        out.cutscene = cutscene_.step_frame(input.cutscene_input);
        out.cutscene_active = out.cutscene.playing;
        for (const CutDirKeyframe& kf : out.cutscene.fired_this_frame) {
            if (kf.kind == CutDirCueKind::AudioStinger) {
                const SndTrigCue cue = resolve_cutscene_stinger_cue(kf.cue_id);
                if (sound_router_.submit_cue(cue, 1.0f)) {
                    ++stats_.cutscene_audio_cues;
                }
            }
        }
    } else {
        out.cutscene_active = false;
        out.cutscene.active_letterbox = cutscene_.active_letterbox();
        out.cutscene.finished = cutscene_.is_finished();
        out.cutscene.skipped = cutscene_.was_skipped();
    }

    // 3. Step 3D widescreen camera director (ZoomIn VFX mode forces zoom_in_active).
    CameraFrameInput cam_in = input.camera_input;
    if (input.vfx_mode == CamCineVfxMode::ZoomIn) {
        cam_in.zoom_in_active = true;
    }
    out.camera = camera_.step_frame(cam_in);
    last_camera_output_ = out.camera;
    out.camera_bounds_valid = verify_camera_bounds(out.camera);

    // 4. Time-dilated animation & particle simulation (freeze timeline during hit-stop).
    const AnimBlendVfxScale anim_scale = cam_cine_to_anim_scale(input.vfx_mode);
    const float raw_time_scale = VjDecompAnimStateBlender::scale_to_factor(anim_scale);
    out.hit_stop_frozen = out.camera.in_hit_stop;
    out.effective_time_scale = out.hit_stop_frozen ? 0.0f : raw_time_scale;

    if (out.hit_stop_frozen) {
        ++stats_.hit_stop_frames_total;
        out.animation.active_clip_id = anim_blender_.active_clip().clip_id;
        out.animation.current_frame = anim_blender_.current_frame();
        out.animation.blend_weight = anim_blender_.blend_weight();
        out.animation.effective_dt = 0.0f;
    } else {
        out.animation = anim_blender_.step_frame(anim_scale, input.anim_root_x, input.anim_root_y);
        if (out.animation.afterimage_pushed) {
            const CamCineVirtualPoint vp =
                project_world_to_virtual_canvas(input.anim_root_x, input.anim_root_y, out.camera);
            ComicParticleSpawnDesc afterimage{};
            afterimage.kind = ComicEffectKind::MachAfterimage;
            afterimage.virtual_x = vp.x;
            afterimage.virtual_y = vp.y;
            afterimage.base_radius_px = 26.0f;
            afterimage.lifetime_sec = 0.25f;
            afterimage.rgba_color = kComicColorHeroRed;
            if (particles_.spawn(afterimage) != 0u) {
                ++stats_.afterimage_particles;
            }
        }
        const float dt_sec = config_.fixed_dt_seconds * raw_time_scale;
        particles_.step(dt_sec);
    }

    // 5. Build NDC particle quads matching current widescreen aspect ratio (unless suppressed).
    const bool suppress_particles =
        input.suppress_particles_in_letterbox &&
        out.cutscene_active &&
        (out.cutscene.active_letterbox == CutDirLetterboxMode::Letterbox4x3);

    if (!suppress_particles) {
        particles_.build_projected_quads(
            out.camera.aspect_ratio,
            out.projected_particles,
            hd_scale_factor_
        );
    }
    out.active_particle_count = static_cast<uint32_t>(particles_.active_count());

    // 6. Flush audio trigger router commands for this frame.
    out.sound_commands = sound_router_.flush_frame();
    return out;
}

} // namespace vj::decompiled
