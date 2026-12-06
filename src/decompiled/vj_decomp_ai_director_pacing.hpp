#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Combat Arena Wave Director, Attack-Token Budget
// & Par-Time/Damage Pacing Scorer
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct AiDir* identifiers to coexist cleanly with
// vj_decomp_enemy_dodge_ai.hpp, vj_decomp_entity_pool.hpp, and
// vj_decomp_stage_fsm.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <vector>

#include "decompiled/vj_decomp_enemy_dodge_ai.hpp"
#include "decompiled/vj_decomp_entity_pool.hpp"
#include "decompiled/vj_decomp_stage_fsm.hpp"

namespace vj::decompiled {

enum class AiDirArenaState : uint8_t {
    Idle            = 0u,
    SealedCombat    = 1u,
    WaveTransition  = 2u,
    BarrierUnlocked = 3u
};

struct AiDirDifficultyBudget {
    StageDifficulty difficulty             = StageDifficulty::Adult;
    uint32_t        max_total_attackers    = 2u;
    uint32_t        max_offscreen_attackers = 1u;
    uint32_t        token_cooldown_frames  = 45u;
    float           enemy_aggression_scale = 1.0f;
};

struct AiDirWaveEnemySpec {
    uint32_t            enemy_id  = 0u;
    EnemyDodgeArchetype archetype = EnemyDodgeArchetype::Bianky;
    float               spawn_x   = 0.0f;
    bool                offscreen = false;
};

struct AiDirWaveSpec {
    uint32_t                        wave_index = 0u;
    std::vector<AiDirWaveEnemySpec> enemies{};
};

struct AiDirActiveEnemy {
    uint32_t            enemy_id            = 0u;
    EnemyDodgeArchetype archetype           = EnemyDodgeArchetype::Bianky;
    bool                alive               = true;
    bool                offscreen           = false;
    bool                holds_attack_token  = false;
    uint32_t            token_frames_left   = 0u;
    uint32_t            cooldown_frames_left = 0u;
};

struct AiDirPacingFeedback {
    ClearRank time_rank        = ClearRank::D;
    ClearRank defense_rank     = ClearRank::D;
    ClearRank v_points_rank    = ClearRank::D;
    ClearRank projected_rank   = ClearRank::D;
    bool      ahead_of_par     = false;
    uint32_t  elapsed_seconds  = 0u;
    uint32_t  par_time_seconds = 60u;
    uint32_t  damage_taken     = 0u;
    uint32_t  v_points_earned  = 0u;
};

struct AiDirSnapshot {
    AiDirArenaState       arena_state               = AiDirArenaState::Idle;
    bool                  barrier_sealed            = false;
    StageDifficulty       difficulty                = StageDifficulty::Adult;
    size_t                current_wave_index        = 0u;
    size_t                total_waves               = 0u;
    size_t                alive_enemies             = 0u;
    uint32_t              active_total_tokens       = 0u;
    uint32_t              active_offscreen_tokens   = 0u;
    uint32_t              total_enemies_defeated    = 0u;
    uint64_t              total_frames_elapsed      = 0ull;
    AiDirDifficultyBudget budget{};
};

class VjDecompAiDirectorPacing {
public:
    VjDecompAiDirectorPacing() = default;

    void reset(StageDifficulty difficulty = StageDifficulty::Adult);
    void set_difficulty(StageDifficulty difficulty) noexcept;
    [[nodiscard]] StageDifficulty difficulty() const noexcept { return difficulty_; }

    [[nodiscard]] static AiDirDifficultyBudget budget_for_difficulty(StageDifficulty diff) noexcept;

    // Configures arena par targets and adds waves before starting the encounter.
    void set_par_targets(uint32_t par_time_seconds, uint32_t par_v_points) noexcept;
    bool add_wave(const AiDirWaveSpec& wave);

    // Seals the arena barrier and spawns Wave 0.
    bool start_arena_encounter();

    // Token arbitration: grants attack permission if within total & off-screen difficulty caps.
    bool request_attack_token(uint32_t enemy_id, uint32_t duration_frames = 36u) noexcept;
    bool release_attack_token(uint32_t enemy_id) noexcept;
    bool set_enemy_offscreen(uint32_t enemy_id, bool offscreen) noexcept;

    // Records an enemy KO; advances wave or unlocks arena barrier when final wave clears.
    bool notify_enemy_ko(uint32_t enemy_id, uint32_t v_points_reward = 250u);

    // Records player damage or continues for live par-time/damage pacing feedback.
    void record_player_damage(uint32_t damage) noexcept;
    void record_continue_used() noexcept;

    // Steps 1 frame (60 Hz): decrements token timers/cooldowns and handles wave transition delay.
    void step_frame();

    [[nodiscard]] AiDirPacingFeedback evaluate_pacing_feedback() const noexcept;
    [[nodiscard]] AiDirPacingFeedback evaluate_metrics(const StageClearMetrics& metrics) const noexcept;
    [[nodiscard]] AiDirSnapshot snapshot() const noexcept;
    [[nodiscard]] const AiDirActiveEnemy* find_enemy(uint32_t enemy_id) const noexcept;

private:
    void spawn_current_wave();
    AiDirActiveEnemy* find_enemy_mut(uint32_t enemy_id) noexcept;
    [[nodiscard]] uint32_t count_active_tokens(bool offscreen_only) const noexcept;
    [[nodiscard]] static ClearRank grade_time(uint32_t elapsed_sec, uint32_t par_sec) noexcept;
    [[nodiscard]] static ClearRank grade_defense(uint32_t damage, uint32_t continues) noexcept;
    [[nodiscard]] static ClearRank grade_v_points(uint32_t v_pts, uint32_t par_v_pts) noexcept;
    [[nodiscard]] static ClearRank combine_ranks(ClearRank t, ClearRank d, ClearRank v) noexcept;

    StageDifficulty              difficulty_              = StageDifficulty::Adult;
    AiDirDifficultyBudget        budget_{};
    AiDirArenaState              arena_state_             = AiDirArenaState::Idle;
    uint32_t                     par_time_seconds_        = 60u;
    uint32_t                     par_v_points_            = 2000u;
    std::vector<AiDirWaveSpec>   waves_{};
    size_t                       current_wave_index_      = 0u;
    uint32_t                     wave_transition_frames_  = 0u;
    std::vector<AiDirActiveEnemy> active_enemies_{};
    uint32_t                     total_enemies_defeated_  = 0u;
    uint64_t                     total_frames_elapsed_    = 0ull;
    uint32_t                     damage_taken_            = 0u;
    uint32_t                     v_points_earned_         = 0u;
    uint32_t                     continues_used_          = 0u;
};

} // namespace vj::decompiled
