#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Player Moveset Frame-Cancel Tree,
// Air Joe, Red Hot One Hundred, Ukemi & Viewtiful Forever Solver
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct PlayerMove* identifiers to coexist cleanly with
// vj_decomp_vfx_combat_sim.hpp and vj_decomp_shop_progression.hpp.
// ============================================================================

#include <cstdint>

namespace vj::decompiled {

enum class PlayerMoveKind : uint8_t {
    Idle              = 0u,
    Punch1            = 1u,
    Punch2            = 2u,
    Punch3            = 3u,
    Kick1             = 4u,
    Kick2             = 5u,
    Kick3             = 6u,
    DoubleJump        = 7u,
    Sliding           = 8u,  // V-Watch Shop gated
    Ukemi             = 9u,  // V-Watch Shop gated (air-recovery i-frames)
    AirJoe            = 10u, // V-Watch Shop gated (aerial uppercut)
    RedHotOneHundred  = 11u, // V-Watch Shop gated (Slow+Zoom / Mach rapid flurry)
    Voomerang         = 12u, // V-Watch Shop gated
    ShockingPink      = 13u, // V-Watch Shop gated
    ViewtifulForever  = 14u  // V-Watch Shop gated (Zoom+Slow multi-target lock-on)
};

struct PlayerMoveUnlockRanks {
    uint8_t sliding_rank             = 0u;
    uint8_t ukemi_rank               = 0u;
    uint8_t air_joe_rank             = 0u;
    uint8_t red_hot_one_hundred_rank = 0u;
    uint8_t voomerang_rank           = 0u;
    uint8_t shocking_pink_rank       = 0u;
    uint8_t viewtiful_forever_rank   = 0u;
    uint8_t mach_speed_level         = 1u;
};

struct PlayerMoveVfxContext {
    bool     slow_active       = false;
    bool     mach_speed_active = false;
    bool     zoom_active       = false;
    bool     airborne          = false;
    bool     in_knockback      = false;
    uint32_t locked_targets    = 1u; // For Viewtiful Forever multi-target lock-on
};

struct PlayerMoveFrameSpec {
    uint16_t startup_frames   = 4u;
    uint16_t active_frames    = 4u;
    uint16_t recovery_frames  = 8u;
    uint16_t cancel_open_at   = 6u;
    uint16_t iframe_duration  = 0u;
    int32_t  base_damage      = 10;
    uint32_t flurry_hits      = 1u;
};

struct PlayerMoveStateSnapshot {
    PlayerMoveKind active_move        = PlayerMoveKind::Idle;
    uint16_t       move_frame         = 0u;
    uint16_t       total_move_frames  = 0u;
    uint16_t       iframes_remaining  = 0u;
    bool           in_cancel_window   = false;
    bool           air_jump_available = true;
    uint32_t       combo_chain_len    = 0u;
    uint32_t       locked_targets     = 0u;
    int32_t        last_move_damage   = 0;
    uint64_t       total_steps        = 0ull;
};

class VjDecompPlayerCombatMoves {
public:
    VjDecompPlayerCombatMoves() noexcept = default;

    void reset() noexcept;
    void set_unlock_ranks(const PlayerMoveUnlockRanks& ranks) noexcept { unlocks_ = ranks; }
    [[nodiscard]] const PlayerMoveUnlockRanks& unlock_ranks() const noexcept { return unlocks_; }

    [[nodiscard]] bool is_move_unlocked(PlayerMoveKind move) const noexcept;
    [[nodiscard]] bool can_cancel_into(PlayerMoveKind next_move, const PlayerMoveVfxContext& vfx) const noexcept;

    // Attempts to start or cancel into target move; returns false if locked or outside cancel window.
    bool request_move(PlayerMoveKind next_move, const PlayerMoveVfxContext& vfx) noexcept;

    // Steps active move frame timers and i-frames by 1 frame (60 Hz).
    PlayerMoveStateSnapshot step_frame(bool grounded) noexcept;

    [[nodiscard]] static PlayerMoveFrameSpec spec_for_move(PlayerMoveKind move) noexcept;
    [[nodiscard]] int32_t compute_move_damage(PlayerMoveKind move, const PlayerMoveVfxContext& vfx) const noexcept;
    [[nodiscard]] PlayerMoveStateSnapshot snapshot() const noexcept;

private:
    PlayerMoveUnlockRanks unlocks_{};
    PlayerMoveKind        active_move_        = PlayerMoveKind::Idle;
    uint16_t              move_frame_         = 0u;
    uint16_t              total_move_frames_  = 0u;
    uint16_t              cancel_open_frame_  = 0u;
    uint16_t              iframes_remaining_  = 0u;
    bool                  air_jump_available_ = true;
    uint32_t              combo_chain_len_    = 0u;
    uint32_t              locked_targets_     = 0u;
    int32_t               last_move_damage_   = 0;
    uint64_t              total_steps_        = 0ull;
};

} // namespace vj::decompiled
