#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Episode 3 (Undersea):
// Hull Pressure, Slow Oxygen Depletion, Hulk Ambush & Gran Bruce Arena
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct Stage3* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp, vj_decomp_boss_ai_act1.hpp, and vj_decomp_stage_gimmicks.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class Stage3Beat : uint8_t {
    NotStarted          = 0u,
    SubmarineFloodDeck  = 1u,
    HulkCorridorAmbush  = 2u,
    GranBruceBossArena  = 3u,
    EpisodeCleared      = 4u
};

struct Stage3FrameInput {
    bool slow_active         = false;
    bool mach_speed_active   = false;
    bool zoom_active         = false;
    bool strike_pressed      = false;
    bool dodge_pressed       = false;
    bool collect_air_bubble  = false;
    bool seal_bulkhead_input = false;
};

struct Stage3OxygenState {
    float    air_gauge        = 100.0f; // 0..100
    float    last_drain_rate  = 0.0f;
    uint32_t bubbles_collected = 0u;
    uint32_t suffocation_ticks = 0u;
};

struct Stage3FloodDeckState {
    float    hull_pressure_bar = 1.0f;
    uint32_t bulkheads_sealed  = 0u; // 2 required
    bool     lockout_cleared   = false;
};

struct Stage3HulkAmbushState {
    bool     engaged  = false;
    float    hp       = 200.0f;
    bool     defeated = false;
};

struct Stage3GranBruceState {
    bool     engaged           = false;
    float    hp                = 550.0f;
    float    max_hp            = 550.0f;
    bool     mine_available    = false;
    uint32_t mine_counters     = 0u;
    bool     defeated          = false;
};

struct Stage3StepSnapshot {
    uint64_t             frame_index  = 0ull;
    Stage3Beat           beat         = Stage3Beat::NotStarted;
    uint32_t             v_points     = 0u;
    uint32_t             damage_taken = 0u;
    Stage3OxygenState    oxygen{};
    Stage3FloodDeckState flood_deck{};
    Stage3HulkAmbushState hulk{};
    Stage3GranBruceState gran_bruce{};
};

class VjDecompStage3Undersea {
public:
    static constexpr float    kNormalOxygenDrainPerFrame = 2.0f;
    static constexpr float    kSlowOxygenDrainPerFrame   = 0.5f;
    static constexpr float    kBubbleAirRefill           = 35.0f;
    static constexpr uint32_t kRequiredBulkheads         = 2u;

    VjDecompStage3Undersea() noexcept = default;

    void reset() noexcept;
    bool start_episode() noexcept;

    [[nodiscard]] Stage3StepSnapshot step_frame(const Stage3FrameInput& input) noexcept;
    void spawn_gran_bruce_mine() noexcept;

    [[nodiscard]] Stage3Beat current_beat() const noexcept { return beat_; }
    [[nodiscard]] bool is_cleared() const noexcept { return beat_ == Stage3Beat::EpisodeCleared; }
    [[nodiscard]] Stage3StepSnapshot snapshot() const noexcept;
    [[nodiscard]] static std::string_view beat_to_string(Stage3Beat beat) noexcept;

private:
    void step_oxygen(const Stage3FrameInput& input) noexcept;
    void step_flood_deck(const Stage3FrameInput& input) noexcept;
    void step_hulk_ambush(const Stage3FrameInput& input) noexcept;
    void step_gran_bruce(const Stage3FrameInput& input) noexcept;

    uint64_t              frame_index_  = 0ull;
    Stage3Beat            beat_         = Stage3Beat::NotStarted;
    uint32_t              v_points_     = 0u;
    uint32_t              damage_taken_ = 0u;
    Stage3OxygenState     oxygen_{};
    Stage3FloodDeckState  flood_deck_{};
    Stage3HulkAmbushState hulk_{};
    Stage3GranBruceState  gran_bruce_{};
};

} // namespace vj::decompiled
