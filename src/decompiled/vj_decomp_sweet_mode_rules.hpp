#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room GVFJ08 Revival Sweet Mode Rulebook,
// Shield Shrines & Region Unlock Parity
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// Uses distinct SweetRule* identifiers to coexist cleanly with
// vj_decomp_unlocks_and_extras.hpp and vj_decomp_vfx_combat_sim.hpp.
// ============================================================================

#include <cstdint>
#include <string_view>
#include <vector>

#include "decompiled/vj_decomp_unlocks_and_extras.hpp"
#include "decompiled/vj_decomp_vfx_combat_sim.hpp"

namespace vj::decompiled {

struct SweetRuleDifficultyModifiers {
    UnlockExtDifficulty difficulty             = UnlockExtDifficulty::Kids;
    std::string_view    label                  = "Kids";
    bool                revival_jp_exclusive   = false;
    bool                unlocked_at_boot       = true;
    bool                skull_warning_enabled  = true;  // Disabled on Ultra V-Rated
    float               incoming_damage_scale  = 1.00f; // 0.50f Sweet, 0.75f Kids, 1.00f Adult, 1.50f V-Rated, 2.00f Ultra
    float               vfx_drain_scale        = 1.00f; // 0.65f Sweet, 0.85f Kids, 1.00f Adult, 1.15f V-Rated, 1.25f Ultra
    float               vfx_regen_scale        = 1.00f; // 1.50f Sweet, 1.20f Kids, 1.00f Adult, 0.90f V-Rated, 0.80f Ultra
    uint32_t            starting_hearts        = 5u;
    uint32_t            extra_heart_pickups    = 0u;    // Bonus cheeseburger/heart drops per scene
    uint32_t            shrine_shield_charges  = 0u;    // Sweet Mode Shield Shrines (absorbs hits)
    float               v_point_reward_scale   = 1.00f;
};

struct SweetRuleHitResolution {
    int32_t  raw_damage               = 0;
    int32_t  final_heart_damage       = 0;
    bool     absorbed_by_shrine       = false;
    uint32_t shrine_charges_remaining = 0u;
};

struct SweetRuleRegionParityReport {
    UnlockExtRegion                  region                 = UnlockExtRegion::Gvfj08RevivalJp;
    bool                             sweet_mode_accessible  = false;
    bool                             shield_shrines_active  = false;
    uint32_t                         boot_difficulty_count  = 0u;
    std::vector<UnlockExtDifficulty> boot_difficulties{};
};

class VjDecompSweetModeRules {
public:
    VjDecompSweetModeRules() noexcept = default;

    void configure(UnlockExtRegion region, UnlockExtDifficulty difficulty) noexcept;

    [[nodiscard]] static SweetRuleDifficultyModifiers modifiers_for(UnlockExtDifficulty difficulty) noexcept;
    [[nodiscard]] static bool is_difficulty_allowed_for_region(
        UnlockExtRegion region,
        UnlockExtDifficulty difficulty,
        uint32_t g_sys_d4_flags = 0u
    ) noexcept;
    [[nodiscard]] static SweetRuleRegionParityReport inspect_region_parity(
        UnlockExtRegion region,
        uint32_t g_sys_d4_flags = 0u
    );

    // Applies Sweet Mode Shield Shrine recharge (at scene shrine checkpoint).
    void activate_shield_shrine() noexcept;

    // Evaluates incoming hit with Shield Shrine absorption + difficulty damage scale.
    [[nodiscard]] SweetRuleHitResolution resolve_incoming_hit(int32_t base_damage) noexcept;

    // Computes effective VFX drain/regen scaled by the active difficulty rulebook.
    [[nodiscard]] VfxCombatConfig build_scaled_combat_config(const VfxCombatConfig& base_cfg) const noexcept;

    [[nodiscard]] UnlockExtRegion active_region() const noexcept { return region_; }
    [[nodiscard]] UnlockExtDifficulty active_difficulty() const noexcept { return difficulty_; }
    [[nodiscard]] const SweetRuleDifficultyModifiers& active_modifiers() const noexcept { return mods_; }
    [[nodiscard]] uint32_t shrine_charges() const noexcept { return shrine_charges_; }
    [[nodiscard]] uint32_t total_hits_absorbed() const noexcept { return hits_absorbed_; }

private:
    UnlockExtRegion              region_         = UnlockExtRegion::Gvfj08RevivalJp;
    UnlockExtDifficulty          difficulty_     = UnlockExtDifficulty::Sweet;
    SweetRuleDifficultyModifiers mods_           = modifiers_for(UnlockExtDifficulty::Sweet);
    uint32_t                     shrine_charges_ = 3u;
    uint32_t                     hits_absorbed_  = 0u;
};

} // namespace vj::decompiled
