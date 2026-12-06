#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Silvia Revival Replay VFX & Pom-Pom Echo Physics
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct SilviaReplay* identifiers to coexist cleanly with
// vj_decomp_hero_variants.hpp, vj_decomp_vfx_combat_sim.hpp, and
// vj_decomp_effect_particles.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "decompiled/vj_decomp_effect_particles.hpp"
#include "decompiled/vj_decomp_hero_variants.hpp"
#include "decompiled/vj_decomp_vfx_combat_sim.hpp"

namespace vj::decompiled {

inline constexpr uint8_t kSilviaReplayEchoCount = 3u;

enum class SilviaReplayPhase : uint8_t {
    Idle          = 0u,
    CapturingPose = 1u,
    Replaying     = 2u,
    BurnedOut     = 3u
};

struct SilviaReplayConfig {
    uint16_t pose_capture_window_frames = 12u;
    uint16_t base_echo_interval_frames  = 8u;
    float    gauge_capacity             = 100.0f;
    float    min_activation_gauge       = 10.0f;
    float    capture_drain_per_frame    = 0.65f;
    float    replay_drain_per_frame     = 1.15f;
    float    echo_burst_gauge_cost      = 4.0f;
    float    zoom_damage_multiplier     = 1.50f;
    float    zoom_vpoint_multiplier     = 1.50f;
};

struct SilviaReplayPoseCapture {
    float    origin_x       = 0.0f;
    float    origin_y       = 0.0f;
    int32_t  base_damage    = 20;
    float    base_radius    = 3.5f;
    uint32_t base_v_points  = 100u;
    uint16_t frames_held    = 0u;
    bool     valid          = false;
};

struct SilviaReplayTarget {
    uint32_t entity_id     = 0u;
    float    pos_x         = 0.0f;
    float    pos_y         = 0.0f;
    int32_t  hp            = 100;
    bool     is_projectile = false;
    bool     deflected     = false;
    bool     active        = true;
};

struct SilviaReplayEchoEvent {
    uint8_t  echo_index         = 0u; // 1..3
    uint64_t trigger_frame      = 0ull;
    float    origin_x           = 0.0f;
    float    origin_y           = 0.0f;
    float    effective_radius   = 0.0f;
    int32_t  effective_damage   = 0;
    uint32_t enemies_hit        = 0u;
    uint32_t projectiles_deflected = 0u;
    uint32_t v_points_awarded   = 0u;
    ComicParticleSpawnDesc particle_desc{};
};

struct SilviaReplayStepResult {
    uint64_t                        frame_index           = 0ull;
    SilviaReplayPhase               phase                 = SilviaReplayPhase::Idle;
    float                           gauge_remaining       = 0.0f;
    float                           gauge_drained_frame   = 0.0f;
    bool                            echo_fired_this_frame = false;
    uint8_t                         echoes_completed      = 0u;
    SilviaReplayEchoEvent           echo_event{};
};

struct SilviaReplaySnapshot {
    SilviaReplayPhase phase                     = SilviaReplayPhase::Idle;
    HeroVarId         hero_id                   = HeroVarId::Silvia;
    float             gauge_remaining           = 100.0f;
    uint8_t           echoes_fired_in_cycle     = 0u;
    uint16_t          frames_until_next_echo    = 0u;
    uint64_t          total_frames              = 0ull;
    uint64_t          total_echoes_triggered    = 0ull;
    uint64_t          total_v_points_earned     = 0ull;
    uint32_t          total_projectiles_reflected = 0u;
    int64_t           total_damage_dealt        = 0ll;
};

class VjDecompHeroSilviaReplayFx {
public:
    VjDecompHeroSilviaReplayFx() noexcept = default;
    explicit VjDecompHeroSilviaReplayFx(const SilviaReplayConfig& config) noexcept;

    void reset(float initial_gauge = -1.0f) noexcept;
    void set_config(const SilviaReplayConfig& config) noexcept { config_ = config; }
    [[nodiscard]] const SilviaReplayConfig& config() const noexcept { return config_; }

    // Captures Silvia's striking pose (Pom-Pom burst) for Replay echo playback.
    bool begin_pose_capture(
        float origin_x,
        float origin_y,
        int32_t base_damage = 20,
        float base_radius = 3.5f,
        uint32_t base_v_points = 100u
    ) noexcept;

    // Transitions from pose capture into 3-echo Replay playback.
    bool release_replay_burst() noexcept;

    // Steps 1 frame (60 Hz), draining VFX gauge, advancing echo cadence, and applying phantom shockwaves.
    SilviaReplayStepResult step_frame(VfxMode vfx_mode, std::vector<SilviaReplayTarget>& targets) noexcept;

    [[nodiscard]] static float damage_scale_for_echo(uint8_t echo_index) noexcept;
    [[nodiscard]] static float radius_scale_for_echo(uint8_t echo_index) noexcept;
    [[nodiscard]] static float vpoint_scale_for_echo(uint8_t echo_index) noexcept;

    [[nodiscard]] SilviaReplaySnapshot snapshot() const noexcept;
    [[nodiscard]] const SilviaReplayPoseCapture& current_pose() const noexcept { return pose_; }

private:
    [[nodiscard]] static bool is_slow_mode(VfxMode mode) noexcept;
    [[nodiscard]] static bool is_zoom_mode(VfxMode mode) noexcept;
    [[nodiscard]] uint16_t interval_for_mode(VfxMode mode) const noexcept;
    void fire_next_echo(VfxMode vfx_mode, std::vector<SilviaReplayTarget>& targets, SilviaReplayStepResult& out) noexcept;

    SilviaReplayConfig      config_{};
    SilviaReplayPhase       phase_                       = SilviaReplayPhase::Idle;
    SilviaReplayPoseCapture pose_{};
    float                   gauge_                       = 100.0f;
    uint8_t                 echoes_fired_in_cycle_       = 0u;
    uint16_t                frames_until_next_echo_      = 0u;
    uint64_t                total_frames_                = 0ull;
    uint64_t                total_echoes_triggered_      = 0ull;
    uint64_t                total_v_points_earned_       = 0ull;
    uint32_t                total_projectiles_reflected_ = 0u;
    int64_t                 total_damage_dealt_          = 0ll;
};

} // namespace vj::decompiled
