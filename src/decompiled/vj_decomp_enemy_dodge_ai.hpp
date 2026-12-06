#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Enemy Squadron AI, High/Low Dodge-Counter,
// Ultra V-Rated Skull Suppression & Knockback Bowling Chain Solver
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct EnemyDodge* identifiers to coexist cleanly with
// vj_decomp_vfx_combat_sim.hpp and vj_decomp_stage_fsm.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vj::decompiled {

enum class EnemyDodgeArchetype : uint8_t {
    Bianky   = 0u, // Basic melee grunt
    Joker    = 1u, // Agile twin-blade striker
    Rosky    = 2u, // Armored shield bruiser
    Cromarty = 3u, // Heavy cannon / high-HP soldier
    Gelhart  = 4u  // Aerial / hover striker
};

enum class EnemyDodgeDifficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

enum class EnemyDodgeHeight : uint8_t {
    None = 0u,
    High = 1u, // Dodge Down (crouch) to counter
    Low  = 2u  // Dodge Up (jump/duck-up) to counter
};

enum class EnemyDodgeState : uint8_t {
    Idle       = 0u,
    Telegraph  = 1u,
    Attacking  = 2u,
    Dizzy      = 3u,
    KnockedFly = 4u,
    Defeated   = 5u
};

struct EnemyDodgeUnit {
    uint32_t            unit_id             = 0u;
    EnemyDodgeArchetype archetype           = EnemyDodgeArchetype::Bianky;
    EnemyDodgeState     state               = EnemyDodgeState::Idle;
    EnemyDodgeHeight    attack_height       = EnemyDodgeHeight::None;
    bool                skull_cue_visible   = false;
    int32_t             hp                  = 100;
    int32_t             max_hp              = 100;
    float               pos_x               = 0.0f;
    float               vel_x               = 0.0f;
    uint32_t            state_frames_left   = 0u;
    uint32_t            dizzy_frames_left   = 0u;
    bool                shielded            = false;
};

struct EnemyDodgePlayerAction {
    bool             slow_active        = false;
    EnemyDodgeHeight dodge_input        = EnemyDodgeHeight::None; // High = ducked high, Low = jumped low
    bool             heavy_launch_hit   = false;
    uint32_t         target_unit_id     = 0u;
    float            launch_vel_x       = 12.0f;
};

struct EnemyDodgeBowlingResult {
    uint32_t launcher_unit_id     = 0u;
    uint32_t chain_hits           = 0u;
    uint32_t v_point_bonus        = 0u;
    uint32_t enemies_dizzied      = 0u;
    uint32_t enemies_defeated     = 0u;
};

struct EnemyDodgeSquadStats {
    size_t   total_units          = 0u;
    size_t   alive_units          = 0u;
    size_t   dizzy_units          = 0u;
    uint32_t dodge_counters_total = 0u;
    uint32_t bowling_chains_total = 0u;
    uint32_t total_v_point_bonus  = 0u;
    bool     skulls_suppressed    = false;
};

class VjDecompEnemyDodgeAi {
public:
    VjDecompEnemyDodgeAi() = default;

    void reset(EnemyDodgeDifficulty difficulty = EnemyDodgeDifficulty::Adult);
    void set_difficulty(EnemyDodgeDifficulty difficulty) noexcept;
    [[nodiscard]] EnemyDodgeDifficulty difficulty() const noexcept { return difficulty_; }
    [[nodiscard]] static bool skulls_visible_for_difficulty(EnemyDodgeDifficulty diff) noexcept {
        return diff != EnemyDodgeDifficulty::UltraVRated;
    }

    bool spawn_enemy(uint32_t unit_id, EnemyDodgeArchetype archetype, float pos_x);
    bool start_attack_telegraph(uint32_t unit_id, EnemyDodgeHeight height, uint32_t telegraph_frames = 24u);

    // Evaluates player dodge against active telegraph; correct high/low dodge triggers Dizzy (extended in Slow).
    bool try_dodge_counter(uint32_t unit_id, EnemyDodgeHeight player_dodge, bool slow_active) noexcept;

    // Launches a dizzy/vulnerable enemy across the X-axis to bowl through other squadron members.
    EnemyDodgeBowlingResult launch_knockback_bowling(
        uint32_t unit_id,
        float launch_vel_x,
        int32_t impact_damage,
        bool slow_active
    );

    // Steps all squadron units by 1 frame (60 Hz), resolving movement & bowling collisions.
    void step_frame(const EnemyDodgePlayerAction& player_act);

    [[nodiscard]] const EnemyDodgeUnit* find_unit(uint32_t unit_id) const noexcept;
    [[nodiscard]] EnemyDodgeSquadStats stats() const noexcept;

private:
    static int32_t base_hp_for_archetype(EnemyDodgeArchetype arch, EnemyDodgeDifficulty diff) noexcept;
    EnemyDodgeUnit* find_unit_mut(uint32_t unit_id) noexcept;

    EnemyDodgeDifficulty        difficulty_           = EnemyDodgeDifficulty::Adult;
    std::vector<EnemyDodgeUnit> units_{};
    uint32_t                    dodge_counters_total_ = 0u;
    uint32_t                    bowling_chains_total_ = 0u;
    uint32_t                    total_v_point_bonus_  = 0u;
};

} // namespace vj::decompiled
