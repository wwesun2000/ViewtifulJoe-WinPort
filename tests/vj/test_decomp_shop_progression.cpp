#include "vj_decomp_shop_progression.hpp"

#include <array>
#include <cassert>
#include <iostream>

using namespace vj::decompiled;

namespace {

void test_catalog_completeness_and_prerequisites() {
    const auto& catalog = get_shop_catalog();
    assert(catalog.size() == 10u);
    assert(find_shop_item(ShopItemId::Sliding)->display_name == "Sliding");
    assert(find_shop_item(ShopItemId::AirJoe)->display_name == "Air Joe");
    assert(find_shop_item(ShopItemId::RedHotOneHundred)->display_name == "Red Hot One Hundred");
    assert(find_shop_item(ShopItemId::ViewtifulForever)->display_name == "Viewtiful Forever");
    assert(find_shop_item(ShopItemId::Ukemi)->display_name == "Ukemi");
    assert(find_shop_item(ShopItemId::Take2)->display_name == "Take 2");
    assert(find_shop_item(ShopItemId::LifeUp)->display_name == "Life Up");
    assert(find_shop_item(ShopItemId::VfxTurboCharger)->display_name == "VFX Turbo Charger");
    assert(find_shop_item(ShopItemId::ShockingPink)->display_name == "Shocking Pink");
    assert(find_shop_item(ShopItemId::Voomerang)->display_name == "Voomerang");

    VWatchShop shop(50000u);

    // Prerequisite enforcement: RedHotOneHundred requires Sliding; ViewtifulForever requires AirJoe
    assert(shop.validate_purchase(ShopItemId::RedHotOneHundred) == PurchaseError::PrerequisiteMissing);
    assert(shop.validate_purchase(ShopItemId::ViewtifulForever) == PurchaseError::PrerequisiteMissing);
    assert(purchase_error_to_string(PurchaseError::PrerequisiteMissing) == "PREREQUISITE_MISSING");

    const auto r_slide = shop.try_purchase(ShopItemId::Sliding);
    assert(r_slide.ok && r_slide.cost_charged == 2500u && r_slide.new_rank == 1u);
    assert(shop.validate_purchase(ShopItemId::Sliding) == PurchaseError::RankLimitReached);

    const auto r_rh100 = shop.try_purchase(ShopItemId::RedHotOneHundred);
    assert(r_rh100.ok && r_rh100.cost_charged == 4000u && r_rh100.new_rank == 1u);

    const auto r_air = shop.try_purchase(ShopItemId::AirJoe);
    assert(r_air.ok && r_air.cost_charged == 3000u);
    const auto r_vf = shop.try_purchase(ShopItemId::ViewtifulForever);
    assert(r_vf.ok && r_vf.cost_charged == 6000u);
    const auto r_ukemi = shop.try_purchase(ShopItemId::Ukemi);
    assert(r_ukemi.ok && r_ukemi.cost_charged == 4500u);

    assert(shop.v_points() == 50000u - (2500u + 4000u + 3000u + 6000u + 4500u));
}

void test_stat_upgrades_tiered_pricing_and_consumable_slots() {
    VWatchShop shop(100000u, 4u); // slot limit = 4 consumables total

    // Life Up: 5 ranks -> 3500, 5500, 7500, 9500, 11500
    assert(shop.life_hearts() == 5u);
    for (uint8_t r = 0u; r < 5u; ++r) {
        const uint32_t expected_cost = 3500u + 2000u * r;
        assert(shop.next_purchase_cost(ShopItemId::LifeUp) == expected_cost);
        const auto res = shop.try_purchase(ShopItemId::LifeUp);
        assert(res.ok && res.cost_charged == expected_cost && res.new_rank == static_cast<uint8_t>(r + 1u));
    }
    assert(shop.life_hearts() == 10u);
    assert(!shop.next_purchase_cost(ShopItemId::LifeUp).has_value());
    assert(shop.validate_purchase(ShopItemId::LifeUp) == PurchaseError::RankLimitReached);

    // VFX Turbo Charger: 3 ranks -> 5000, 8500, 12000; gauge level 1 -> 4
    assert(shop.vfx_gauge_level() == 1u);
    for (uint8_t r = 0u; r < 3u; ++r) {
        const auto res = shop.try_purchase(ShopItemId::VfxTurboCharger);
        assert(res.ok);
    }
    assert(shop.vfx_gauge_level() == 4u);

    // Consumable slot capacity enforcement (limit = 4)
    assert(shop.try_purchase(ShopItemId::ShockingPink).ok);
    assert(shop.try_purchase(ShopItemId::Voomerang).ok);
    assert(shop.try_purchase(ShopItemId::Voomerang).ok);
    assert(shop.try_purchase(ShopItemId::Take2).ok);
    assert(shop.total_consumables_held() == 4u);
    assert(shop.validate_purchase(ShopItemId::ShockingPink) == PurchaseError::ItemSlotCapacityFull);

    // Consuming frees a slot
    assert(shop.consume_item(ShopItemId::Voomerang));
    assert(shop.total_consumables_held() == 3u);
    assert(shop.try_purchase(ShopItemId::ShockingPink).ok);
    assert(!shop.consume_item(ShopItemId::LifeUp)); // non-consumable cannot be consumed
}

void test_affordability_and_transactional_rollback_safety() {
    VWatchShop shop(6000u);

    // Single-item commit failure rollback preserves exact V-Points & stats
    const auto before = shop.snapshot();
    const auto failed = shop.try_purchase(ShopItemId::LifeUp, true);
    assert(!failed.ok);
    assert(failed.rolled_back);
    assert(failed.error == PurchaseError::CommitFailedRolledBack);
    assert(shop.v_points() == before.v_points);
    assert(shop.life_hearts() == before.life_hearts);
    assert(shop.owned_rank(ShopItemId::LifeUp) == 0u);
    assert(shop.total_spent_v_points() == 0u);

    // Bundle purchase: Sliding (2500) + RedHotOneHundred (4000) = 6500 > 6000 -> must roll back BOTH!
    const std::array<ShopItemId, 2> unaffordable_bundle = {
        ShopItemId::Sliding,
        ShopItemId::RedHotOneHundred
    };
    const auto bundle_fail = shop.try_purchase_bundle(unaffordable_bundle);
    assert(!bundle_fail.ok);
    assert(bundle_fail.rolled_back);
    assert(bundle_fail.error == PurchaseError::InsufficientVPoints);
    assert(shop.v_points() == 6000u);
    assert(shop.owned_rank(ShopItemId::Sliding) == 0u);
    assert(shop.owned_rank(ShopItemId::RedHotOneHundred) == 0u);

    // Add 500 V-Points -> bundle now succeeds atomically
    shop.add_v_points(500u);
    const auto bundle_ok = shop.try_purchase_bundle(unaffordable_bundle);
    assert(bundle_ok.ok);
    assert(!bundle_ok.rolled_back);
    assert(bundle_ok.cost_charged == 6500u);
    assert(shop.v_points() == 0u);
    assert(shop.owned_rank(ShopItemId::Sliding) == 1u);
    assert(shop.owned_rank(ShopItemId::RedHotOneHundred) == 1u);

    // V-Points saturation cap check
    shop.add_v_points(kShopMaxVPoints);
    shop.add_v_points(50000u);
    assert(shop.v_points() == kShopMaxVPoints);
}

} // namespace

int main() {
    test_catalog_completeness_and_prerequisites();
    test_stat_upgrades_tiered_pricing_and_consumable_slots();
    test_affordability_and_transactional_rollback_safety();
    std::cout << "test_decomp_shop_progression PASSED (3/3 suites)\n";
    return 0;
}
