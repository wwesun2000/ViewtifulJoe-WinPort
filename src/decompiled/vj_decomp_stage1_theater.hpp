#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Episode 1 (Theater & City):
// Captain Blue Tutorial Gate, Six Machine Tunnel & Giant Chopper Boss
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Stage1* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp, vj_decomp_stage_gimmicks.hpp, and vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class Stage1Beat : uint8_t {
    NotStarted              = 0u,
    MovieTheaterEntry       = 1u,
    CaptainBlueTutorialGate = 2u,
    CitySixMachineTunnel    = 3u,
    ChopperBossEncounter    = 4u,
    EpisodeCleared          = 5u
};

enum class Stage1ClearGrade : uint8_t {
    D        = 0u,
    C        = 1u,
    B        = 2u,
    A        = 3u,
    V        = 4u,
    RainbowV = 5u
};

struct Stage1FrameInput {
    bool  slow_active       = false;
    bool  mach_speed_active = false;
    bool  zoom_active       = false;
    bool  strike_pressed    = false;
    bool  dodge_pressed     = false;
    bool  fire_cannon       = false;
    bool  fire_missile      = false;
    float move_y            = 0.0f; // [-1.0 .. 1.0] for Six Machine altitude
};

struct Stage1TutorialGateState {
    bool     captain_blue_prompted = false;
    uint32_t slow_hold_frames      = 0u;
    uint32_t slow_strikes_landed   = 0u;
    bool     gate_unlocked         = false;
};

struct Stage1SixMachineTunnelState {
    bool     launched              = false;
    float    altitude              = 0.0f;  // [-10.0 .. +10.0]
    float    tunnel_distance       = 0.0f;  // Reaches 1000.0f to exit tunnel
    uint32_t obstacles_cleared     = 0u;
    uint32_t tunnel_hits_taken     = 0u;
    uint32_t missiles_fired        = 0u;
    bool     tunnel_completed      = false;
};

struct Stage1ChopperBossState {
    bool     engaged               = false;
    float    hp                    = 400.0f;
    float    max_hp                = 400.0f;
    float    rotor_altitude        = 100.0f; // Drops to <= 25.0f under Slow to expose hull
    bool     exposed_for_counter   = false;
    bool     missile_volley_active = false;
    uint32_t slow_counters_landed  = 0u;
    uint32_t phases_cleared        = 0u;
    bool     defeated              = false;
};

struct Stage1ClearRating {
    Stage1ClearGrade time_grade    = Stage1ClearGrade::D;
    Stage1ClearGrade defense_grade = Stage1ClearGrade::D;
    Stage1ClearGrade vpoints_grade = Stage1ClearGrade::D;
    Stage1ClearGrade overall_grade = Stage1ClearGrade::D;
    uint32_t         clear_seconds = 0u;
    uint32_t         damage_taken  = 0u;
    uint32_t         v_points      = 0u;
    uint32_t         slow_counters = 0u;
};

struct Stage1StepSnapshot {
    uint64_t                    frame_index = 0ull;
    Stage1Beat                  beat        = Stage1Beat::NotStarted;
    uint32_t                    v_points    = 0u;
    uint32_t                    damage_taken = 0u;
    Stage1TutorialGateState     tutorial_gate{};
    Stage1SixMachineTunnelState six_machine{};
    Stage1ChopperBossState      chopper{};
    Stage1ClearRating           rating{};
};

class VjDecompStage1Theater {
public:
    static constexpr float    kTunnelTargetDistance   = 1000.0f;
    static constexpr uint32_t kTutorialSlowFramesReq  = 6u;
    static constexpr uint32_t kTutorialStrikesReq     = 2u;
    static constexpr float    kChopperExposedCeiling  = 25.0f;
    static constexpr uint32_t kParClearSeconds        = 300u;
    static constexpr uint32_t kParVPoints             = 3500u;

    VjDecompStage1Theater() noexcept = default;

    void reset() noexcept;
    bool start_episode() noexcept;

    // Advances one 60Hz deterministic simulation frame through Episode 1 beats.
    [[nodiscard]] Stage1StepSnapshot step_frame(const Stage1FrameInput& input) noexcept;

    // Triggers an incoming Chopper missile volley (counterable via Slow + strike).
    void trigger_chopper_missile_volley() noexcept;

    [[nodiscard]] Stage1Beat current_beat() const noexcept { return beat_; }
    [[nodiscard]] bool is_cleared() const noexcept { return beat_ == Stage1Beat::EpisodeCleared; }
    [[nodiscard]] Stage1StepSnapshot snapshot() const noexcept;
    [[nodiscard]] const Stage1ClearRating& clear_rating() const noexcept { return rating_; }

    [[nodiscard]] static std::string_view beat_to_string(Stage1Beat beat) noexcept;
    [[nodiscard]] static std::string_view grade_to_string(Stage1ClearGrade grade) noexcept;

private:
    void step_movie_theater_entry(const Stage1FrameInput& input) noexcept;
    void step_captain_blue_gate(const Stage1FrameInput& input) noexcept;
    void step_six_machine_tunnel(const Stage1FrameInput& input) noexcept;
    void step_chopper_boss(const Stage1FrameInput& input) noexcept;
    void finalize_clear_rating() noexcept;

    uint64_t                    frame_index_     = 0ull;
    uint32_t                    theater_frames_  = 0u;
    Stage1Beat                  beat_            = Stage1Beat::NotStarted;
    uint32_t                    v_points_        = 0u;
    uint32_t                    damage_taken_    = 0u;
    Stage1TutorialGateState     tutorial_gate_{};
    Stage1SixMachineTunnelState six_machine_{};
    Stage1ChopperBossState      chopper_{};
    Stage1ClearRating           rating_{};
};

} // namespace vj::decompiled
