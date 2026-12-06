#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Boss AI Act 2 (Episode 4/5/7)
// Another Joe, Fire Leo & King Blue Multi-Phase Encounter State Machines
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct BossAct2* identifiers to coexist cleanly with
// vj_decomp_abi_types.hpp, vj_decomp_stage_fsm.hpp, and vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include <array>
#include <cstdint>

namespace vj::decompiled {

inline constexpr uint32_t kBossAct2CloneSlotCount  = 4u;
inline constexpr uint32_t kBossAct2FireLeoMaxRings = 5u;

enum class BossAct2Kind : uint8_t {
    AnotherJoe = 0u, // Episode 4: Shadow clone decoys & Six Cannon lock-on
    FireLeo    = 1u, // Episode 5: 5-ring flame armor peelable via Mach Speed / Slow dodge counter
    KingBlue   = 2u  // Episode 7: Homing lightning barrier & Phase 1->2 cockpit shield break
};

enum class BossAct2Difficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

enum class BossAct2Phase : uint8_t {
    Idle            = 0u,
    Telegraph       = 1u,
    Attack          = 2u,
    ArmorProtected  = 3u,
    CockpitExposed  = 4u,
    Stunned         = 5u,
    Defeated        = 6u
};

struct BossAct2VfxInput {
    bool     slow_active       = false;
    bool     mach_speed_active = false;
    bool     zoom_active       = false;
    bool     perfect_dodge     = false;
    bool     attack_strike     = false;
    uint32_t target_clone_slot = 0u; // 0..3 for Another Joe clone identification
};

struct BossAct2StateSnapshot {
    BossAct2Kind       boss                   = BossAct2Kind::AnotherJoe;
    BossAct2Difficulty difficulty             = BossAct2Difficulty::Adult;
    BossAct2Phase      phase                  = BossAct2Phase::Idle;
    uint8_t            encounter_stage        = 1u; // Phase 1 vs Phase 2 (e.g., King Blue)
    int32_t            current_hp             = 500;
    int32_t            max_hp                 = 500;
    uint32_t           active_clone_count     = 0u;
    uint32_t           real_clone_slot        = 0u;
    bool               six_cannon_locked      = false;
    uint32_t           flame_rings_remaining  = 0u; // Fire Leo 0..5
    bool               magma_burst_active     = false;
    bool               lightning_barrier_up   = false;
    int32_t            cockpit_shield_hp      = 0;
    bool               cockpit_vulnerable     = false;
    uint32_t           stun_frames_left       = 0u;
    uint64_t           total_frames           = 0ull;
    int32_t            last_damage_taken      = 0;
};

class VjBossAiAct2Model {
public:
    VjBossAiAct2Model() noexcept = default;

    void init_encounter(BossAct2Kind boss, BossAct2Difficulty difficulty) noexcept;

    // Steps encounter by 1 frame (60 Hz).
    BossAct2StateSnapshot step_frame(const BossAct2VfxInput& vfx) noexcept;

    // Applies player attack with boss-specific armor/clone/cockpit rules.
    int32_t apply_player_hit(int32_t base_damage, const BossAct2VfxInput& vfx) noexcept;

    // Deterministic encounter triggers for choreography & verification.
    bool summon_another_joe_clones(uint32_t real_slot) noexcept;
    bool trigger_six_cannon_lock() noexcept;
    bool trigger_fire_leo_magma_burst() noexcept;
    bool raise_king_blue_lightning_barrier() noexcept;

    [[nodiscard]] bool is_real_clone_slot(uint32_t slot) const noexcept;
    [[nodiscard]] bool is_defeated() const noexcept { return phase_ == BossAct2Phase::Defeated; }
    [[nodiscard]] BossAct2StateSnapshot snapshot() const noexcept;

private:
    void enter_stun(uint32_t frames) noexcept;
    void check_phase_transitions() noexcept;

    BossAct2Kind       boss_                  = BossAct2Kind::AnotherJoe;
    BossAct2Difficulty difficulty_            = BossAct2Difficulty::Adult;
    BossAct2Phase      phase_                 = BossAct2Phase::Idle;
    uint8_t            encounter_stage_       = 1u;
    int32_t            current_hp_            = 500;
    int32_t            max_hp_                = 500;

    // Another Joe state
    uint32_t           active_clone_count_    = 0u;
    uint32_t           real_clone_slot_       = 0u;
    bool               six_cannon_locked_     = false;

    // Fire Leo state
    uint32_t           flame_rings_remaining_ = 0u;
    bool               magma_burst_active_    = false;

    // King Blue state
    bool               lightning_barrier_up_  = false;
    int32_t            cockpit_shield_hp_     = 0;
    bool               cockpit_vulnerable_    = false;

    uint32_t           stun_frames_left_      = 0u;
    uint64_t           total_frames_          = 0ull;
    int32_t            last_damage_taken_     = 0;
};

} // namespace vj::decompiled
