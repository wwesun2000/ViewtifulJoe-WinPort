#include "decompiled/vj_decomp_sweet_mode_rules.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

SweetRuleDifficultyModifiers VjDecompSweetModeRules::modifiers_for(UnlockExtDifficulty difficulty) noexcept {
    SweetRuleDifficultyModifiers m{};
    m.difficulty = difficulty;
    switch (difficulty) {
        case UnlockExtDifficulty::Sweet:
            m.label                 = "Sweet";
            m.revival_jp_exclusive  = true;
            m.unlocked_at_boot      = true;
            m.skull_warning_enabled = true;
            m.incoming_damage_scale = 0.50f;
            m.vfx_drain_scale       = 0.65f;
            m.vfx_regen_scale       = 1.50f;
            m.starting_hearts       = 6u;
            m.extra_heart_pickups   = 3u;
            m.shrine_shield_charges = 3u;
            m.v_point_reward_scale  = 1.25f;
            break;
        case UnlockExtDifficulty::Kids:
            m.label                 = "Kids";
            m.revival_jp_exclusive  = false;
            m.unlocked_at_boot      = true;
            m.skull_warning_enabled = true;
            m.incoming_damage_scale = 0.75f;
            m.vfx_drain_scale       = 0.85f;
            m.vfx_regen_scale       = 1.20f;
            m.starting_hearts       = 5u;
            m.extra_heart_pickups   = 1u;
            m.shrine_shield_charges = 0u;
            m.v_point_reward_scale  = 1.00f;
            break;
        case UnlockExtDifficulty::Adult:
            m.label                 = "Adult";
            m.revival_jp_exclusive  = false;
            m.unlocked_at_boot      = true;
            m.skull_warning_enabled = true;
            m.incoming_damage_scale = 1.00f;
            m.vfx_drain_scale       = 1.00f;
            m.vfx_regen_scale       = 1.00f;
            m.starting_hearts       = 5u;
            m.extra_heart_pickups   = 0u;
            m.shrine_shield_charges = 0u;
            m.v_point_reward_scale  = 1.00f;
            break;
        case UnlockExtDifficulty::VRated:
            m.label                 = "V-Rated";
            m.revival_jp_exclusive  = false;
            m.unlocked_at_boot      = false;
            m.skull_warning_enabled = true;
            m.incoming_damage_scale = 1.50f;
            m.vfx_drain_scale       = 1.15f;
            m.vfx_regen_scale       = 0.90f;
            m.starting_hearts       = 5u;
            m.extra_heart_pickups   = 0u;
            m.shrine_shield_charges = 0u;
            m.v_point_reward_scale  = 1.20f;
            break;
        case UnlockExtDifficulty::UltraVRated:
            m.label                 = "Ultra V-Rated";
            m.revival_jp_exclusive  = false;
            m.unlocked_at_boot      = false;
            m.skull_warning_enabled = false;
            m.incoming_damage_scale = 2.00f;
            m.vfx_drain_scale       = 1.25f;
            m.vfx_regen_scale       = 0.80f;
            m.starting_hearts       = 5u;
            m.extra_heart_pickups   = 0u;
            m.shrine_shield_charges = 0u;
            m.v_point_reward_scale  = 1.50f;
            break;
    }
    return m;
}

bool VjDecompSweetModeRules::is_difficulty_allowed_for_region(
    UnlockExtRegion region,
    UnlockExtDifficulty difficulty,
    uint32_t g_sys_d4_flags
) noexcept {
    switch (difficulty) {
        case UnlockExtDifficulty::Sweet:
            return region == UnlockExtRegion::Gvfj08RevivalJp;
        case UnlockExtDifficulty::Kids:
        case UnlockExtDifficulty::Adult:
            return true;
        case UnlockExtDifficulty::VRated:
            return (g_sys_d4_flags & kUnlockExtBitVRated) != 0u;
        case UnlockExtDifficulty::UltraVRated:
            return (g_sys_d4_flags & kUnlockExtBitUltraVRated) != 0u;
    }
    return false;
}

