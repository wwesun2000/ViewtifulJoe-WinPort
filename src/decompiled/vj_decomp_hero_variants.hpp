#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Playable Hero Variants
// (Joe, Silvia, Alastor, Captain Blue) & GVFJ08 Revival Sweet Mode Profiles
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct HeroVar* identifiers to coexist cleanly with
// vj_decomp_vfx_combat_sim.hpp, vj_decomp_stage_fsm.hpp, and vj_region_compat.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>

namespace vj::decompiled {

enum class HeroVarId : uint8_t {
    Joe         = 0u,
    Silvia      = 1u, // Replay VFX power (3x hit echo) instead of Mach Speed afterimage
    Alastor     = 2u, // Devil sword vortex + aerial dive
    CaptainBlue = 3u  // Lightning range boost + hovering mobility
};

enum class HeroVarSecondaryVfx : uint8_t {
    MachSpeed = 0u,
    Replay    = 1u // Silvia signature VFX power
};

enum class HeroVarUnlockRequirement : uint8_t {
    DefaultUnlocked  = 0u,
    ClearAdult       = 1u, // Unlocks Silvia
    ClearVRated      = 2u, // Unlocks Alastor
    ClearUltraVRated = 3u  // Unlocks Captain Blue
};

struct HeroVarProfile {
    HeroVarId                hero_id                  = HeroVarId::Joe;
    std::string_view         canonical_name           = "Joe";
    HeroVarSecondaryVfx      secondary_vfx            = HeroVarSecondaryVfx::MachSpeed;
    HeroVarUnlockRequirement unlock_req               = HeroVarUnlockRequirement::DefaultUnlocked;
    float                    melee_damage_mult        = 1.00f;
    float                    incoming_damage_mult     = 1.00f; // Silvia takes 2x damage on vanilla rules
    float                    attack_range_mult        = 1.00f;
    float                    vfx_drain_mult           = 1.00f;
    float                    vfx_recharge_mult        = 1.00f;
    uint8_t                  replay_echo_hits         = 1u;    // 3x for Silvia under Replay
    bool                     has_vortex_and_air_dive  = false; // Alastor
    bool                     has_lightning_boost      = false; // Captain Blue
};

struct HeroVarSweetModeState {
    bool     enabled                   = false;
    bool     revival_gvjf08_exclusive  = true;
    uint32_t shield_charges_remaining  = 0u;
    float    heart_damage_scale        = 1.00f; // 0.50f in Sweet Mode
    float    vfx_recharge_boost        = 1.00f; // 1.60f in Sweet Mode
    float    vfx_drain_reduction       = 1.00f; // 0.70f in Sweet Mode
};

struct HeroVarCombatEval {
    int32_t outgoing_damage        = 0;
    int32_t incoming_heart_damage  = 0;
    float   effective_range        = 1.0f;
    float   effective_vfx_drain    = 1.0f;
    float   effective_vfx_recharge = 1.0f;
    bool    sweet_shield_absorbed  = false;
    bool    replay_echo_triggered  = false;
};

class VjDecompHeroVariants {
public:
    VjDecompHeroVariants() noexcept = default;

    [[nodiscard]] static HeroVarProfile profile_for(HeroVarId hero) noexcept;
    [[nodiscard]] static bool is_hero_unlocked(HeroVarId hero, uint32_t g_sys_unlock_flags) noexcept;

    void select_hero(HeroVarId hero) noexcept;
    void configure_sweet_mode(bool enabled, bool is_gvjf08_revival = true, uint32_t shield_charges = 3u) noexcept;

    [[nodiscard]] HeroVarId active_hero() const noexcept { return active_hero_; }
    [[nodiscard]] const HeroVarProfile& active_profile() const noexcept { return profile_; }
    [[nodiscard]] const HeroVarSweetModeState& sweet_mode() const noexcept { return sweet_; }

    // Evaluates outgoing hit (including Silvia Replay 3x echo, Alastor vortex, Captain Blue lightning range)
    // and incoming heart damage (including Silvia 2x glass-cannon & Sweet Mode shield/mitigation).
    HeroVarCombatEval evaluate_combat_exchange(
        int32_t base_outgoing_dmg,
        int32_t base_incoming_dmg,
        bool secondary_vfx_active,
        bool signature_special_active
    ) noexcept;

private:
    HeroVarId             active_hero_ = HeroVarId::Joe;
    HeroVarProfile        profile_     = profile_for(HeroVarId::Joe);
    HeroVarSweetModeState sweet_{};
};

} // namespace vj::decompiled
