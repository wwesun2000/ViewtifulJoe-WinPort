#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Six Machine Rail-Shooter & Mech
// Transformation Physics (Episodes 1, 4, 7)
// Models Six Machine jet-flight, Mach Speed twin vulcan overdrive & heat
// cooldown, Slow missile homing lock-on, Barrel Roll dodge i-frames, and
// Omni-Six boss rail-shooter hull phases.
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct SixShmup* identifiers to coexist cleanly with
// vj_decomp_stage_gimmicks.hpp, vj_decomp_collision_solver.hpp, and
// vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include "vj_decomp_collision_solver.hpp"
#include "vj_decomp_stage_gimmicks.hpp"
#include "vj_decomp_vfx_combat_sim.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace vj::decompiled {

enum class SixShmupEpisode : uint8_t {
    Episode1_CityTunnel    = 1u,
    Episode4_PrisonEscape  = 4u,
    Episode7_OrbitalOmniSix = 7u
};

enum class SixShmupForm : uint8_t {
    JetFighter   = 0u,
    SixMajinMech = 1u
};

enum class SixShmupBossPhase : uint8_t {
    None                  = 0u,
    Phase1_ArmorHull      = 1u,
    Phase2_CoreExposed    = 2u,
    Phase3_FinalBarrage   = 3u,
    Defeated              = 4u
};

struct SixShmupFrameInput {
    float move_dx           = 0.0f; // [-1.0 .. 1.0]
    float move_dy           = 0.0f; // [-1.0 .. 1.0]
    bool  slow_active       = false;
    bool  mach_speed_active = false;
    bool  zoom_active       = false;
    bool  fire_vulcan       = false;
    bool  fire_missiles     = false;
    bool  barrel_roll_trig  = false;
    bool  transform_mech    = false;
};

struct SixShmupTarget {
    uint32_t target_id = 0u;
    float    pos_x     = 0.0f;
    float    pos_y     = 0.0f;
    float    hp        = 50.0f;
    bool     locked    = false;
    bool     alive     = true;
};

struct SixShmupHazard {
    uint32_t hazard_id   = 0u;
    float    pos_x       = 0.0f;
    float    pos_y       = 0.0f;
    float    vel_x       = -12.0f;
    float    vel_y       = 0.0f;
    float    half_extent = 0.6f;
    float    damage      = 15.0f;
    bool     active      = true;
};

struct SixShmupBossState {
    bool              active             = false;
    SixShmupBossPhase phase              = SixShmupBossPhase::None;
    float             hp                 = 600.0f;
    float             max_hp             = 600.0f;
    uint32_t          phase_transitions  = 0u;
    bool              barrage_active     = false;
};

struct SixShmupSnapshot {
    uint64_t          frame_index          = 0ull;
    SixShmupEpisode   episode              = SixShmupEpisode::Episode1_CityTunnel;
    SixShmupForm      form                 = SixShmupForm::JetFighter;
    float             pos_x                = 0.0f;
    float             pos_y                = 0.0f;
    float             hull_hp              = 100.0f;
    float             vulcan_heat          = 0.0f;
    bool              vulcan_overheated    = false;
    uint32_t          vulcan_shots_fired   = 0u;
    uint32_t          overdrive_shots      = 0u;
    uint32_t          locked_target_count  = 0u;
    uint32_t          missiles_launched    = 0u;
    uint32_t          missile_cooldown_fr  = 0u;
    uint32_t          barrel_roll_iframes  = 0u;
    uint32_t          barrel_roll_cooldown = 0u;
    uint32_t          hazards_evaded       = 0u;
    uint32_t          hits_taken           = 0u;
    float             distance_traveled    = 0.0f;
    uint32_t          v_points             = 0u;
    SixShmupBossState boss{};
};

class VjDecompSixMachineShmup {
public:
    static constexpr float    kFixedDtSec            = 1.0f / 60.0f;
    static constexpr float    kMaxBoundsX            = 16.0f;
    static constexpr float    kMaxBoundsY            = 10.0f;
    static constexpr float    kOverheatThreshold     = 100.0f;
    static constexpr float    kOverheatResumeCeiling = 30.0f;
    static constexpr uint32_t kMaxMissileLocks       = 6u;
    static constexpr uint32_t kMissileCooldownFrames = 20u;
    static constexpr uint32_t kBarrelRollIFrames     = 14u;
    static constexpr uint32_t kBarrelRollCooldownFr  = 24u;

    VjDecompSixMachineShmup() = default;

    void reset(SixShmupEpisode episode = SixShmupEpisode::Episode1_CityTunnel);
    void spawn_target(uint32_t target_id, float pos_x, float pos_y, float hp = 50.0f);
    void spawn_hazard(const SixShmupHazard& hazard);
    void engage_omni_six_boss(float max_hp = 600.0f) noexcept;

    [[nodiscard]] SixShmupSnapshot step_frame(const SixShmupFrameInput& input);

    [[nodiscard]] SixShmupSnapshot snapshot() const noexcept;
    [[nodiscard]] const std::vector<SixShmupTarget>& targets() const noexcept { return targets_; }
    [[nodiscard]] const VjDecompStageGimmicks& gimmicks() const noexcept { return gimmicks_; }

    [[nodiscard]] static std::string_view boss_phase_to_string(SixShmupBossPhase phase) noexcept;
    [[nodiscard]] static std::string_view form_to_string(SixShmupForm form) noexcept;

private:
    void update_boss_phase() noexcept;
    void apply_boss_damage(float dmg) noexcept;

    uint64_t                    frame_index_          = 0ull;
    SixShmupEpisode             episode_              = SixShmupEpisode::Episode1_CityTunnel;
    SixShmupForm                form_                 = SixShmupForm::JetFighter;
    float                       pos_x_                = 0.0f;
    float                       pos_y_                = 0.0f;
    float                       hull_hp_              = 100.0f;
    float                       vulcan_heat_          = 0.0f;
    bool                        vulcan_overheated_    = false;
    uint32_t                    vulcan_shots_fired_   = 0u;
    uint32_t                    overdrive_shots_      = 0u;
    uint32_t                    locked_target_count_  = 0u;
    uint32_t                    missiles_launched_    = 0u;
    uint32_t                    missile_cooldown_fr_  = 0u;
    uint32_t                    barrel_roll_iframes_  = 0u;
    uint32_t                    barrel_roll_cooldown_ = 0u;
    uint32_t                    hazards_evaded_       = 0u;
    uint32_t                    hits_taken_           = 0u;
    float                       distance_traveled_    = 0.0f;
    uint32_t                    v_points_             = 0u;
    SixShmupBossState           boss_{};
    std::vector<SixShmupTarget> targets_{};
    std::vector<SixShmupHazard> hazards_{};
    VjDecompStageGimmicks       gimmicks_{};
};

} // namespace vj::decompiled
