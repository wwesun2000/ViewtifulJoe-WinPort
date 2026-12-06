#include "vj_decomp_hero_variants.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_hero_profiles_and_unlock_flags() {
    VJ_EXPECT(vj::decompiled::VjDecompHeroVariants::is_hero_unlocked(vj::decompiled::HeroVarId::Joe, 0x00u));
    VJ_EXPECT(!vj::decompiled::VjDecompHeroVariants::is_hero_unlocked(vj::decompiled::HeroVarId::Silvia, 0x00u));
    VJ_EXPECT(vj::decompiled::VjDecompHeroVariants::is_hero_unlocked(vj::decompiled::HeroVarId::Silvia, 0x01u));
    VJ_EXPECT(vj::decompiled::VjDecompHeroVariants::is_hero_unlocked(vj::decompiled::HeroVarId::Alastor, 0x02u));
    VJ_EXPECT(vj::decompiled::VjDecompHeroVariants::is_hero_unlocked(vj::decompiled::HeroVarId::CaptainBlue, 0x04u));

    const auto joe = vj::decompiled::VjDecompHeroVariants::profile_for(vj::decompiled::HeroVarId::Joe);
    const auto sil = vj::decompiled::VjDecompHeroVariants::profile_for(vj::decompiled::HeroVarId::Silvia);
    const auto ala = vj::decompiled::VjDecompHeroVariants::profile_for(vj::decompiled::HeroVarId::Alastor);
    const auto blu = vj::decompiled::VjDecompHeroVariants::profile_for(vj::decompiled::HeroVarId::CaptainBlue);

    VJ_EXPECT(joe.secondary_vfx == vj::decompiled::HeroVarSecondaryVfx::MachSpeed);
    VJ_EXPECT(sil.secondary_vfx == vj::decompiled::HeroVarSecondaryVfx::Replay);
    VJ_EXPECT(sil.replay_echo_hits == 3u);
    VJ_EXPECT(std::fabs(sil.incoming_damage_mult - 2.0f) < 1e-5f);
    VJ_EXPECT(ala.has_vortex_and_air_dive);
    VJ_EXPECT(ala.melee_damage_mult > joe.melee_damage_mult);
    VJ_EXPECT(blu.has_lightning_boost);
    VJ_EXPECT(blu.attack_range_mult > joe.attack_range_mult);
}

void test_silvia_replay_alastor_vortex_and_blue_lightning() {
    vj::decompiled::VjDecompHeroVariants hv;

    // Silvia with Replay active deals 3x echo damage and takes 2x damage without Sweet Mode
    hv.select_hero(vj::decompiled::HeroVarId::Silvia);
    const auto sil_plain  = hv.evaluate_combat_exchange(20, 2, false, false);
    const auto sil_replay = hv.evaluate_combat_exchange(20, 2, true, false);
    VJ_EXPECT(!sil_plain.replay_echo_triggered);
    VJ_EXPECT(sil_replay.replay_echo_triggered);
    VJ_EXPECT(sil_replay.outgoing_damage == sil_plain.outgoing_damage * 3);
    VJ_EXPECT(sil_replay.incoming_heart_damage == 4); // 2 * 2.0x

    // Alastor vortex special boosts damage
    hv.select_hero(vj::decompiled::HeroVarId::Alastor);
    const auto ala_base = hv.evaluate_combat_exchange(40, 2, false, false);
    const auto ala_spec = hv.evaluate_combat_exchange(40, 2, false, true);
    VJ_EXPECT(ala_spec.outgoing_damage > ala_base.outgoing_damage);

    // Captain Blue lightning special extends range
    hv.select_hero(vj::decompiled::HeroVarId::CaptainBlue);
    const auto blu_base = hv.evaluate_combat_exchange(40, 2, false, false);
    const auto blu_spec = hv.evaluate_combat_exchange(40, 2, false, true);
    VJ_EXPECT(blu_spec.effective_range > blu_base.effective_range);
    VJ_EXPECT(blu_spec.outgoing_damage > blu_base.outgoing_damage);
}

void test_gvjf08_revival_sweet_mode_shield_and_vfx() {
    vj::decompiled::VjDecompHeroVariants hv;
    hv.select_hero(vj::decompiled::HeroVarId::Joe);

    // Non-GVFJ08 Revival build cannot enable Sweet Mode
    hv.configure_sweet_mode(true, false, 2u);
    VJ_EXPECT(!hv.sweet_mode().enabled);

    // GVFJ08 Revival enables Sweet Mode with 2 shield charges, 50% heart damage, and 1.6x VFX recharge
    hv.configure_sweet_mode(true, true, 2u);
    VJ_EXPECT(hv.sweet_mode().enabled);
    VJ_EXPECT(hv.sweet_mode().shield_charges_remaining == 2u);

    // First 2 hits absorbed by Sweet Mode shield
    const auto hit1 = hv.evaluate_combat_exchange(20, 4, false, false);
    VJ_EXPECT(hit1.sweet_shield_absorbed);
    VJ_EXPECT(hit1.incoming_heart_damage == 0);
    VJ_EXPECT(hit1.effective_vfx_recharge > 1.5f);
    VJ_EXPECT(hit1.effective_vfx_drain < 0.8f);

    const auto hit2 = hv.evaluate_combat_exchange(20, 4, false, false);
    VJ_EXPECT(hit2.sweet_shield_absorbed);
    VJ_EXPECT(hv.sweet_mode().shield_charges_remaining == 0u);

    // 3rd hit mitigated by 50% heart-loss reduction (4 -> 2)
    const auto hit3 = hv.evaluate_combat_exchange(20, 4, false, false);
    VJ_EXPECT(!hit3.sweet_shield_absorbed);
    VJ_EXPECT(hit3.incoming_heart_damage == 2);
}

} // namespace

int main() {
    test_hero_profiles_and_unlock_flags();
    test_silvia_replay_alastor_vortex_and_blue_lightning();
    test_gvjf08_revival_sweet_mode_shield_and_vfx();

    std::cout << "test_decomp_hero_variants: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