SweetRuleRegionParityReport VjDecompSweetModeRules::inspect_region_parity(
    UnlockExtRegion region,
    uint32_t g_sys_d4_flags
) {
    SweetRuleRegionParityReport rep{};
    rep.region                = region;
    rep.sweet_mode_accessible = (region == UnlockExtRegion::Gvfj08RevivalJp);
    rep.shield_shrines_active = rep.sweet_mode_accessible;

    const UnlockExtDifficulty order[5] = {
        UnlockExtDifficulty::Sweet,
        UnlockExtDifficulty::Kids,
        UnlockExtDifficulty::Adult,
        UnlockExtDifficulty::VRated,
        UnlockExtDifficulty::UltraVRated
    };
    for (auto d : order) {
        if (is_difficulty_allowed_for_region(region, d, g_sys_d4_flags)) {
            rep.boot_difficulties.push_back(d);
        }
    }
    rep.boot_difficulty_count = static_cast<uint32_t>(rep.boot_difficulties.size());
    return rep;
}

void VjDecompSweetModeRules::configure(UnlockExtRegion region, UnlockExtDifficulty difficulty) noexcept {
    region_ = region;
    // Enforce clean separation: Sweet Mode falls back to Kids on US/PAL regions
    if (difficulty == UnlockExtDifficulty::Sweet && region != UnlockExtRegion::Gvfj08RevivalJp) {
        difficulty_ = UnlockExtDifficulty::Kids;
    } else {
        difficulty_ = difficulty;
    }
    mods_           = modifiers_for(difficulty_);
    shrine_charges_ = mods_.shrine_shield_charges;
    hits_absorbed_  = 0u;
}

void VjDecompSweetModeRules::activate_shield_shrine() noexcept {
    if (difficulty_ == UnlockExtDifficulty::Sweet && region_ == UnlockExtRegion::Gvfj08RevivalJp) {
        shrine_charges_ = mods_.shrine_shield_charges;
    }
}

SweetRuleHitResolution VjDecompSweetModeRules::resolve_incoming_hit(int32_t base_damage) noexcept {
    SweetRuleHitResolution res{};
    res.raw_damage = base_damage;
    if (base_damage <= 0) {
        res.shrine_charges_remaining = shrine_charges_;
        return res;
    }
    if (shrine_charges_ > 0u) {
        --shrine_charges_;
        ++hits_absorbed_;
        res.absorbed_by_shrine       = true;
        res.final_heart_damage       = 0;
        res.shrine_charges_remaining = shrine_charges_;
        return res;
    }
    const int32_t scaled = std::max<int32_t>(
        1,
        static_cast<int32_t>(std::lround(static_cast<float>(base_damage) * mods_.incoming_damage_scale)));
    res.final_heart_damage       = scaled;
    res.shrine_charges_remaining = 0u;
    return res;
}

VfxCombatConfig VjDecompSweetModeRules::build_scaled_combat_config(const VfxCombatConfig& base_cfg) const noexcept {
    VfxCombatConfig out = base_cfg;
    out.drain_slow_per_frame        = base_cfg.drain_slow_per_frame * mods_.vfx_drain_scale;
    out.drain_mach_per_frame        = base_cfg.drain_mach_per_frame * mods_.vfx_drain_scale;
    out.drain_zoom_per_frame        = base_cfg.drain_zoom_per_frame * mods_.vfx_drain_scale;
    out.drain_combo_extra_per_frame = base_cfg.drain_combo_extra_per_frame * mods_.vfx_drain_scale;
    out.regen_normal_per_frame      = base_cfg.regen_normal_per_frame * mods_.vfx_regen_scale;
    out.regen_burnout_per_frame     = base_cfg.regen_burnout_per_frame * mods_.vfx_regen_scale;
    return out;
}

} // namespace vj::decompiled
