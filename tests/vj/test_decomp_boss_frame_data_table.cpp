#include "decompiled/vj_decomp_boss_frame_data_table.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions_passed = 0;

void require_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
        std::exit(1);
    }
    ++g_assertions_passed;
}

#define VJ_REQUIRE(expr) require_true((expr), #expr, __LINE__)

void test_all_eight_boss_profiles_present() {
    using namespace vj::decompiled;

    const auto& profiles = VjDecompBossFrameDataTable::all_profiles();
    VJ_REQUIRE(profiles.size() == 8u);

    constexpr std::array<const char*, 8u> kExpectedSlugs = {
        "chopper", "charles_iii", "hulk_davidson", "gran_bruce",
        "another_joe", "fire_leo", "dark_alastor", "king_blue"
    };
    for (size_t i = 0u; i < kExpectedSlugs.size(); ++i) {
        const BossFrameProfile* by_id =
            VjDecompBossFrameDataTable::find_profile(static_cast<BossRosterId>(i));
        const BossFrameProfile* by_slug =
            VjDecompBossFrameDataTable::find_profile_by_slug(kExpectedSlugs[i]);
        VJ_REQUIRE(by_id != nullptr);
        VJ_REQUIRE(by_slug == by_id);
        VJ_REQUIRE(by_id->base_hp > 0);
        VJ_REQUIRE(by_id->move_count >= 2u);
    }

    VJ_REQUIRE(VjDecompBossFrameDataTable::find_profile(static_cast<BossRosterId>(99u)) == nullptr);
    VJ_REQUIRE(VjDecompBossFrameDataTable::find_profile_by_slug("unknown_boss") == nullptr);
}

void test_monotonic_difficulty_scaling() {
    using namespace vj::decompiled;

    constexpr std::array<StageDifficulty, 5u> kDiffs = {
        StageDifficulty::Sweet,
        StageDifficulty::Kids,
        StageDifficulty::Adult,
        StageDifficulty::VRated,
        StageDifficulty::UltraVRated
    };

    for (size_t i = 1u; i < kDiffs.size(); ++i) {
        const BossDifficultyScalar prev = VjDecompBossFrameDataTable::difficulty_scalar(kDiffs[i - 1u]);
        const BossDifficultyScalar curr = VjDecompBossFrameDataTable::difficulty_scalar(kDiffs[i]);
        VJ_REQUIRE(curr.hp_scalar > prev.hp_scalar);
        VJ_REQUIRE(curr.damage_scalar > prev.damage_scalar);
        VJ_REQUIRE(curr.speed_scalar > prev.speed_scalar);
        VJ_REQUIRE(curr.stun_duration_scalar < prev.stun_duration_scalar);
    }

    // Verify scaled King Blue HP and move damage increase monotonically from Sweet -> Ultra V-Rated
    int32_t last_hp = 0;
    int32_t last_dmg = 0;
    for (StageDifficulty d : kDiffs) {
        const BossScaledEncounter enc =
            VjDecompBossFrameDataTable::build_scaled_encounter(BossRosterId::KingBlue, d);
        VJ_REQUIRE(enc.scaled_hp > last_hp);
        VJ_REQUIRE(!enc.scaled_moves.empty());
        VJ_REQUIRE(enc.scaled_moves[0].base_damage > last_dmg);
        last_hp = enc.scaled_hp;
        last_dmg = enc.scaled_moves[0].base_damage;
    }
}

void test_ultra_v_rated_no_telegraph_and_armor_break() {
    using namespace vj::decompiled;

    for (uint8_t i = 0u; i < static_cast<uint8_t>(kBossRosterCount); ++i) {
        const auto id = static_cast<BossRosterId>(i);
        const BossScaledEncounter adult =
            VjDecompBossFrameDataTable::build_scaled_encounter(id, StageDifficulty::Adult);
        const BossScaledEncounter ultra =
            VjDecompBossFrameDataTable::build_scaled_encounter(id, StageDifficulty::UltraVRated);
        VJ_REQUIRE(adult.skull_telegraph_enabled);
        VJ_REQUIRE(!ultra.skull_telegraph_enabled);
        for (const auto& mv : ultra.scaled_moves) {
            VJ_REQUIRE(!mv.has_skull_telegraph);
        }
    }

    // Fire Leo flame ring armor blocks non-MachIgnition hits before armor break
    const int32_t blocked = VjDecompBossFrameDataTable::compute_hit_damage(
        BossRosterId::FireLeo, StageDifficulty::Adult, 40, BossElementWeakness::None, false);
    const int32_t weak_broken = VjDecompBossFrameDataTable::compute_hit_damage(
        BossRosterId::FireLeo, StageDifficulty::Adult, 40, BossElementWeakness::MachIgnition, true);
    VJ_REQUIRE(blocked == 0);
    VJ_REQUIRE(weak_broken > 40);

    // King Blue lightning cockpit mitigation vs armor-broken weakness hit
    const int32_t armored_kb = VjDecompBossFrameDataTable::compute_hit_damage(
        BossRosterId::KingBlue, StageDifficulty::Adult, 50, BossElementWeakness::None, false);
    const int32_t broken_kb = VjDecompBossFrameDataTable::compute_hit_damage(
        BossRosterId::KingBlue, StageDifficulty::Adult, 50, BossElementWeakness::LightningReflect, true);
    VJ_REQUIRE(armored_kb > 0 && armored_kb < 50);
    VJ_REQUIRE(broken_kb > 80);
}

} // namespace

int main() {
    test_all_eight_boss_profiles_present();
    test_monotonic_difficulty_scaling();
    test_ultra_v_rated_no_telegraph_and_armor_break();

    std::printf("[PASS] test_decomp_boss_frame_data_table: %d assertions passed.\n", g_assertions_passed);
    return (g_assertions_passed >= 26) ? 0 : 1;
}
