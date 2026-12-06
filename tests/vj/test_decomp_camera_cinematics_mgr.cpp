#include "decompiled/vj_decomp_camera_cinematics_mgr.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions_passed = 0;

void require_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
        std::exit(1);
    }
    ++g_assertions_passed;
}

#define VJ_REQUIRE(expr) require_true((expr), #expr, __LINE__)

void test_synchronized_hit_stop_particles_and_sound() {
    using namespace vj::decompiled;

    CamCineConfig cfg{};
    cfg.camera_config.aspect_preset = CameraAspectPreset::Widescreen16x9;
    cfg.arena_bounds = ArenaCameraBounds{-60.0f, 60.0f, 0.0f, 24.0f, 0.5f};
    cfg.hd_scale_factor = 1.5f;

    VjDecompCameraCinematicsMgr mgr(cfg);

    AnimBlendClip punch{};
    punch.clip_id = 101u;
    punch.duration_frames = 20.0f;
    punch.hit_start_frame = 4.0f;
    punch.hit_end_frame = 9.0f;
    punch.looping = false;
    mgr.play_anim_clip(punch, 4.0f);

    CamCineImpactRequest impact{};
    impact.shake_amplitude = 0.9f;
    impact.hit_stop_frames = 3u;
    impact.effect_kind = ComicEffectKind::ImpactStarburst;
    impact.particle_burst_count = 6u;
    impact.world_x = 4.0f;
    impact.world_y = 3.0f;
    impact.sound_cue = SndTrigCue::ZoomStrike;
    impact.sound_gain_scale = 1.15f;

    const uint32_t spawned = mgr.trigger_synchronized_impact(impact);
    VJ_REQUIRE(spawned == 6u);
    VJ_REQUIRE(mgr.stats().synchronized_impacts == 1ull);
    VJ_REQUIRE(mgr.particle_pool().active_count() == 6u);

    CamCineFrameInput in{};
    in.camera_input.player_x = 4.0f;
    in.camera_input.player_y = 3.0f;
    in.vfx_mode = CamCineVfxMode::ZoomIn;
    in.anim_root_x = 4.0f;
    in.anim_root_y = 3.0f;

    // Frame 1: in hit-stop, camera shakes, particles project, sound cue emits, anim frozen.
    const CamCineFrameOutput f1 = mgr.step_frame(in);
    VJ_REQUIRE(f1.frame_index == 1ull);
    VJ_REQUIRE(f1.hit_stop_frozen);
    VJ_REQUIRE(f1.camera.in_hit_stop);
    VJ_REQUIRE(f1.effective_time_scale == 0.0f);
    VJ_REQUIRE(f1.animation.current_frame == 0.0f);
    VJ_REQUIRE(f1.projected_particles.size() == 6u);
    VJ_REQUIRE(f1.active_particle_count == 6u);
    VJ_REQUIRE(!f1.sound_commands.empty());
    VJ_REQUIRE(f1.sound_commands[0].cue == SndTrigCue::ZoomStrike);
    VJ_REQUIRE(f1.camera_bounds_valid);

    // Exhaust remaining 2 hit-stop frames.
    const CamCineFrameOutput f2 = mgr.step_frame(in);
    const CamCineFrameOutput f3 = mgr.step_frame(in);
    VJ_REQUIRE(f2.hit_stop_frozen);
    VJ_REQUIRE(f3.hit_stop_frozen);
    VJ_REQUIRE(mgr.stats().hit_stop_frames_total == 3ull);

    // Frame 4: hit-stop cleared, animation resumes advancing.
    const CamCineFrameOutput f4 = mgr.step_frame(in);
    VJ_REQUIRE(!f4.hit_stop_frozen);
    VJ_REQUIRE(f4.effective_time_scale > 0.9f);
    VJ_REQUIRE(f4.animation.current_frame > 0.5f);
}

void test_widescreen_16x9_and_ultrawide_21x9_camera_bounds() {
    using namespace vj::decompiled;

    CamCineConfig cfg{};
    cfg.camera_config.aspect_preset = CameraAspectPreset::Widescreen16x9;
    cfg.arena_bounds = ArenaCameraBounds{-40.0f, 40.0f, 0.0f, 24.0f, 0.5f};

    VjDecompCameraCinematicsMgr mgr(cfg);

    CamCineFrameInput edge_in{};
    edge_in.camera_input.player_x = 39.0f;
    edge_in.camera_input.player_y = 2.0f;
    edge_in.camera_input.facing_dir = 1;

    CamCineFrameOutput out16{};
    for (int i = 0; i < 40; ++i) {
        out16 = mgr.step_frame(edge_in);
    }
    VJ_REQUIRE(std::fabs(out16.camera.aspect_ratio - (16.0f / 9.0f)) < 0.02f);
    VJ_REQUIRE(out16.camera_bounds_valid);
    VJ_REQUIRE(out16.camera.visible_right_x <= 40.05f);

    // Switch to 21:9 ultrawide in a tight arena -> should center-lock cleanly.
    mgr.set_aspect_preset(CameraAspectPreset::Ultrawide21x9);
    mgr.set_arena_bounds(ArenaCameraBounds{-12.0f, 12.0f, 0.0f, 20.0f, 0.5f});

    CamCineFrameInput tight_in{};
    tight_in.camera_input.player_x = 10.0f;
    tight_in.camera_input.player_y = 2.0f;
    const CamCineFrameOutput out21 = mgr.step_frame(tight_in);
    VJ_REQUIRE(std::fabs(out21.camera.aspect_ratio - (21.0f / 9.0f)) < 0.05f);
    VJ_REQUIRE(out21.camera.ultrawide_center_locked);
    VJ_REQUIRE(out21.camera_bounds_valid);
}

