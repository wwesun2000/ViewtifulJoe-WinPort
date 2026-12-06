#pragma once

// ============================================================================
// Viewtiful Joe WinPort — 10-Frame Fighting-Game Input Buffer,
// Red Hot One Hundred Flurry Mash Cadence & Slow-Dodge Grace Solver
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct InputBuf* identifiers to coexist cleanly with
// vj_decomp_player_combat_moves.hpp and vj_si_pad_controller.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

#include "runtime/vj_si_pad_controller.hpp"
#include "decompiled/vj_decomp_player_combat_moves.hpp"

namespace vj::decompiled {

inline constexpr size_t   kInputBufWindowFrames         = 10u;
inline constexpr uint32_t kInputBufBitZoom              = 0x0010u;
inline constexpr uint32_t kInputBufBitMach              = 0x0020u;
inline constexpr uint32_t kInputBufBitSlow              = 0x0040u;
inline constexpr uint32_t kInputBufBitPunch             = 0x0100u;
inline constexpr uint32_t kInputBufBitKick              = 0x0200u;
inline constexpr uint32_t kInputBufBitJump              = 0x0400u;
inline constexpr uint32_t kInputBufBitDodgeHigh         = 0x0800u;
inline constexpr uint32_t kInputBufBitDodgeLow          = 0x1000u;

enum class InputBufCommand : uint8_t {
    None      = 0u,
    Punch     = 1u,
    Kick      = 2u,
    Jump      = 3u,
    VfxCancel = 4u,
    DodgeHigh = 5u,
    DodgeLow  = 6u
};

struct InputBufConfig {
    uint16_t buffer_lifetime_frames       = 10u;
    uint16_t mash_window_frames           = 30u; // 0.5s at 60 Hz
    uint16_t mash_tier1_presses           = 4u;  // >= 8 presses/sec
    uint16_t mash_tier2_presses           = 7u;  // >= 14 presses/sec
    uint16_t base_dodge_grace_frames      = 8u;
    uint16_t base_counter_grace_frames    = 18u;
    uint16_t slow_counter_grace_bonus     = 18u; // Doubled counter grace under Slow
};

struct InputBufEntry {
    uint64_t        captured_frame = 0ull;
    uint32_t        raw_trig_mask  = 0u;
    InputBufCommand command        = InputBufCommand::None;
    bool            vfx_slow_held  = false;
    bool            vfx_mach_held  = false;
    bool            vfx_zoom_held  = false;
    bool            consumed       = false;
};

struct InputBufConsumeResult {
    bool            consumed        = false;
    InputBufCommand command         = InputBufCommand::None;
    PlayerMoveKind  resolved_move   = PlayerMoveKind::Idle;
    uint16_t        input_age_frames = 0u;
};

struct InputBufMashStatus {
    uint32_t recent_press_count   = 0u;
    float    presses_per_second   = 0.0f;
    uint8_t  acceleration_tier    = 0u; // 0 = normal, 1 = accelerated, 2 = Red Hot overdrive
    float    flurry_speed_scale   = 1.0f;
    uint32_t bonus_flurry_hits    = 0u;
    bool     threshold_reached    = false;
};

struct InputBufGraceSnapshot {
    uint64_t           current_frame              = 0ull;
    size_t             buffered_pending_count     = 0u;
    uint64_t           total_inputs_buffered      = 0ull;
    uint64_t           total_inputs_consumed      = 0ull;
    uint64_t           total_inputs_expired       = 0ull;
    uint16_t           dodge_grace_frames_left    = 0u;
    uint16_t           counter_grace_frames_left  = 0u;
    bool               dodge_grace_active         = false;
    bool               counter_grace_active       = false;
    InputBufMashStatus mash{};
};

class VjDecompInputBufferGrace {
public:
    VjDecompInputBufferGrace() noexcept = default;
    explicit VjDecompInputBufferGrace(const InputBufConfig& config) noexcept;

    void reset() noexcept;
    void set_config(const InputBufConfig& config) noexcept;
    [[nodiscard]] const InputBufConfig& config() const noexcept { return config_; }

    // Advances the 60 Hz frame clock, prunes expired circular-buffer entries and grace windows,
    // and ingests new pad edges (held/trig) from SiPadCtrlEdgeState.
    void push_frame_edges(const vj::runtime::SiPadCtrlEdgeState& edges) noexcept;

    // Convenience overload for direct bitmask testing.
    void push_frame_masks(uint32_t held_mask, uint32_t trig_mask) noexcept;

    // Attempts to consume the oldest unexpired buffered command compatible with current move/cancel state.
    [[nodiscard]] InputBufConsumeResult try_consume_cancel(
        const PlayerMoveStateSnapshot& move_state,
        const PlayerMoveVfxContext& vfx_ctx,
        const PlayerMoveUnlockRanks& unlocks
    ) noexcept;

    // Explicitly consume a specific command kind if present and unexpired in the 10-frame buffer.
    [[nodiscard]] InputBufConsumeResult try_consume_command(InputBufCommand target_cmd) noexcept;

    // Opens a dodge-window grace period (e.g. when enemy attack enters impact frames).
    void open_dodge_grace(bool slow_active) noexcept;

    // Attempts to claim dodge grace with a directional dodge; on success opens the Slow-scaled counter grace window.
    bool try_trigger_dodge_counter(bool slow_active) noexcept;

    // Consumes an active counter-attack grace window if open.
    bool consume_counter_grace() noexcept;

    [[nodiscard]] InputBufMashStatus evaluate_mash_status() const noexcept;
    [[nodiscard]] InputBufGraceSnapshot snapshot() const noexcept;
    [[nodiscard]] size_t pending_count() const noexcept;

private:
    void advance_frame_and_prune() noexcept;
    void enqueue_command(InputBufCommand cmd, uint32_t held_mask, uint32_t trig_mask) noexcept;
    void record_mash_press() noexcept;
    [[nodiscard]] static PlayerMoveKind resolve_move_for_command(
        InputBufCommand cmd,
        const PlayerMoveStateSnapshot& move_state,
        const PlayerMoveVfxContext& vfx_ctx,
        const PlayerMoveUnlockRanks& unlocks
    ) noexcept;

    static constexpr size_t kMashRingCapacity = 32u;

    InputBufConfig                                config_{};
    uint64_t                                      current_frame_             = 0ull;
    std::array<InputBufEntry, kInputBufWindowFrames> ring_{};
    size_t                                        ring_write_idx_            = 0u;
    std::array<uint64_t, kMashRingCapacity>       mash_timestamps_{};
    size_t                                        mash_write_idx_            = 0u;
    size_t                                        mash_stored_count_         = 0u;
    uint16_t                                      dodge_grace_frames_left_   = 0u;
    uint16_t                                      counter_grace_frames_left_ = 0u;
    uint64_t                                      total_inputs_buffered_     = 0ull;
    uint64_t                                      total_inputs_consumed_     = 0ull;
    uint64_t                                      total_inputs_expired_      = 0ull;
};

} // namespace vj::decompiled
