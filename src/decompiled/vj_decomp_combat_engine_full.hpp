#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Full Integrated Combat Engine
// Unites VfxCombatSim, VjDecompPlayerCombatMoves, VjDecompEnemyDodgeAi,
// VjDecompCollisionSolver, VjDecompVfxEconomy, and VjDecompHeroVariants into
// one deterministic 60Hz frame-stepped encounter loop.
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct CombatFull* identifiers to coexist cleanly with all headers.
// ============================================================================

#include "vj_decomp_collision_solver.hpp"
#include "vj_decomp_enemy_dodge_ai.hpp"
#include "vj_decomp_hero_variants.hpp"
#include "vj_decomp_player_combat_moves.hpp"
#include "vj_decomp_vfx_combat_sim.hpp"
#include "vj_decomp_vfx_economy.hpp"

#include <cstdint>
#include <vector>

namespace vj::decompiled {

struct CombatFullConfig {
    HeroVarId             hero            = HeroVarId::Joe;
    EnemyDodgeDifficulty  difficulty      = EnemyDodgeDifficulty::Adult;
    bool                  sweet_mode      = false;
    uint32_t              sweet_shields   = 3u;
    int32_t               player_max_hp   = 100;
    PlayerMoveUnlockRanks move_unlocks{};
    VfxEconConfig         economy_cfg{};
};

struct CombatFullFrameInput {
    uint16_t         pad_held            = 0u;
    uint16_t         pad_trig            = 0u;
    PlayerMoveKind   requested_move      = PlayerMoveKind::Idle;
    EnemyDodgeHeight dodge_input         = EnemyDodgeHeight::None;
    uint32_t         target_unit_id      = 0u;
    bool             grounded            = true;
    bool             collect_v_film      = false;
    bool             cash_out_combo      = false;
    bool             signature_special   = false;
    float            player_x            = 0.0f;
    float            player_y            = 0.0f;
};

struct CombatFullFrameOutcome {
    uint64_t           frame_index              = 0ull;
    HeroVarId          active_hero              = HeroVarId::Joe;
    VfxMode            active_vfx_mode          = VfxMode::Normal;
    uint32_t           vfx_bitmask              = kVfxMaskNone;
    PlayerMoveKind     active_move              = PlayerMoveKind::Idle;
    bool               move_accepted            = false;
    bool               dodge_counter_triggered  = false;
    bool               projectile_reflected     = false;
    bool               hitstop_frozen           = false;
    bool               burnout_active           = false;
    bool               henshin_active           = true;
    float              vfx_gauge                = 100.0f;
    int32_t            player_hp                = 100;
    int32_t            damage_dealt_this_frame  = 0;
    int32_t            damage_taken_this_frame  = 0;
    uint32_t           bowling_chain_hits       = 0u;
    uint32_t           v_points_cashed_out      = 0u;
    uint64_t           total_v_points           = 0ull;
    VfxEconStylishRank stylish_rank             = VfxEconStylishRank::None;
    size_t             alive_enemies            = 0u;
    size_t             dizzy_enemies            = 0u;
    bool               skulls_suppressed        = false;
    bool               replay_echo_triggered    = false;
};

class VjDecompCombatEngineFull {
public:
    static constexpr float kFixedDtSec = 1.0f / 60.0f;

    VjDecompCombatEngineFull() = default;

    void reset(const CombatFullConfig& cfg = CombatFullConfig{});

    void select_hero(HeroVarId hero, bool sweet_mode = false, uint32_t sweet_shields = 3u);
    void set_unlock_ranks(const PlayerMoveUnlockRanks& ranks) noexcept;

    bool spawn_enemy(uint32_t unit_id, EnemyDodgeArchetype archetype, float pos_x);
    bool start_enemy_telegraph(uint32_t unit_id, EnemyDodgeHeight height, uint32_t telegraph_frames = 24u);
    void spawn_enemy_projectile(const ColSolveProjectile& proj);

    // Advances the full integrated encounter loop by one 60Hz frame.
    [[nodiscard]] CombatFullFrameOutcome step_frame(const CombatFullFrameInput& input);

    [[nodiscard]] int32_t player_hp() const noexcept { return player_hp_; }
    [[nodiscard]] bool is_encounter_cleared() const noexcept;
    [[nodiscard]] uint64_t total_frames() const noexcept { return frame_index_; }
    [[nodiscard]] uint32_t total_dodge_counters() const noexcept { return total_dodge_counters_; }
    [[nodiscard]] uint32_t total_reflections() const noexcept { return total_reflections_; }

    [[nodiscard]] const VfxCombatSim& vfx_sim() const noexcept { return vfx_sim_; }
    [[nodiscard]] const VjDecompPlayerCombatMoves& moves() const noexcept { return moves_; }
    [[nodiscard]] const VjDecompEnemyDodgeAi& enemy_ai() const noexcept { return enemy_ai_; }
    [[nodiscard]] const VjDecompCollisionSolver& collision() const noexcept { return collision_; }
    [[nodiscard]] const VjDecompVfxEconomy& economy() const noexcept { return economy_; }
    [[nodiscard]] const VjDecompHeroVariants& heroes() const noexcept { return heroes_; }

private:
    static DodgeDirection to_sim_dodge(EnemyDodgeHeight h) noexcept;

    CombatFullConfig          cfg_{};
    uint64_t                  frame_index_          = 0ull;
    int32_t                   player_hp_            = 100;
    uint32_t                  total_dodge_counters_ = 0u;
    uint32_t                  total_reflections_    = 0u;
    std::vector<ColSolveProjectile> projectiles_{};

    VfxCombatSim              vfx_sim_{};
    VjDecompPlayerCombatMoves moves_{};
    VjDecompEnemyDodgeAi      enemy_ai_{};
    VjDecompCollisionSolver   collision_{};
    VjDecompVfxEconomy        economy_{};
    VjDecompHeroVariants      heroes_{};
};

} // namespace vj::decompiled
