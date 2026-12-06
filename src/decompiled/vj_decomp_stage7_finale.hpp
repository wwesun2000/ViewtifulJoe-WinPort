#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Episode 7 (Final Battle):
// Orbital Space Elevator, Omni-Six Space Mech, King Blue & Post-Campaign Unlocks
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Stage7* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp, vj_decomp_boss_ai_act2.hpp, and vj_decomp_unlocks_and_extras.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

inline constexpr uint32_t kStage7UnlockVRatedBit      = 0x01u;
inline constexpr uint32_t kStage7UnlockUltraVRatedBit = 0x02u;

enum class Stage7Beat : uint8_t {
    NotStarted          = 0u,
    OrbitalSpaceElevator = 1u,
    OmniSixSpaceMech    = 2u,
    KingBlueFinale      = 3u,
    CampaignEnding      = 4u
};

enum class Stage7Difficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

struct Stage7FrameInput {
    bool slow_active          = false;
    bool mach_speed_active    = false;
    bool zoom_active          = false;
    bool strike_pressed       = false;
    bool dodge_pressed        = false;
    bool transform_six_majin  = false;
};

struct Stage7OrbitalElevatorState {
    float altitude_km   = 0.0f; // Reaches 100.0f
    bool  orbit_reached = false;
};

struct Stage7OmniSixMechState {
    bool     engaged             = false;
    bool     six_majin_active    = false;
    float    hp                  = 600.0f;
    float    max_hp              = 600.0f;
    bool     barrage_active      = false;
    uint32_t barrages_countered  = 0u;
    bool     defeated            = false;
};

struct Stage7KingBlueState {
    bool     engaged                  = false;
    float    hp                       = 750.0f;
    float    max_hp                   = 750.0f;
    bool     lightning_shield_active  = true;
    bool     lightning_bolt_active    = false;
    uint32_t shield_breaks            = 0u;
    bool     defeated                 = false;
};

struct Stage7UnlockPropagation {
    uint32_t difficulty_unlock_flags = 0u;
    bool     v_rated_unlocked        = false;
    bool     ultra_v_rated_unlocked  = false;
    bool     silvia_unlocked         = false;
    bool     alastor_unlocked        = false;
    bool     super_joe_unlocked      = false;
};

struct Stage7StepSnapshot {
    uint64_t                   frame_index  = 0ull;
    Stage7Beat                 beat         = Stage7Beat::NotStarted;
    Stage7Difficulty           difficulty   = Stage7Difficulty::Adult;
    uint32_t                   v_points     = 0u;
    uint32_t                   damage_taken = 0u;
    Stage7OrbitalElevatorState elevator{};
    Stage7OmniSixMechState     omni_six{};
    Stage7KingBlueState        king_blue{};
    Stage7UnlockPropagation    unlocks{};
};

class VjDecompStage7Finale {
public:
    VjDecompStage7Finale() noexcept = default;

    void reset() noexcept;
    bool start_finale(
        Stage7Difficulty difficulty,
        uint32_t existing_unlock_flags = 0u
    ) noexcept;

    [[nodiscard]] Stage7StepSnapshot step_frame(const Stage7FrameInput& input) noexcept;
    void trigger_omni_six_barrage() noexcept;
    void trigger_king_blue_lightning() noexcept;

    [[nodiscard]] Stage7Beat current_beat() const noexcept { return beat_; }
    [[nodiscard]] bool is_campaign_complete() const noexcept { return beat_ == Stage7Beat::CampaignEnding; }
    [[nodiscard]] Stage7StepSnapshot snapshot() const noexcept;
    [[nodiscard]] const Stage7UnlockPropagation& unlock_propagation() const noexcept { return unlocks_; }
    [[nodiscard]] static std::string_view beat_to_string(Stage7Beat beat) noexcept;

private:
    void step_orbital_elevator(const Stage7FrameInput& input) noexcept;
    void step_omni_six(const Stage7FrameInput& input) noexcept;
    void step_king_blue(const Stage7FrameInput& input) noexcept;
    void propagate_post_campaign_unlocks() noexcept;

    uint64_t                   frame_index_  = 0ull;
    Stage7Beat                 beat_         = Stage7Beat::NotStarted;
    Stage7Difficulty           difficulty_   = Stage7Difficulty::Adult;
    uint32_t                   v_points_     = 0u;
    uint32_t                   damage_taken_ = 0u;
    Stage7OrbitalElevatorState elevator_{};
    Stage7OmniSixMechState     omni_six_{};
    Stage7KingBlueState        king_blue_{};
    Stage7UnlockPropagation    unlocks_{};
};

} // namespace vj::decompiled
