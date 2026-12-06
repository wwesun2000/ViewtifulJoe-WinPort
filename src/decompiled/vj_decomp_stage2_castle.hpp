#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Episode 2 (Red Hot):
// Castle Drawbridge Slow Gear, Mach Fireplaces, Spike-Ceiling Lift & Charles III
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Stage2* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp, vj_decomp_boss_ai_act1.hpp, and vj_decomp_stage_gimmicks.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class Stage2Beat : uint8_t {
    NotStarted            = 0u,
    DrawbridgeGearPuzzle  = 1u,
    MachFireplaceHall     = 2u,
    SpikeCeilingLift      = 3u,
    CharlesIIIBoss        = 4u,
    SilviaRescueScene     = 5u,
    EpisodeCleared        = 6u
};

struct Stage2FrameInput {
    bool slow_active       = false;
    bool mach_speed_active = false;
    bool zoom_active       = false;
    bool strike_pressed    = false;
    bool dodge_pressed     = false;
    bool jump_pressed      = false;
};

struct Stage2DrawbridgeState {
    float gear_tension   = 0.0f; // 0..100 under Slow
    bool  bridge_lowered = false;
};

struct Stage2FireplacePuzzleState {
    uint32_t ignited_count = 0u; // 3 fireplaces required
    float    current_heat  = 0.0f;
    bool     hall_unlocked = false;
};

struct Stage2SpikeLiftState {
    float platform_height  = 0.0f; // 0..100 to clear chamber
    float ceiling_distance = 50.0f;
    uint32_t hazard_hits   = 0u;
    bool  chamber_cleared  = false;
};

struct Stage2CharlesBossState {
    bool     engaged             = false;
    float    hp                  = 500.0f;
    float    max_hp              = 500.0f;
    bool     hanging_on_ceiling  = true;
    bool     sonic_attack_active = false;
    uint32_t vfx_counters_landed = 0u;
    bool     defeated            = false;
};

struct Stage2StepSnapshot {
    uint64_t                   frame_index     = 0ull;
    Stage2Beat                 beat            = Stage2Beat::NotStarted;
    uint32_t                   v_points        = 0u;
    uint32_t                   damage_taken    = 0u;
    bool                       silvia_rescued  = false;
    Stage2DrawbridgeState      drawbridge{};
    Stage2FireplacePuzzleState fireplaces{};
    Stage2SpikeLiftState       spike_lift{};
    Stage2CharlesBossState     charles{};
};

class VjDecompStage2Castle {
public:
    static constexpr uint32_t kRequiredFireplaces = 3u;

    VjDecompStage2Castle() noexcept = default;

    void reset() noexcept;
    bool start_episode() noexcept;

    [[nodiscard]] Stage2StepSnapshot step_frame(const Stage2FrameInput& input) noexcept;
    void trigger_charles_sonic_wave() noexcept;

    [[nodiscard]] Stage2Beat current_beat() const noexcept { return beat_; }
    [[nodiscard]] bool is_cleared() const noexcept { return beat_ == Stage2Beat::EpisodeCleared; }
    [[nodiscard]] Stage2StepSnapshot snapshot() const noexcept;
    [[nodiscard]] static std::string_view beat_to_string(Stage2Beat beat) noexcept;

private:
    void step_drawbridge(const Stage2FrameInput& input) noexcept;
    void step_fireplaces(const Stage2FrameInput& input) noexcept;
    void step_spike_lift(const Stage2FrameInput& input) noexcept;
    void step_charles_boss(const Stage2FrameInput& input) noexcept;
    void step_silvia_rescue(const Stage2FrameInput& input) noexcept;

    uint64_t                   frame_index_    = 0ull;
    uint32_t                   rescue_frames_  = 0u;
    Stage2Beat                 beat_           = Stage2Beat::NotStarted;
    uint32_t                   v_points_       = 0u;
    uint32_t                   damage_taken_   = 0u;
    bool                       silvia_rescued_ = false;
    Stage2DrawbridgeState      drawbridge_{};
    Stage2FireplacePuzzleState fireplaces_{};
    Stage2SpikeLiftState       spike_lift_{};
    Stage2CharlesBossState     charles_{};
};

} // namespace vj::decompiled
