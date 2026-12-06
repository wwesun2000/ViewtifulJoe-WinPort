#include "decompiled/vj_decomp_vwatch_ability_tree.hpp"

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

void test_prerequisite_gating_and_unlock_export() {
    using namespace vj::decompiled;

    VjDecompVwatchAbilityTree tree(25000u);

    // AirJoe requires Sliding, RedHotOneHundred requires AirJoe, ViewtifulForever requires RedHotOneHundred.
    VJ_REQUIRE(tree.validate_upgrade(ShopItemId::AirJoe) == PurchaseError::PrerequisiteMissing);
    VJ_REQUIRE(tree.validate_upgrade(ShopItemId::RedHotOneHundred) == PurchaseError::PrerequisiteMissing);
    VJ_REQUIRE(tree.validate_upgrade(ShopItemId::ViewtifulForever) == PurchaseError::PrerequisiteMissing);

    const PurchaseResult r1 = tree.purchase_upgrade(ShopItemId::Sliding);
    VJ_REQUIRE(r1.ok);
    VJ_REQUIRE(r1.cost_charged == 1500u);
    VJ_REQUIRE(r1.new_rank == 1u);

    const PurchaseResult r2 = tree.purchase_upgrade(ShopItemId::AirJoe);
    VJ_REQUIRE(r2.ok);
    VJ_REQUIRE(r2.cost_charged == 2500u);

    const PurchaseResult r3 = tree.purchase_upgrade(ShopItemId::RedHotOneHundred);
    VJ_REQUIRE(r3.ok);
    VJ_REQUIRE(r3.cost_charged == 4000u);

    const PurchaseResult r4 = tree.purchase_upgrade(ShopItemId::ViewtifulForever);
    VJ_REQUIRE(r4.ok);
    VJ_REQUIRE(r4.cost_charged == 10000u);
    VJ_REQUIRE(tree.v_points() == 7000u);

    // Rank cap enforcement on single-rank abilities
    VJ_REQUIRE(tree.validate_upgrade(ShopItemId::Sliding) == PurchaseError::RankLimitReached);
    VJ_REQUIRE(!tree.next_rank_cost(ShopItemId::ViewtifulForever).has_value());

    const PlayerMoveUnlockRanks unlocks = tree.export_player_unlocks();
    VJ_REQUIRE(unlocks.sliding_rank == 1u);
    VJ_REQUIRE(unlocks.air_joe_rank == 1u);
    VJ_REQUIRE(unlocks.red_hot_one_hundred_rank == 1u);
    VJ_REQUIRE(unlocks.viewtiful_forever_rank == 1u);
}

void test_scaling_curves_and_rank_caps() {
    using namespace vj::decompiled;

    // Verify Take-2, Life-Up, and VFX Turbo Charger scaling curves
    VJ_REQUIRE(VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId::Take2, 1u) == 3000u);
    VJ_REQUIRE(VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId::Take2, 2u) == 5000u);
    VJ_REQUIRE(VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId::Take2, 3u) == 7000u);
    VJ_REQUIRE(VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId::Take2, 4u) == 0u);

    VJ_REQUIRE(VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId::LifeUp, 1u) == 1500u);
    VJ_REQUIRE(VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId::LifeUp, 5u) == 5500u);

    VJ_REQUIRE(VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId::VfxTurboCharger, 1u) == 3500u);
    VJ_REQUIRE(VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId::VfxTurboCharger, 3u) == 8500u);

    VjDecompVwatchAbilityTree tree(40000u);
    for (uint8_t rank = 1u; rank <= 3u; ++rank) {
        const PurchaseResult pr = tree.purchase_upgrade(ShopItemId::VfxTurboCharger);
        VJ_REQUIRE(pr.ok);
        VJ_REQUIRE(pr.new_rank == rank);
    }
    VJ_REQUIRE(tree.vfx_gauge_level() == kBaseVfxGaugeLevel + 3u);
    VJ_REQUIRE(tree.validate_upgrade(ShopItemId::VfxTurboCharger) == PurchaseError::RankLimitReached);

    const PurchaseResult life1 = tree.purchase_upgrade(ShopItemId::LifeUp);
    VJ_REQUIRE(life1.ok);
    VJ_REQUIRE(tree.life_hearts() == kBaseLifeHearts + 1u);
}

void test_rollback_and_refund_accounting() {
    using namespace vj::decompiled;

    VjDecompVwatchAbilityTree tree(10000u);

    // Simulated commit failure must roll back wallet & rank completely
    const PurchaseResult failed = tree.purchase_upgrade(ShopItemId::LifeUp, true);
    VJ_REQUIRE(!failed.ok);
    VJ_REQUIRE(failed.rolled_back);
    VJ_REQUIRE(failed.error == PurchaseError::CommitFailedRolledBack);
    VJ_REQUIRE(tree.v_points() == 10000u);
    VJ_REQUIRE(tree.total_spent_v_points() == 0ull);
    VJ_REQUIRE(tree.owned_rank(ShopItemId::LifeUp) == 0u);
    VJ_REQUIRE(tree.life_hearts() == kBaseLifeHearts);

    // Purchase Sliding -> AirJoe; refunding Sliding while AirJoe is owned must be blocked
    VJ_REQUIRE(tree.purchase_upgrade(ShopItemId::Sliding).ok);
    VJ_REQUIRE(tree.purchase_upgrade(ShopItemId::AirJoe).ok);
    VJ_REQUIRE(tree.has_owned_dependents(ShopItemId::Sliding));
    VJ_REQUIRE(!tree.refund_item_rank(ShopItemId::Sliding));

    // Refund last (AirJoe) then Sliding -> full V-Point recovery
    VJ_REQUIRE(tree.refund_last_purchase());
    VJ_REQUIRE(tree.owned_rank(ShopItemId::AirJoe) == 0u);
    VJ_REQUIRE(tree.refund_last_purchase());
    VJ_REQUIRE(tree.owned_rank(ShopItemId::Sliding) == 0u);
    VJ_REQUIRE(tree.v_points() == 10000u);
    VJ_REQUIRE(tree.total_spent_v_points() == 0ull);
}

void test_budget_loadout_optimizer() {
    using namespace vj::decompiled;

    VjDecompVwatchAbilityTree base_tree(0u);

    const VwatchLoadoutRecommendation surv =
        base_tree.recommend_loadout(8000u, VwatchLoadoutPriority::Survivability);
    VJ_REQUIRE(!surv.purchase_order.empty());
    VJ_REQUIRE(surv.total_cost + surv.remaining_v_points == 8000u);
    VJ_REQUIRE(surv.total_score > 0u);

    const VwatchLoadoutRecommendation aggro =
        base_tree.recommend_loadout(12000u, VwatchLoadoutPriority::AggressiveCombo);
    VJ_REQUIRE(!aggro.purchase_order.empty());
    VJ_REQUIRE(aggro.total_cost <= 12000u);
    VJ_REQUIRE(aggro.total_cost + aggro.remaining_v_points == 12000u);
    // Original tree state must remain untouched by simulation
    VJ_REQUIRE(base_tree.v_points() == 0u);
    VJ_REQUIRE(base_tree.total_spent_v_points() == 0ull);
}

} // namespace

int main() {
    test_prerequisite_gating_and_unlock_export();
    test_scaling_curves_and_rank_caps();
    test_rollback_and_refund_accounting();
    test_budget_loadout_optimizer();

    std::printf("[PASS] test_decomp_vwatch_ability_tree: %d assertions passed.\n", g_assertions_passed);
    return (g_assertions_passed >= 26) ? 0 : 1;
}