void test_vfx_time_dilation_and_mach_afterimages() {
    using namespace vj::decompiled;

    VjDecompCameraCinematicsMgr mgr;
    AnimBlendClip run_clip{};
    run_clip.clip_id = 202u;
    run_clip.duration_frames = 30.0f;
    run_clip.looping = true;
    mgr.play_anim_clip(run_clip, 0.0f);

    CamCineFrameInput slow_in{};
    slow_in.vfx_mode = CamCineVfxMode::Slow;
    const CamCineFrameOutput slow_f = mgr.step_frame(slow_in);
    VJ_REQUIRE(std::fabs(slow_f.effective_time_scale - VjDecompAnimStateBlender::kSlowTimeScale) < 0.01f);
    VJ_REQUIRE(mgr.sound_router().vfx_pitch_mode() == SndTrigVfxPitchMode::Slow);
    VJ_REQUIRE(!slow_f.sound_commands.empty());
    VJ_REQUIRE(slow_f.sound_commands[0].cue == SndTrigCue::SlowEnter);

    CamCineFrameInput mach_in{};
    mach_in.vfx_mode = CamCineVfxMode::MachSpeed;
    mach_in.anim_root_x = 5.0f;
    mach_in.anim_root_y = 2.0f;
    const CamCineFrameOutput mach_f = mgr.step_frame(mach_in);
    VJ_REQUIRE(std::fabs(mach_f.effective_time_scale - VjDecompAnimStateBlender::kMachTimeScale) < 0.01f);
    VJ_REQUIRE(mgr.sound_router().vfx_pitch_mode() == SndTrigVfxPitchMode::MachSpeed);
    VJ_REQUIRE(mgr.stats().afterimage_particles >= 1ull);
    VJ_REQUIRE(mach_f.active_particle_count >= 1u);
}

void test_cutscene_timeline_audio_stinger_and_henshin_ring() {
    using namespace vj::decompiled;

    VjDecompCameraCinematicsMgr mgr;

    CutDirScript script{};
    script.cutscene_id = 77u;
    script.duration_frames = 10u;
    script.skippable = true;
    script.skip_hold_frames = 2u;
    script.initial_mask = CutDirLetterboxMode::Letterbox4x3;

    CutDirKeyframe kf_audio{};
    kf_audio.trigger_frame = 0u;
    kf_audio.kind = CutDirCueKind::AudioStinger;
    kf_audio.cue_id = 6u; // CalloutViewtiful
    kf_audio.tag = "viewtiful_stinger";
    script.keyframes.push_back(kf_audio);

    VJ_REQUIRE(mgr.start_cutscene(script));

    // Spawn a Henshin ring burst and verify letterbox suppression flag works cleanly.
    CamCineImpactRequest henshin{};
    henshin.shake_amplitude = 0.4f;
    henshin.hit_stop_frames = 0u;
    henshin.particle_burst_count = 6u;
    henshin.sound_cue = SndTrigCue::Henshin;
    henshin.spawn_henshin_ring = true;
    const uint32_t ring_spawned = mgr.trigger_synchronized_impact(henshin);
    VJ_REQUIRE(ring_spawned == 7u);

    CamCineFrameInput cut_in{};
    cut_in.suppress_particles_in_letterbox = true;
    const CamCineFrameOutput cf1 = mgr.step_frame(cut_in);
    VJ_REQUIRE(cf1.cutscene_active);
    VJ_REQUIRE(cf1.projected_particles.empty()); // suppressed during 4:3 letterbox
    VJ_REQUIRE(mgr.stats().cutscene_audio_cues == 1ull);
    VJ_REQUIRE(cf1.sound_commands.size() >= 2u); // Henshin + CalloutViewtiful

    // Verify fast-title-skip flag completes cutscene cleanly.
    cut_in.cutscene_input.start_pressed = true;
    cut_in.cutscene_input.start_held = true;
    cut_in.cutscene_input.g_sys_flags = kCutDirFastTitleSkipBit;
    const CamCineFrameOutput cf2 = mgr.step_frame(cut_in);
    VJ_REQUIRE(cf2.cutscene.skipped);
    VJ_REQUIRE(!cf2.cutscene_active);
}

} // namespace

int main() {
    test_synchronized_hit_stop_particles_and_sound();
    test_widescreen_16x9_and_ultrawide_21x9_camera_bounds();
    test_vfx_time_dilation_and_mach_afterimages();
    test_cutscene_timeline_audio_stinger_and_henshin_ring();

    std::printf("[PASS] test_decomp_camera_cinematics_mgr: %d assertions passed.\n", g_assertions_passed);
    return (g_assertions_passed >= 28) ? 0 : 1;
}
