#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Episode 6 (Magnificent Five):
// 5-Boss Consecutive Gauntlet, Inter-Round Recovery Drops & Dark Alastor
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Stage6* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp, vj_decomp_boss_ai_act1.hpp, and vj_decomp_boss_ai_act2.hpp.
// ============================================================================

#include <array>
#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class Stage6BossSlot : uint8_t {
    CharlesIII   = 0u,
    HulkDavidson = 1u,
    GranBruce    = 2u,
    AnotherJoe   = 3u,
    FireLeo      = 4u,
    DarkAlastor  = 5u // Optional secret encounter
};

enum class Stage6Phase : uint8_t {
    NotStarted        = 0u,
    BossActive        = 1u,
    InterRoundRecovery = 2u,
    DarkAlastorBonus  = 3u,
    GauntletCleared   = 4u
};

struct Stage6FrameInput {
    bool slow_active           = false;
    bool mach_speed_active     = false;
    bool zoom_active           = false;
    bool strike_pressed        = false;
    bool dodge_pressed         = false;
    bool collect_cheeseburger  = false;
    bool collect_v_film        = false;
    bool proceed_next_round    = false;
};

struct Stage6BossRecord {
    Stage6BossSlot slot     = Stage6BossSlot::CharlesIII;
    float          hp       = 0.0f;
    float          max_hp   = 0.0f;
    bool           defeated = false;
};

struct Stage6StepSnapshot {
    uint64_t                         frame_index            = 0ull;
    Stage6Phase                      phase                  = Stage6Phase::NotStarted;
    Stage6BossSlot                   active_boss            = Stage6BossSlot::CharlesIII;
    uint32_t                         bosses_defeated        = 0u;
    float                            player_hp              = 100.0f;
    float                            vfx_gauge              = 100.0f;
    uint32_t                         v_points               = 0u;
    uint32_t                         cheeseburgers_collected = 0u;
    uint32_t                         v_films_collected      = 0u;
    bool                             cheeseburger_available = false;
    bool                             v_film_available       = false;
    bool                             dark_alastor_triggered = false;
    bool                             dark_alastor_defeated  = false;
    std::array<Stage6BossRecord, 6u> roster{};
};

class VjDecompStage6Gauntlet {
public:
    static constexpr uint32_t kMainGauntletCount = 5u;

    VjDecompStage6Gauntlet() noexcept = default;

    void reset() noexcept;
    bool start_gauntlet(bool enable_dark_alastor_bonus = false) noexcept;

    // Inflicts synthetic boss damage on player to test Cheeseburger recovery.
    void apply_player_damage(float dmg) noexcept;

    [[nodiscard]] Stage6StepSnapshot step_frame(const Stage6FrameInput& input) noexcept;

    [[nodiscard]] Stage6Phase current_phase() const noexcept { return phase_; }
    [[nodiscard]] bool is_cleared() const noexcept { return phase_ == Stage6Phase::GauntletCleared; }
    [[nodiscard]] Stage6StepSnapshot snapshot() const noexcept;

    [[nodiscard]] static std::string_view boss_slot_to_string(Stage6BossSlot slot) noexcept;
    [[nodiscard]] static std::string_view phase_to_string(Stage6Phase phase) noexcept;

private:
    void step_boss_fight(const Stage6FrameInput& input, bool is_bonus) noexcept;
    void step_inter_round_recovery(const Stage6FrameInput& input) noexcept;

    uint64_t                         frame_index_             = 0ull;
    Stage6Phase                      phase_                   = Stage6Phase::NotStarted;
    uint8_t                          active_index_            = 0u;
    uint32_t                         bosses_defeated_         = 0u;
    float                            player_hp_               = 100.0f;
    float                            vfx_gauge_               = 100.0f;
    uint32_t                         v_points_                = 0u;
    uint32_t                         cheeseburgers_collected_ = 0u;
    uint32_t                         v_films_collected_       = 0u;
    bool                             cheeseburger_available_  = false;
    bool                             v_film_available_        = false;
    bool                             dark_alastor_enabled_    = false;
    bool                             dark_alastor_triggered_  = false;
    bool                             dark_alastor_defeated_   = false;
    std::array<Stage6BossRecord, 6u> roster_{};
};

} // namespace vj::decompiled
