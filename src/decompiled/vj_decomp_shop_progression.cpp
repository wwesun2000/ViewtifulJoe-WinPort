#include "vj_decomp_shop_progression.hpp"

namespace vj::decompiled {

namespace {

constexpr size_t item_to_index(ShopItemId id) noexcept {
    return static_cast<size_t>(id);
}

} // namespace

const std::array<ShopItemDescriptor, kShopItemCount>& get_shop_catalog() noexcept {
    static const std::array<ShopItemDescriptor, kShopItemCount> kCatalog = {{
        ShopItemDescriptor{
            ShopItemId::Sliding,
            ShopItemCategory::Ability,
            "sliding",
            "Sliding",
            2500u,
            0u,
            1u,
            std::nullopt,
            0u
        },
        ShopItemDescriptor{
            ShopItemId::AirJoe,
            ShopItemCategory::Ability,
            "air_joe",
            "Air Joe",
            3000u,
            0u,
            1u,
            std::nullopt,
            0u
        },
        ShopItemDescriptor{
            ShopItemId::RedHotOneHundred,
            ShopItemCategory::Ability,
            "red_hot_one_hundred",
            "Red Hot One Hundred",
            4000u,
            0u,
            1u,
            ShopItemId::Sliding,
            1u
        },
        ShopItemDescriptor{
            ShopItemId::ViewtifulForever,
            ShopItemCategory::Ability,
            "viewtiful_forever",
            "Viewtiful Forever",
            6000u,
            0u,
            1u,
            ShopItemId::AirJoe,
            1u
        },
        ShopItemDescriptor{
            ShopItemId::Ukemi,
            ShopItemCategory::Ability,
            "ukemi",
            "Ukemi",
            4500u,
            0u,
            1u,
            std::nullopt,
            0u
        },
        ShopItemDescriptor{
            ShopItemId::Take2,
            ShopItemCategory::Consumable,
            "take_2",
            "Take 2",
            5000u,
            2500u,
            3u,
            std::nullopt,
            0u
        },
        ShopItemDescriptor{
            ShopItemId::LifeUp,
            ShopItemCategory::StatUpgrade,
            "life_up",
            "Life Up",
            3500u,
            2000u,
            5u,
            std::nullopt,
            0u
        },
        ShopItemDescriptor{
            ShopItemId::VfxTurboCharger,
            ShopItemCategory::StatUpgrade,
            "vfx_turbo_charger",
            "VFX Turbo Charger",
            5000u,
            3500u,
            3u,
            std::nullopt,
            0u
        },
        ShopItemDescriptor{
            ShopItemId::ShockingPink,
            ShopItemCategory::Consumable,
            "shocking_pink",
            "Shocking Pink",
            1200u,
            0u,
            9u,
            std::nullopt,
            0u
        },
        ShopItemDescriptor{
            ShopItemId::Voomerang,
            ShopItemCategory::Consumable,
            "voomerang",
            "Voomerang",
            1000u,
            0u,
            9u,
            std::nullopt,
            0u
        }
    }};
    return kCatalog;
}

const ShopItemDescriptor* find_shop_item(ShopItemId id) noexcept {
    const size_t idx = item_to_index(id);
    if (idx >= kShopItemCount) {
        return nullptr;
    }
    return &get_shop_catalog()[idx];
}

std::string_view purchase_error_to_string(PurchaseError err) noexcept {
    switch (err) {
        case PurchaseError::Ok:                     return "OK";
        case PurchaseError::InvalidItem:            return "INVALID_ITEM";
        case PurchaseError::RankLimitReached:       return "RANK_LIMIT_REACHED";
        case PurchaseError::PrerequisiteMissing:    return "PREREQUISITE_MISSING";
        case PurchaseError::InsufficientVPoints:    return "INSUFFICIENT_V_POINTS";
        case PurchaseError::ItemSlotCapacityFull:   return "ITEM_SLOT_CAPACITY_FULL";
        case PurchaseError::CommitFailedRolledBack: return "COMMIT_FAILED_ROLLED_BACK";
    }
    return "INVALID_ITEM";
}

VWatchShop::VWatchShop(uint32_t initial_v_points, uint8_t consumable_slot_limit) noexcept {
    state_.v_points = (initial_v_points > kShopMaxVPoints) ? kShopMaxVPoints : initial_v_points;
    state_.consumable_slot_limit = (consumable_slot_limit == 0u) ? 1u : consumable_slot_limit;
}

void VWatchShop::reset(uint32_t initial_v_points) noexcept {
    const uint8_t limit = state_.consumable_slot_limit;
    state_ = ShopWalletSnapshot{};
    state_.consumable_slot_limit = limit;
    state_.v_points = (initial_v_points > kShopMaxVPoints) ? kShopMaxVPoints : initial_v_points;
}

void VWatchShop::add_v_points(uint32_t delta) noexcept {
    const uint64_t next_total = static_cast<uint64_t>(state_.v_points) + static_cast<uint64_t>(delta);
    state_.v_points = (next_total > kShopMaxVPoints) ? kShopMaxVPoints : static_cast<uint32_t>(next_total);
}

uint8_t VWatchShop::owned_rank(ShopItemId id) const noexcept {
    const size_t idx = item_to_index(id);
    if (idx >= kShopItemCount) {
        return 0u;
    }
    return state_.owned_ranks[idx];
}

uint8_t VWatchShop::total_consumables_held() const noexcept {
    uint32_t sum = 0u;
    const auto& catalog = get_shop_catalog();
    for (size_t i = 0u; i < kShopItemCount; ++i) {
        if (catalog[i].category == ShopItemCategory::Consumable) {
            sum += state_.owned_ranks[i];
        }
    }
    return (sum > 255u) ? 255u : static_cast<uint8_t>(sum);
}

std::optional<uint32_t> VWatchShop::next_purchase_cost(ShopItemId id) const noexcept {
    const ShopItemDescriptor* desc = find_shop_item(id);
    if (desc == nullptr) {
        return std::nullopt;
    }
    const uint8_t current_rank = owned_rank(id);
    if (current_rank >= desc->rank_cap) {
        return std::nullopt;
    }
    const uint64_t cost = static_cast<uint64_t>(desc->base_cost) +
        static_cast<uint64_t>(desc->cost_step_per_rank) * static_cast<uint64_t>(current_rank);
    return static_cast<uint32_t>(cost);
}

PurchaseError VWatchShop::validate_purchase(ShopItemId id) const noexcept {
    const ShopItemDescriptor* desc = find_shop_item(id);
    if (desc == nullptr) {
        return PurchaseError::InvalidItem;
    }
    const uint8_t current_rank = owned_rank(id);
    if (current_rank >= desc->rank_cap) {
        return PurchaseError::RankLimitReached;
    }
    if (desc->prerequisite.has_value()) {
        if (owned_rank(desc->prerequisite.value()) < desc->prerequisite_rank) {
            return PurchaseError::PrerequisiteMissing;
        }
    }
    if (desc->category == ShopItemCategory::Consumable) {
        if (total_consumables_held() >= state_.consumable_slot_limit) {
            return PurchaseError::ItemSlotCapacityFull;
        }
    }
    const auto cost = next_purchase_cost(id);
    if (!cost.has_value() || state_.v_points < cost.value()) {
        return PurchaseError::InsufficientVPoints;
    }
    return PurchaseError::Ok;
}

PurchaseResult VWatchShop::try_purchase(ShopItemId id, bool simulate_commit_failure) noexcept {
    PurchaseResult res{};
    const PurchaseError err = validate_purchase(id);
    if (err != PurchaseError::Ok) {
        res.error = err;
        res.remaining_v_points = state_.v_points;
        res.new_rank = owned_rank(id);
        return res;
    }

    const ShopWalletSnapshot before = state_;
    const uint32_t cost = next_purchase_cost(id).value();
    const size_t idx = item_to_index(id);

    state_.v_points -= cost;
    state_.total_spent_v_points += cost;
    ++state_.owned_ranks[idx];

    if (id == ShopItemId::LifeUp) {
        ++state_.life_hearts;
    } else if (id == ShopItemId::VfxTurboCharger) {
        ++state_.vfx_gauge_level;
    }

    if (simulate_commit_failure) {
        state_ = before;
        res.ok = false;
        res.rolled_back = true;
        res.error = PurchaseError::CommitFailedRolledBack;
        res.cost_charged = 0u;
        res.new_rank = owned_rank(id);
        res.remaining_v_points = state_.v_points;
        return res;
    }

    res.ok = true;
    res.rolled_back = false;
    res.error = PurchaseError::Ok;
    res.cost_charged = cost;
    res.new_rank = state_.owned_ranks[idx];
    res.remaining_v_points = state_.v_points;
    return res;
}

PurchaseResult VWatchShop::try_purchase_bundle(std::span<const ShopItemId> items) noexcept {
    const ShopWalletSnapshot before = state_;
    uint32_t total_cost = 0u;
    uint8_t last_rank = 0u;

    for (const ShopItemId id : items) {
        const PurchaseResult step = try_purchase(id, false);
        if (!step.ok) {
            state_ = before;
            PurchaseResult fail{};
            fail.ok = false;
            fail.rolled_back = true;
            fail.error = step.error;
            fail.cost_charged = 0u;
            fail.new_rank = owned_rank(id);
            fail.remaining_v_points = state_.v_points;
            return fail;
        }
        total_cost += step.cost_charged;
        last_rank = step.new_rank;
    }

    PurchaseResult ok{};
    ok.ok = true;
    ok.rolled_back = false;
    ok.error = PurchaseError::Ok;
    ok.cost_charged = total_cost;
    ok.new_rank = last_rank;
    ok.remaining_v_points = state_.v_points;
    return ok;
}

bool VWatchShop::consume_item(ShopItemId id) noexcept {
    const ShopItemDescriptor* desc = find_shop_item(id);
    if (desc == nullptr || desc->category != ShopItemCategory::Consumable) {
        return false;
    }
    const size_t idx = item_to_index(id);
    if (state_.owned_ranks[idx] == 0u) {
        return false;
    }
    --state_.owned_ranks[idx];
    return true;
}

} // namespace vj::decompiled
