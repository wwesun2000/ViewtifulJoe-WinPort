#include "vj_decomp_hero_variants.hpp"

#include <cmath>

namespace vj::decompiled {

HeroVarProfile VjDecompHeroVariants::profile_for(HeroVarId hero) noexcept {
    HeroVarProfile p{};
    p.hero_id = hero;
    switch (hero) {
        case HeroVarId::Joe:
            p.canonical_name          = "Joe";
            p.secondary_vfx           = HeroVarSecondaryVfx::MachSpeed;
            p.unlock_req              = HeroVarUnlockRequirement::DefaultUnlocked;
            p.melee_damage_mult       = 1.00f;
            p.incoming_damage_mult    = 1.00f;
            p.attack_range_mult       = 1.00f;
            p.vfx_drain_mult          = 1.00f;
            p.vfx_recharge_mult       = 1.00f;
            p.replay_echo_hits        = 1u;
            break;
        case HeroVarId::Silvia:
            p.canonical_name          = "Silvia";
            p.secondary_vfx           = HeroVarSecondaryVfx::Replay;
            p.unlock_req              = HeroVarUnlockRequirement::ClearAdult;
            p.melee_damage_mult       = 0.85f;
            p.incoming_damage_mult    = 2.00f; // Classic Silvia takes 2x damage
            p.attack_range_mult       = 1.10f;
            p.vfx_drain_mult          = 0.95f;
            p.vfx_recharge_mult       = 1.10f;
            p.replay_echo_hits        = 3u;    // Replay strikes 3 times
            break;
        case HeroVarId::Alastor:
            p.canonical_name          = "Alastor";
            p.secondary_vfx           = HeroVarSecondaryVfx::MachSpeed;
            p.unlock_req              = HeroVarUnlockRequirement::ClearVRated;
            p.melee_damage_mult       = 1.25f;
            p.incoming_damage_mult    = 1.00f;
            p.attack_range_mult       = 1.20f;
            p.vfx_drain_mult          = 1.15f;
            p.vfx_recharge_mult       = 0.95f;
            p.replay_echo_hits        = 1u;
            p.has_vortex_and_air_dive = true;
            break;
        case HeroVarId::CaptainBlue:
            p.canonical_name          = "Captain Blue";
            p.secondary_vfx           = HeroVarSecondaryVfx::MachSpeed;
            p.unlock_req              = HeroVarUnlockRequirement::ClearUltraVRated;
            p.melee_damage_mult       = 1.15f;
            p.incoming_damage_mult    = 0.90f;
            p.attack_range_mult       = 1.45f; // Lightning range boost
            p.vfx_drain_mult          = 1.05f;
            p.vfx_recharge_mult       = 1.15f;
            p.replay_echo_hits        = 1u;
            p.has_lightning_boost     = true;
            break;
    }
    return p;
}

bool VjDecompHeroVariants::is_hero_unlocked(HeroVarId hero, uint32_t g_sys_unlock_flags) noexcept {
    switch (hero) {
        case HeroVarId::Joe:         return true;
        case HeroVarId::Silvia:      return (g_sys_unlock_flags & 0x01u) != 0u; // Adult cleared / V-Rated unlocked
        case HeroVarId::Alastor:     return (g_sys_unlock_flags & 0x02u) != 0u; // V-Rated cleared / UVR unlocked
        case HeroVarId::CaptainBlue: return (g_sys_unlock_flags & 0x04u) != 0u; // Ultra V-Rated cleared
    }
    return false;
}

void VjDecompHeroVariants::select_hero(HeroVarId hero) noexcept {
    active_hero_ = hero;
    profile_     = profile_for(hero);
}

void VjDecompHeroVariants::configure_sweet_mode(
    bool enabled,
    bool is_gvjf08_revival,
    uint32_t shield_charges
) noexcept {
    sweet_.revival_gvjf08_exclusive = is_gvjf08_revival;
    sweet_.enabled                  = enabled && is_gvjf08_revival;
    if (sweet_.enabled) {
        sweet_.shield_charges_remaining = shield_charges;
        sweet_.heart_damage_scale       = 0.50f;
        sweet_.vfx_recharge_boost       = 1.60f;
        sweet_.vfx_drain_reduction      = 0.70f;
    } else {
        sweet_.shield_charges_remaining = 0u;
        sweet_.heart_damage_scale       = 1.00f;
        sweet_.vfx_recharge_boost       = 1.00f;
        sweet_.vfx_drain_reduction      = 1.00f;
    }
}

HeroVarCombatEval VjDecompHeroVariants::evaluate_combat_exchange(
    int32_t base_outgoing_dmg,
    int32_t base_incoming_dmg,
    bool secondary_vfx_active,
    bool signature_special_active
) noexcept {
    HeroVarCombatEval ev{};
    ev.effective_range        = profile_.attack_range_mult;
    ev.effective_vfx_drain    = profile_.vfx_drain_mult * sweet_.vfx_drain_reduction;
    ev.effective_vfx_recharge = profile_.vfx_recharge_mult * sweet_.vfx_recharge_boost;

    float out_dmg = static_cast<float>(base_outgoing_dmg > 0 ? base_outgoing_dmg : 0) * profile_.melee_damage_mult;
    if (secondary_vfx_active && profile_.secondary_vfx == HeroVarSecondaryVfx::Replay) {
        // Silvia's Replay echoes the strike 3x
        out_dmg *= static_cast<float>(profile_.replay_echo_hits);
        ev.replay_echo_triggered = true;
    }
    if (signature_special_active) {
        if (profile_.has_vortex_and_air_dive) {
            out_dmg *= 1.35f; // Alastor devil sword vortex / aerial dive bonus
        }
        if (profile_.has_lightning_boost) {
            ev.effective_range *= 1.30f; // Captain Blue lightning range boost
            out_dmg *= 1.20f;
        }
    }
    ev.outgoing_damage = static_cast<int32_t>(std::lround(out_dmg));

    if (base_incoming_dmg > 0) {
        if (sweet_.enabled && sweet_.shield_charges_remaining > 0u) {
            --sweet_.shield_charges_remaining;
            ev.sweet_shield_absorbed = true;
            ev.incoming_heart_damage = 0;
        } else {
            const float in_dmg = static_cast<float>(base_incoming_dmg) *
                                 profile_.incoming_damage_mult *
                                 sweet_.heart_damage_scale;
            const int32_t rounded = static_cast<int32_t>(std::lround(in_dmg));
            ev.incoming_heart_damage = (rounded < 1) ? 1 : rounded;
        }
    }
    return ev;
}

} // namespace vj::decompiled
