#include "vj_decomp_vwatch_ability_tree.hpp"

#include <algorithm>

namespace vj::decompiled {

namespace {

constexpr std::array<VwatchAbilityNode, kShopItemCount> kAbilityNodes = {{
    {ShopItemId::Sliding,          ShopItemCategory::Ability,     "sliding",             1500u,    0u, 1u, std::nullopt,                   0u, 140u,  70u},
    {ShopItemId::AirJoe,           ShopItemCategory::Ability,     "air_joe",             2500u,    0u, 1u, ShopItemId::Sliding,            1u, 180u,  80u},
    {ShopItemId::RedHotOneHundred, ShopItemCategory::Ability,     "red_hot_one_hundred", 4000u,    0u, 1u, ShopItemId::AirJoe,             1u, 260u,  90u},
    {ShopItemId::ViewtifulForever, ShopItemCategory::Ability,     "viewtiful_forever",  10000u,    0u, 1u, ShopItemId::RedHotOneHundred,   1u, 420u, 140u},
    {ShopItemId::Ukemi,            ShopItemCategory::Ability,     "ukemi",               2000u,    0u, 1u, std::nullopt,                   0u,  90u, 210u},
    {ShopItemId::Take2,            ShopItemCategory::StatUpgrade, "take_2",              3000u, 2000u, 3u, std::nullopt,                   0u, 110u, 240u},
    {ShopItemId::LifeUp,           ShopItemCategory::StatUpgrade, "life_up",             1500u, 1000u, 5u, std::nullopt,                   0u,  85u, 260u},
    {ShopItemId::VfxTurboCharger,  ShopItemCategory::StatUpgrade, "vfx_turbo_charger",   3500u, 2500u, 3u, std::nullopt,                   0u, 250u, 190u},
    {ShopItemId::ShockingPink,     ShopItemCategory::Consumable,  "shocking_pink",       1000u,  250u, 5u, std::nullopt,                   0u, 130u,  75u},
    {ShopItemId::Voomerang,        ShopItemCategory::Consumable,  "voomerang",           1200u,  300u, 5u, std::nullopt,                   0u, 145u,  80u}
}};

} // namespace

VjDecompVwatchAbilityTree::VjDecompVwatchAbilityTree(uint32_t initial_v_points) noexcept {
    reset(initial_v_points);
}

void VjDecompVwatchAbilityTree::reset(uint32_t initial_v_points) noexcept {
    wallet_ = ShopWalletSnapshot{};
    wallet_.v_points = std::min<uint32_t>(initial_v_points, kShopMaxVPoints);
    wallet_.life_hearts = kBaseLifeHearts;
    wallet_.vfx_gauge_level = kBaseVfxGaugeLevel;
    wallet_.consumable_slot_limit = kDefaultConsumableSlotLimit;
    history_.clear();
    next_tx_id_ = 1ull;
}

void VjDecompVwatchAbilityTree::add_v_points(uint32_t delta) noexcept {
    const uint64_t sum = static_cast<uint64_t>(wallet_.v_points) + static_cast<uint64_t>(delta);
    wallet_.v_points = static_cast<uint32_t>(std::min<uint64_t>(sum, kShopMaxVPoints));
}

const std::array<VwatchAbilityNode, kShopItemCount>& VjDecompVwatchAbilityTree::ability_nodes() noexcept {
    return kAbilityNodes;
}

const VwatchAbilityNode* VjDecompVwatchAbilityTree::find_node(ShopItemId id) noexcept {
    const auto idx = static_cast<size_t>(id);
    if (idx >= kAbilityNodes.size()) {
        return nullptr;
    }
    return &kAbilityNodes[idx];
}

uint32_t VjDecompVwatchAbilityTree::scaling_curve_cost(ShopItemId id, uint8_t target_rank) noexcept {
    const VwatchAbilityNode* node = find_node(id);
    if (node == nullptr || target_rank == 0u || target_rank > node->rank_cap) {
        return 0u;
    }
    return node->base_cost + static_cast<uint32_t>(target_rank - 1u) * node->cost_step_per_rank;
}

uint8_t VjDecompVwatchAbilityTree::owned_rank(ShopItemId id) const noexcept {
    const auto idx = static_cast<size_t>(id);
    if (idx >= wallet_.owned_ranks.size()) {
        return 0u;
    }
    return wallet_.owned_ranks[idx];
}

std::optional<uint32_t> VjDecompVwatchAbilityTree::next_rank_cost(ShopItemId id) const noexcept {
    const VwatchAbilityNode* node = find_node(id);
    if (node == nullptr) {
        return std::nullopt;
    }
    const uint8_t cur = owned_rank(id);
    if (cur >= node->rank_cap) {
        return std::nullopt;
    }
    return scaling_curve_cost(id, static_cast<uint8_t>(cur + 1u));
}

bool VjDecompVwatchAbilityTree::prerequisites_met(ShopItemId id) const noexcept {
    const VwatchAbilityNode* node = find_node(id);
    if (node == nullptr) {
        return false;
    }
    if (!node->prerequisite.has_value()) {
        return true;
    }
    return owned_rank(*node->prerequisite) >= node->prerequisite_rank;
}

bool VjDecompVwatchAbilityTree::has_owned_dependents(ShopItemId id) const noexcept {
    const uint8_t cur = owned_rank(id);
    if (cur == 0u) {
        return false;
    }
    const uint8_t after_refund = static_cast<uint8_t>(cur - 1u);
    for (const VwatchAbilityNode& other : kAbilityNodes) {
        if (other.prerequisite.has_value() && *other.prerequisite == id) {
            if (owned_rank(other.item_id) > 0u && after_refund < other.prerequisite_rank) {
                return true;
            }
        }
    }
    return false;
}

PurchaseError VjDecompVwatchAbilityTree::validate_upgrade(ShopItemId id) const noexcept {
    const VwatchAbilityNode* node = find_node(id);
    if (node == nullptr) {
        return PurchaseError::InvalidItem;
    }
    const uint8_t cur = owned_rank(id);
    if (cur >= node->rank_cap) {
        return PurchaseError::RankLimitReached;
    }
    if (!prerequisites_met(id)) {
        return PurchaseError::PrerequisiteMissing;
    }
    if (node->category == ShopItemCategory::Consumable) {
        uint8_t total_cons = 0u;
        for (const VwatchAbilityNode& n : kAbilityNodes) {
            if (n.category == ShopItemCategory::Consumable) {
                total_cons = static_cast<uint8_t>(total_cons + owned_rank(n.item_id));
            }
        }
        if (total_cons >= wallet_.consumable_slot_limit) {
            return PurchaseError::ItemSlotCapacityFull;
        }
    }
    const uint32_t cost = scaling_curve_cost(id, static_cast<uint8_t>(cur + 1u));
    if (wallet_.v_points < cost) {
        return PurchaseError::InsufficientVPoints;
    }
    return PurchaseError::Ok;
}

void VjDecompVwatchAbilityTree::apply_stat_delta(ShopItemId id, int32_t rank_delta) noexcept {
    if (id == ShopItemId::LifeUp) {
        const int32_t next_hearts = static_cast<int32_t>(wallet_.life_hearts) + rank_delta;
        wallet_.life_hearts = static_cast<uint8_t>(std::clamp<int32_t>(next_hearts, kBaseLifeHearts, 20));
    } else if (id == ShopItemId::VfxTurboCharger) {
        const int32_t next_vfx = static_cast<int32_t>(wallet_.vfx_gauge_level) + rank_delta;
        wallet_.vfx_gauge_level = static_cast<uint8_t>(std::clamp<int32_t>(next_vfx, kBaseVfxGaugeLevel, 8));
    }
}

PurchaseResult VjDecompVwatchAbilityTree::purchase_upgrade(ShopItemId id, bool simulate_commit_failure) {
    PurchaseResult res{};
    const PurchaseError err = validate_upgrade(id);
    if (err != PurchaseError::Ok) {
        res.ok = false;
        res.error = err;
        res.new_rank = owned_rank(id);
        res.remaining_v_points = wallet_.v_points;
        return res;
    }

    const ShopWalletSnapshot saved_wallet = wallet_;
    const auto idx = static_cast<size_t>(id);
    const uint8_t prev_rank = wallet_.owned_ranks[idx];
    const uint8_t new_rank = static_cast<uint8_t>(prev_rank + 1u);
    const uint32_t cost = scaling_curve_cost(id, new_rank);

    wallet_.v_points -= cost;
    wallet_.total_spent_v_points += cost;
    wallet_.owned_ranks[idx] = new_rank;
    apply_stat_delta(id, +1);

    if (simulate_commit_failure) {
        wallet_ = saved_wallet;
        res.ok = false;
        res.rolled_back = true;
        res.error = PurchaseError::CommitFailedRolledBack;
        res.cost_charged = 0u;
        res.new_rank = prev_rank;
        res.remaining_v_points = wallet_.v_points;
        return res;
    }

    history_.push_back(VwatchPurchaseRecord{next_tx_id_++, id, prev_rank, new_rank, cost});
    res.ok = true;
    res.rolled_back = false;
    res.error = PurchaseError::Ok;
    res.cost_charged = cost;
    res.new_rank = new_rank;
    res.remaining_v_points = wallet_.v_points;
    return res;
}

bool VjDecompVwatchAbilityTree::refund_last_purchase() {
    if (history_.empty()) {
        return false;
    }
    const VwatchPurchaseRecord last = history_.back();
    if (has_owned_dependents(last.item_id)) {
        return false;
    }
    const auto idx = static_cast<size_t>(last.item_id);
    if (wallet_.owned_ranks[idx] != last.new_rank) {
        return false;
    }
    wallet_.owned_ranks[idx] = last.prev_rank;
    add_v_points(last.cost_paid);
    if (wallet_.total_spent_v_points >= last.cost_paid) {
        wallet_.total_spent_v_points -= last.cost_paid;
    } else {
        wallet_.total_spent_v_points = 0ull;
    }
    apply_stat_delta(last.item_id, -1);
    history_.pop_back();
    return true;
}

bool VjDecompVwatchAbilityTree::refund_item_rank(ShopItemId id) {
    const VwatchAbilityNode* node = find_node(id);
    if (node == nullptr) {
        return false;
    }
    const uint8_t cur = owned_rank(id);
    if (cur == 0u || has_owned_dependents(id)) {
        return false;
    }
    const uint32_t refund_amount = scaling_curve_cost(id, cur);
    const auto idx = static_cast<size_t>(id);
    wallet_.owned_ranks[idx] = static_cast<uint8_t>(cur - 1u);
    add_v_points(refund_amount);
    if (wallet_.total_spent_v_points >= refund_amount) {
        wallet_.total_spent_v_points -= refund_amount;
    } else {
        wallet_.total_spent_v_points = 0ull;
    }
    apply_stat_delta(id, -1);
    return true;
}

PlayerMoveUnlockRanks VjDecompVwatchAbilityTree::export_player_unlocks() const noexcept {
    PlayerMoveUnlockRanks u{};
    u.sliding_rank = owned_rank(ShopItemId::Sliding);
    u.ukemi_rank = owned_rank(ShopItemId::Ukemi);
    u.air_joe_rank = owned_rank(ShopItemId::AirJoe);
    u.red_hot_one_hundred_rank = owned_rank(ShopItemId::RedHotOneHundred);
    u.voomerang_rank = owned_rank(ShopItemId::Voomerang);
    u.shocking_pink_rank = owned_rank(ShopItemId::ShockingPink);
    u.viewtiful_forever_rank = owned_rank(ShopItemId::ViewtifulForever);
    u.mach_speed_level = wallet_.vfx_gauge_level;
    return u;
}

uint32_t VjDecompVwatchAbilityTree::score_node_for_priority(
    const VwatchAbilityNode& node,
    VwatchLoadoutPriority priority
) noexcept {
    switch (priority) {
        case VwatchLoadoutPriority::Survivability:
            return static_cast<uint32_t>(node.survival_value_score) * 3u +
                   static_cast<uint32_t>(node.combat_value_score);
        case VwatchLoadoutPriority::AggressiveCombo:
            return static_cast<uint32_t>(node.combat_value_score) * 3u +
                   static_cast<uint32_t>(node.survival_value_score);
        case VwatchLoadoutPriority::Speedrun:
            return static_cast<uint32_t>(node.combat_value_score) * 2u +
                   ((node.item_id == ShopItemId::VfxTurboCharger ||
                     node.item_id == ShopItemId::RedHotOneHundred) ? 250u : 0u);
        case VwatchLoadoutPriority::Balanced:
        default:
            return static_cast<uint32_t>(node.combat_value_score) +
                   static_cast<uint32_t>(node.survival_value_score);
    }
}

VwatchLoadoutRecommendation VjDecompVwatchAbilityTree::recommend_loadout(
    uint32_t budget_v_points,
    VwatchLoadoutPriority priority
) const {
    VjDecompVwatchAbilityTree sim(*this);
    sim.wallet_.v_points = std::min<uint32_t>(budget_v_points, kShopMaxVPoints);

    VwatchLoadoutRecommendation rec{};
    rec.initial_budget = sim.wallet_.v_points;

    for (uint32_t step = 0u; step < 32u; ++step) {
        const VwatchAbilityNode* best_node = nullptr;
        double best_ratio = -1.0;
        uint32_t best_score = 0u;

        for (const VwatchAbilityNode& node : kAbilityNodes) {
            if (sim.validate_upgrade(node.item_id) != PurchaseError::Ok) {
                continue;
            }
            const auto cost_opt = sim.next_rank_cost(node.item_id);
            if (!cost_opt.has_value() || *cost_opt == 0u) {
                continue;
            }
            const uint32_t score = score_node_for_priority(node, priority);
            const double ratio = static_cast<double>(score) / static_cast<double>(*cost_opt);
            if (ratio > best_ratio) {
                best_ratio = ratio;
                best_node = &node;
                best_score = score;
            }
        }

        if (best_node == nullptr) {
            break;
        }
        const PurchaseResult pr = sim.purchase_upgrade(best_node->item_id, false);
        if (!pr.ok) {
            break;
        }
        rec.purchase_order.push_back(best_node->item_id);
        rec.total_cost += pr.cost_charged;
        rec.total_score += best_score;
    }

    rec.remaining_v_points = sim.v_points();
    return rec;
}

} // namespace vj::decompiled
