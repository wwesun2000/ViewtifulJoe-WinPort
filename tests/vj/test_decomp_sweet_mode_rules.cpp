#include "decompiled/vj_decomp_sweet_mode_rules.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;

    // 1. Region parity at fresh boot (g_sys+0xD4 == 0)
    const auto jp_boot  = VjDecompSweetModeRules::inspect_region_parity(UnlockExtRegion::Gvfj08RevivalJp, 0u);
    const auto us_boot  = VjDecompSweetModeRules::inspect_region_parity(UnlockExtRegion::Gvfe08NtscUs, 0u);
    const auto pal_boot = VjDecompSweetModeRules::inspect_region_parity(UnlockExtRegion::Gvfp08PalEu, 0u);

    VJ_CHECK(jp_boot.sweet_mode_accessible);
    VJ_CHECK(jp_boot.shield_shrines_active);
    VJ_CHECK(jp_boot.boot_difficulty_count == 3u); // Sweet, Kids, Adult
    VJ_CHECK(!us_boot.sweet_mode_accessible);
    VJ_CHECK(!us_boot.shield_shrines_active);
    VJ_CHECK(us_boot.boot_difficulty_count == 2u); // Kids, Adult
    VJ_CHECK(!pal_boot.sweet_mode_accessible);
    VJ_CHECK(pal_boot.boot_difficulty_count == 2u);

    // With V-Rated + Ultra V-Rated unlocked in g_sys+0xD4
    const uint32_t all_unlock = kUnlockExtBitVRated | kUnlockExtBitUltraVRated;
    const auto jp_full = VjDecompSweetModeRules::inspect_region_parity(UnlockExtRegion::Gvfj08RevivalJp, all_unlock);
    const auto us_full = VjDecompSweetModeRules::inspect_region_parity(UnlockExtRegion::Gvfe08NtscUs, all_unlock);
    VJ_CHECK(jp_full.boot_difficulty_count == 5u);
    VJ_CHECK(us_full.boot_difficulty_count == 4u);

    // 2. Compare modifiers across Sweet vs Kids vs Adult vs V-Rated vs Ultra V-Rated
    const auto m_sweet = VjDecompSweetModeRules::modifiers_for(UnlockExtDifficulty::Sweet);
    const auto m_kids  = VjDecompSweetModeRules::modifiers_for(UnlockExtDifficulty::Kids);
    const auto m_adult = VjDecompSweetModeRules::modifiers_for(UnlockExtDifficulty::Adult);
    const auto m_vr    = VjDecompSweetModeRules::modifiers_for(UnlockExtDifficulty::VRated);
    const auto m_uvr   = VjDecompSweetModeRules::modifiers_for(UnlockExtDifficulty::UltraVRated);

    VJ_CHECK(m_sweet.revival_jp_exclusive && !m_kids.revival_jp_exclusive && !m_adult.revival_jp_exclusive);
    VJ_CHECK(m_sweet.incoming_damage_scale < m_kids.incoming_damage_scale);
    VJ_CHECK(m_kids.incoming_damage_scale < m_adult.incoming_damage_scale);
    VJ_CHECK(m_adult.incoming_damage_scale < m_vr.incoming_damage_scale);
    VJ_CHECK(m_vr.incoming_damage_scale < m_uvr.incoming_damage_scale);
    VJ_CHECK(m_sweet.vfx_drain_scale < m_kids.vfx_drain_scale && m_kids.vfx_drain_scale < m_adult.vfx_drain_scale);
    VJ_CHECK(m_sweet.vfx_regen_scale > m_kids.vfx_regen_scale && m_kids.vfx_regen_scale > m_adult.vfx_regen_scale);
    VJ_CHECK(m_sweet.extra_heart_pickups > m_kids.extra_heart_pickups && m_adult.extra_heart_pickups == 0u);
    VJ_CHECK(m_sweet.shrine_shield_charges == 3u && m_adult.shrine_shield_charges == 0u);
    VJ_CHECK(m_adult.skull_warning_enabled && !m_uvr.skull_warning_enabled);

    // 3. Shield Shrines & mitigated hit damage on JP Revival Sweet Mode
    VjDecompSweetModeRules rules{};
    rules.configure(UnlockExtRegion::Gvfj08RevivalJp, UnlockExtDifficulty::Sweet);
    VJ_CHECK(rules.active_difficulty() == UnlockExtDifficulty::Sweet);
    VJ_CHECK(rules.shrine_charges() == 3u);

    auto h1 = rules.resolve_incoming_hit(4);
    auto h2 = rules.resolve_incoming_hit(4);
    auto h3 = rules.resolve_incoming_hit(4);
    VJ_CHECK(h1.absorbed_by_shrine && h1.final_heart_damage == 0 && h1.shrine_charges_remaining == 2u);
    VJ_CHECK(h2.absorbed_by_shrine && h2.final_heart_damage == 0 && h2.shrine_charges_remaining == 1u);
    VJ_CHECK(h3.absorbed_by_shrine && h3.final_heart_damage == 0 && h3.shrine_charges_remaining == 0u);
    VJ_CHECK(rules.total_hits_absorbed() == 3u);

    // Next hit bypasses empty shrine and takes 50% mitigated damage
    auto h4 = rules.resolve_incoming_hit(4);
    VJ_CHECK(!h4.absorbed_by_shrine && h4.final_heart_damage == 2);

    // Re-activating Shield Shrine restores 3 charges
    rules.activate_shield_shrine();
    VJ_CHECK(rules.shrine_charges() == 3u);

    // 4. Clean separation: requesting Sweet on US/PAL falls back to Kids with 0 shield charges
    rules.configure(UnlockExtRegion::Gvfe08NtscUs, UnlockExtDifficulty::Sweet);
    VJ_CHECK(rules.active_difficulty() == UnlockExtDifficulty::Kids);
    VJ_CHECK(rules.shrine_charges() == 0u);
    auto h_us = rules.resolve_incoming_hit(4);
    VJ_CHECK(!h_us.absorbed_by_shrine && h_us.final_heart_damage == 3); // 4 * 0.75 = 3

    // 5. Ultra V-Rated 2x damage & faster VFX drain
    rules.configure(UnlockExtRegion::Gvfp08PalEu, UnlockExtDifficulty::UltraVRated);
    auto h_uvr = rules.resolve_incoming_hit(4);
    VJ_CHECK(h_uvr.final_heart_damage == 8);

    VfxCombatConfig base_cfg{};
    const auto uvr_cfg = rules.build_scaled_combat_config(base_cfg);
    VJ_CHECK(uvr_cfg.drain_slow_per_frame > base_cfg.drain_slow_per_frame);
    VJ_CHECK(uvr_cfg.regen_normal_per_frame < base_cfg.regen_normal_per_frame);

    rules.configure(UnlockExtRegion::Gvfj08RevivalJp, UnlockExtDifficulty::Sweet);
    const auto sweet_cfg = rules.build_scaled_combat_config(base_cfg);
    VJ_CHECK(sweet_cfg.drain_slow_per_frame < base_cfg.drain_slow_per_frame);
    VJ_CHECK(sweet_cfg.regen_normal_per_frame > base_cfg.regen_normal_per_frame);

    std::printf("test_decomp_sweet_mode_rules: %d assertions, %d failures\n", g_assertions, g_failures);
    return (g_failures == 0 && g_assertions >= 25) ? EXIT_SUCCESS : EXIT_FAILURE;
}
