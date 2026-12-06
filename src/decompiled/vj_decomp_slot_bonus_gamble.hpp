#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Film-Reel Crate, Slow-Controlled Slot-Machine Bonus
// & Recovery Drop Economy Model with Deterministic PRNG Replay Seeding
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct SlotGamble* identifiers to coexist cleanly with
// vj_decomp_stage_gimmicks.hpp and vj_decomp_vfx_economy.hpp.
// ============================================================================

#include <array>
#include <cstdint>
#include <string_view>

#include "vj_decomp_stage_gimmicks.hpp"
#include "vj_decomp_vfx_economy.hpp"

namespace vj::decompiled {

inline constexpr uint32_t kSlotGambleReelCount   = 3u;
inline constexpr uint32_t kSlotGambleSymbolCount = 5u;

enum class SlotGambleDifficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

enum class SlotGambleReelSymbol : uint8_t {
    VCoin          = 0u,
    Cheeseburger   = 1u,
    VFilm          = 2u,
    SkullTrap      = 3u,
    ViewtifulSeven = 4u
};

enum class SlotGambleCrateDrop : uint8_t {
    VFilm        = 0u,
    Cheeseburger = 1u,
    VCoinCluster = 2u,
    SkullTrap    = 3u
};

struct SlotGambleConfig {
    uint64_t             seed                    = 0x564A323032360046ull;
    SlotGambleDifficulty difficulty              = SlotGambleDifficulty::Adult;
    float                normal_reel_speed       = 10.0f; // symbols per second
    float                slow_reel_speed         = 2.25f; // Slow VFX reduces reel speed for precision lock
    float                normal_align_window     = 0.14f; // +/- phase units around integer symbol center
    float                slow_align_window       = 0.42f; // widened precision alignment window under Slow
};

struct SlotGambleReelState {
    bool                                               active         = false;
    uint8_t                                            locked_count   = 0u;
    bool                                               slow_assisted  = false;
    std::array<float, kSlotGambleReelCount>            phase{};
    std::array<bool, kSlotGambleReelCount>             locked{};
    std::array<SlotGambleReelSymbol, kSlotGambleReelCount> locked_symbols{};
};

struct SlotGambleReward {
    StageGimSlotOutcome outcome          = StageGimSlotOutcome::None;
    uint32_t            v_points_awarded = 0u;
    uint32_t            hearts_restored  = 0u;
    uint32_t            v_films_awarded  = 0u;
    uint32_t            hazard_damage    = 0u;
    bool                jackpot_burst    = false;
    bool                slow_assisted    = false;
};

struct SlotGambleCrateResult {
    SlotGambleCrateDrop drop             = SlotGambleCrateDrop::VCoinCluster;
    uint32_t            v_points_awarded = 0u;
    uint32_t            hearts_restored  = 0u;
    uint32_t            v_films_awarded  = 0u;
    uint32_t            hazard_damage    = 0u;
    uint64_t            prng_state_after = 0ull;
};

struct SlotGambleStats {
    uint64_t spins_started     = 0ull;
    uint64_t spins_completed   = 0ull;
    uint64_t jackpots_hit      = 0ull;
    uint64_t traps_triggered   = 0ull;
    uint64_t crates_opened     = 0ull;
    uint64_t total_v_points    = 0ull;
    uint64_t total_v_films     = 0ull;
    uint64_t total_hearts      = 0ull;
};

class VjDecompSlotBonusGamble {
public:
    VjDecompSlotBonusGamble() noexcept;
    explicit VjDecompSlotBonusGamble(const SlotGambleConfig& config) noexcept;

    void reset(const SlotGambleConfig& config) noexcept;
    void reseed(uint64_t seed) noexcept;
    void set_difficulty(SlotGambleDifficulty difficulty) noexcept { config_.difficulty = difficulty; }

    // Starts a fresh 3-reel spin using deterministic PRNG initial phase offsets.
    void start_spin() noexcept;

    // Advances unlocked reels by dt_sec; Slow VFX decelerates spin for precision stops.
    void step_reels(const StageGimVfxState& vfx, float dt_sec = 1.0f / 60.0f) noexcept;

    // Checks whether the next unlocked reel is currently inside the alignment window for `target`.
    [[nodiscard]] bool is_in_alignment_window(
        SlotGambleReelSymbol target,
        const StageGimVfxState& vfx
    ) const noexcept;

    // Locks the next unlocked reel at its current phase (or snaps to `desired` if inside alignment window).
    // Returns true if a reel was locked; when the 3rd reel locks, updates `last_reward_`.
    bool lock_next_reel(const StageGimVfxState& vfx) noexcept;
    bool lock_next_reel_with_target(SlotGambleReelSymbol desired, const StageGimVfxState& vfx) noexcept;

    // Deterministic Film-Reel Crate drop roll (introduces Skull traps in V-Rated / Ultra V-Rated).
    [[nodiscard]] SlotGambleCrateResult roll_film_reel_crate(bool player_low_health = false) noexcept;

    [[nodiscard]] const SlotGambleConfig& config() const noexcept { return config_; }
    [[nodiscard]] const SlotGambleReelState& reel_state() const noexcept { return reels_; }
    [[nodiscard]] const SlotGambleReward& last_reward() const noexcept { return last_reward_; }
    [[nodiscard]] const SlotGambleStats& stats() const noexcept { return stats_; }
    [[nodiscard]] uint64_t prng_state() const noexcept { return prng_state_; }

    [[nodiscard]] static std::string_view symbol_to_string(SlotGambleReelSymbol sym) noexcept;
    [[nodiscard]] static std::string_view crate_drop_to_string(SlotGambleCrateDrop drop) noexcept;

private:
    uint64_t next_u64() noexcept;
    uint32_t next_bounded(uint32_t bound) noexcept;
    static float wrap_phase(float p) noexcept;
    static float circular_phase_distance(float phase, float target_center) noexcept;
    static SlotGambleReelSymbol symbol_at_phase(float phase) noexcept;
    SlotGambleReward evaluate_locked_reels() noexcept;

    SlotGambleConfig    config_{};
    uint64_t            prng_state_  = 0ull;
    SlotGambleReelState reels_{};
    SlotGambleReward    last_reward_{};
    SlotGambleStats     stats_{};
};

} // namespace vj::decompiled
