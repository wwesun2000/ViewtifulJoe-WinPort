#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Boss AI Act 1 (Episode 2/3)
// Charles III, Hulk Davidson & Gran Bruce Encounter State Machines
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct BossAct1* identifiers to coexist cleanly with
// vj_decomp_abi_types.hpp, vj_decomp_stage_fsm.hpp, and vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include <cstdint>
#include <string>

namespace vj::decompiled {

enum class BossAct1Kind : uint8_t {
    CharlesIII   = 0u, // Episode 2: Bat form dive & ceiling hang stalactite drop
    HulkDavidson = 1u, // Episode 3: Axe sweep, wall-stun charge & Slow rocket deflect
    GranBruce    = 2u  // Episode 3/4: Underwater dash & sea-mine shockwave under Slow
};

enum class BossAct1Difficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

enum class BossAct1Phase : uint8_t {
    Idle       = 0u,
    Telegraph  = 1u,
    Attack     = 2u,
    Vulnerable = 3u,
    Stunned    = 4u,
    Defeated   = 5u
};

enum class BossAct1Move : uint8_t {
    None                 = 0u,
    CharlesBatDive       = 1u,
    CharlesCeilingHang   = 2u,
    HulkAxeSweep         = 3u,
    HulkWallCharge       = 4u,
    HulkRocketBarrage    = 5u,
    BruceUnderwaterDash  = 6u,
    BruceSeaMineDrop     = 7u
};

struct BossAct1VfxInput {
    bool slow_active       = false;
    bool zoom_active       = false;
    bool mach_speed_active = false;
    bool counter_strike    = false; // Player struck projectile/stalactite/mine or wall-charge window
};

struct BossAct1StateSnapshot {
    BossAct1Kind       boss              = BossAct1Kind::CharlesIII;
    BossAct1Difficulty difficulty        = BossAct1Difficulty::Adult;
    BossAct1Phase      phase             = BossAct1Phase::Idle;
    BossAct1Move       active_move       = BossAct1Move::None;
    uint32_t           total_bars        = 3u;
    int32_t            hp_per_bar        = 100;
    int32_t            current_hp        = 300;
    int32_t            max_hp            = 300;
    uint32_t           remaining_bars    = 3u;
    uint32_t           phase_frames_left = 0u;
    uint32_t           stun_frames_left  = 0u;
    float              aggression_scale  = 1.0f;
    bool               skull_hint_shown  = true;
    uint64_t           total_frames      = 0ull;
    uint32_t           stuns_inflicted   = 0u;
    int32_t            last_damage_taken = 0;
};

class VjBossAiAct1Model {
public:
    VjBossAiAct1Model() noexcept = default;

    void init_encounter(BossAct1Kind boss, BossAct1Difficulty difficulty) noexcept;

    // Steps encounter by 1 frame (60 Hz) given player's active VFX & counter input.
    BossAct1StateSnapshot step_frame(const BossAct1VfxInput& vfx) noexcept;

    // Applies direct player attack damage with VFX Slow/Zoom & stun multipliers.
    int32_t apply_player_hit(int32_t base_damage, const BossAct1VfxInput& vfx) noexcept;

    // Forces a specific boss signature move telegraph (deterministic test & choreography hook).
    bool trigger_move_telegraph(BossAct1Move move) noexcept;

    [[nodiscard]] BossAct1StateSnapshot snapshot() const noexcept;
    [[nodiscard]] bool is_defeated() const noexcept { return phase_ == BossAct1Phase::Defeated; }
    [[nodiscard]] static float difficulty_aggression_scale(BossAct1Difficulty diff) noexcept;
    [[nodiscard]] static float compute_vfx_damage_multiplier(
        BossAct1Phase phase,
        const BossAct1VfxInput& vfx
    ) noexcept;

private:
    BossAct1Move choose_next_move() const noexcept;
    uint32_t telegraph_duration_for(BossAct1Move move) const noexcept;
    uint32_t attack_duration_for(BossAct1Move move) const noexcept;
    bool is_slow_counter_vulnerable(BossAct1Move move) const noexcept;
    void enter_stun(uint32_t base_stun_frames) noexcept;
    void recompute_bars() noexcept;

    BossAct1Kind       boss_              = BossAct1Kind::CharlesIII;
    BossAct1Difficulty difficulty_        = BossAct1Difficulty::Adult;
    BossAct1Phase      phase_             = BossAct1Phase::Idle;
    BossAct1Move       active_move_       = BossAct1Move::None;
    uint32_t           total_bars_        = 3u;
    int32_t            hp_per_bar_        = 100;
    int32_t            current_hp_        = 300;
    int32_t            max_hp_            = 300;
    uint32_t           remaining_bars_    = 3u;
    uint32_t           phase_frames_left_ = 0u;
    uint32_t           stun_frames_left_  = 0u;
    uint32_t           move_cycle_index_  = 0u;
    uint64_t           total_frames_      = 0ull;
    uint32_t           stuns_inflicted_   = 0u;
    int32_t            last_damage_taken_ = 0;
};

} // namespace vj::decompiled
