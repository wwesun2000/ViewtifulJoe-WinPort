#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Episode 4 (Escape):
// Prison Searchlight Freeze, Laser Timing Switches, Six Machine & Another Joe
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Stage4* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp, vj_decomp_boss_ai_act2.hpp, and vj_decomp_stage_gimmicks.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class Stage4Beat : uint8_t {
    NotStarted             = 0u,
    PrisonSearchlightBlock = 1u,
    ElectricLaserSwitches  = 2u,
    SixMachinePrisonEscape = 3u,
    AnotherJoeRooftopDuel  = 4u,
    EpisodeCleared         = 5u
};

struct Stage4FrameInput {
    bool slow_active       = false;
    bool mach_speed_active = false;
    bool zoom_active       = false;
    bool strike_pressed    = false;
    bool dodge_pressed     = false;
    bool advance_move      = false;
    bool trigger_switch    = false;
};

struct Stage4SearchlightState {
    float    sweep_angle_deg  = 0.0f;
    bool     frozen_by_slow   = false;
    float    corridor_progress = 0.0f; // 0..100
    uint32_t alarm_triggers   = 0u;
    bool     bypassed         = false;
};

struct Stage4LaserGateState {
    uint32_t switches_hit     = 0u; // 3 required within timer window
    uint32_t sync_timer_frames = 0u;
    bool     gates_synced     = false;
};

struct Stage4PrisonEscapeState {
    float    escape_distance  = 0.0f; // 0..800
    uint32_t turrets_cleared  = 0u;
    bool     escaped          = false;
};

struct Stage4AnotherJoeState {
    bool     engaged          = false;
    float    hp               = 600.0f;
    float    max_hp           = 600.0f;
    uint8_t  phase            = 1u; // 1 = clone duel, 2 = airstrike/enraged
    bool     clones_active    = true;
    uint32_t vfx_counters     = 0u;
    bool     defeated         = false;
};

struct Stage4StepSnapshot {
    uint64_t                frame_index  = 0ull;
    Stage4Beat              beat         = Stage4Beat::NotStarted;
    uint32_t                v_points     = 0u;
    uint32_t                damage_taken = 0u;
    Stage4SearchlightState  searchlight{};
    Stage4LaserGateState    laser_gate{};
    Stage4PrisonEscapeState escape_run{};
    Stage4AnotherJoeState   another_joe{};
};

class VjDecompStage4Escape {
public:
    static constexpr uint32_t kRequiredLaserSwitches = 3u;
    static constexpr uint32_t kLaserSyncWindowFrames = 8u;
    static constexpr float    kEscapeTargetDistance  = 800.0f;

    VjDecompStage4Escape() noexcept = default;

    void reset() noexcept;
    bool start_episode() noexcept;

    [[nodiscard]] Stage4StepSnapshot step_frame(const Stage4FrameInput& input) noexcept;

    [[nodiscard]] Stage4Beat current_beat() const noexcept { return beat_; }
    [[nodiscard]] bool is_cleared() const noexcept { return beat_ == Stage4Beat::EpisodeCleared; }
    [[nodiscard]] Stage4StepSnapshot snapshot() const noexcept;
    [[nodiscard]] static std::string_view beat_to_string(Stage4Beat beat) noexcept;

private:
    void step_searchlight(const Stage4FrameInput& input) noexcept;
    void step_laser_switches(const Stage4FrameInput& input) noexcept;
    void step_prison_escape(const Stage4FrameInput& input) noexcept;
    void step_another_joe(const Stage4FrameInput& input) noexcept;

    uint64_t                frame_index_  = 0ull;
    Stage4Beat              beat_         = Stage4Beat::NotStarted;
    uint32_t                v_points_     = 0u;
    uint32_t                damage_taken_ = 0u;
    Stage4SearchlightState  searchlight_{};
    Stage4LaserGateState    laser_gate_{};
    Stage4PrisonEscapeState escape_run_{};
    Stage4AnotherJoeState   another_joe_{};
};

} // namespace vj::decompiled
