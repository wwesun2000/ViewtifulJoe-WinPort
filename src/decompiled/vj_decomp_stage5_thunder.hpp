#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Episode 5 (Thunderboy):
// Vertical Elevator Wave Brawls, Counterweight Pulley, Rocket Fuse & Fire Leo
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Stage5* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp, vj_decomp_boss_ai_act2.hpp, and vj_decomp_stage_gimmicks.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class Stage5Beat : uint8_t {
    NotStarted            = 0u,
    VerticalElevatorShaft = 1u,
    CounterweightPulley   = 2u,
    RocketFuseIgnition    = 3u,
    FireLeoCalderaArena   = 4u,
    EpisodeCleared        = 5u
};

struct Stage5FrameInput {
    bool slow_active       = false;
    bool mach_speed_active = false;
    bool zoom_active       = false;
    bool strike_pressed    = false;
    bool dodge_pressed     = false;
    bool jump_pressed      = false;
};

struct Stage5ElevatorState {
    uint32_t current_floor        = 1u; // 1..3
    uint32_t floors_cleared       = 0u;
    uint32_t wave_enemies_left    = 3u;
    bool     shaft_cleared        = false;
};

struct Stage5PulleyState {
    float counterweight_drop = 0.0f; // 0..100 under Slow
    bool  pulley_locked      = false;
};

struct Stage5RocketFuseState {
    float fuse_heat       = 0.0f; // 0..100 under Mach Speed + strike
    bool  rocket_launched = false;
};

struct Stage5FireLeoArenaState {
    bool     engaged             = false;
    float    hp                  = 700.0f;
    float    max_hp              = 700.0f;
    bool     flame_shield_active = true;
    bool     lava_surge_active   = false;
    uint32_t shield_breaks       = 0u;
    bool     defeated            = false;
};

struct Stage5StepSnapshot {
    uint64_t                frame_index  = 0ull;
    Stage5Beat              beat         = Stage5Beat::NotStarted;
    uint32_t                v_points     = 0u;
    uint32_t                damage_taken = 0u;
    Stage5ElevatorState     elevator{};
    Stage5PulleyState       pulley{};
    Stage5RocketFuseState   rocket_fuse{};
    Stage5FireLeoArenaState fire_leo{};
};

class VjDecompStage5Thunder {
public:
    static constexpr uint32_t kTotalElevatorFloors = 3u;

    VjDecompStage5Thunder() noexcept = default;

    void reset() noexcept;
    bool start_episode() noexcept;

    [[nodiscard]] Stage5StepSnapshot step_frame(const Stage5FrameInput& input) noexcept;
    void trigger_caldera_lava_surge() noexcept;

    [[nodiscard]] Stage5Beat current_beat() const noexcept { return beat_; }
    [[nodiscard]] bool is_cleared() const noexcept { return beat_ == Stage5Beat::EpisodeCleared; }
    [[nodiscard]] Stage5StepSnapshot snapshot() const noexcept;
    [[nodiscard]] static std::string_view beat_to_string(Stage5Beat beat) noexcept;

private:
    void step_elevator(const Stage5FrameInput& input) noexcept;
    void step_pulley(const Stage5FrameInput& input) noexcept;
    void step_rocket_fuse(const Stage5FrameInput& input) noexcept;
    void step_fire_leo(const Stage5FrameInput& input) noexcept;

    uint64_t                frame_index_  = 0ull;
    Stage5Beat              beat_         = Stage5Beat::NotStarted;
    uint32_t                v_points_     = 0u;
    uint32_t                damage_taken_ = 0u;
    Stage5ElevatorState     elevator_{};
    Stage5PulleyState       pulley_{};
    Stage5RocketFuseState   rocket_fuse_{};
    Stage5FireLeoArenaState fire_leo_{};
};

} // namespace vj::decompiled
