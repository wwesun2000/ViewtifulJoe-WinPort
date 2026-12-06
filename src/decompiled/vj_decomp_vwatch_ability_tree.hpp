#pragma once

// ============================================================================
// Viewtiful Joe WinPort — V-Watch Shop Ability Dependency Graph, Economy
// Scaling Curves & Simulated Loadout Optimizer
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct VwatchTree* / VwatchLoadout* identifiers to coexist cleanly
// with vj_decomp_shop_progression.hpp and vj_decomp_player_combat_moves.hpp.
// ============================================================================

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "vj_decomp_player_combat_moves.hpp"
#include "vj_decomp_shop_progression.hpp"

namespace vj::decompiled {

enum class VwatchLoadoutPriority : uint8_t {
    Balanced        = 0u,
    Survivability   = 1u,
    AggressiveCombo = 2u,
    Speedrun        = 3u
};

struct VwatchAbilityNode {
    ShopItemId                item_id              = ShopItemId::Sliding;
    ShopItemCategory          category             = ShopItemCategory::Ability;
    std::string_view          slug{};
    uint32_t                  base_cost            = 0u;
    uint32_t                  cost_step_per_rank   = 0u;
    uint8_t                   rank_cap             = 1u;
    std::optional<ShopItemId> prerequisite{};
    uint8_t                   prerequisite_rank    = 0u;
    uint16_t                  combat_value_score   = 100u;
    uint16_t                  survival_value_score = 100u;
};

struct VwatchPurchaseRecord {
    uint64_t   tx_id      = 0ull;
    ShopItemId item_id    = ShopItemId::Sliding;
    uint8_t    prev_rank  = 0u;
    uint8_t    new_rank   = 0u;
    uint32_t   cost_paid  = 0u;
};

struct VwatchLoadoutRecommendation {
    uint32_t                initial_budget     = 0u;
    uint32_t                total_cost         = 0u;
    uint32_t                remaining_v_points = 0u;
    uint32_t                total_score        = 0u;
    std::vector<ShopItemId> purchase_order{};
};

class VjDecompVwatchAbilityTree {
public:
    VjDecompVwatchAbilityTree() noexcept = default;
    explicit VjDecompVwatchAbilityTree(uint32_t initial_v_points) noexcept;

    void reset(uint32_t initial_v_points = 0u) noexcept;
    void add_v_points(uint32_t delta) noexcept;

    [[nodiscard]] static const std::array<VwatchAbilityNode, kShopItemCount>& ability_nodes() noexcept;
    [[nodiscard]] static const VwatchAbilityNode* find_node(ShopItemId id) noexcept;

    // Computes cost for purchasing `target_rank` (1-indexed, e.g. 1..rank_cap). Returns 0 if invalid.
    [[nodiscard]] static uint32_t scaling_curve_cost(ShopItemId id, uint8_t target_rank) noexcept;

    [[nodiscard]] std::optional<uint32_t> next_rank_cost(ShopItemId id) const noexcept;
    [[nodiscard]] bool prerequisites_met(ShopItemId id) const noexcept;
    [[nodiscard]] bool has_owned_dependents(ShopItemId id) const noexcept;
    [[nodiscard]] PurchaseError validate_upgrade(ShopItemId id) const noexcept;

    // Purchases next rank of item; rolls back cleanly if simulate_commit_failure is true.
    [[nodiscard]] PurchaseResult purchase_upgrade(ShopItemId id, bool simulate_commit_failure = false);

    // Refunds the most recent purchase in full, restoring wallet, rank, hearts, and VFX gauge.
    [[nodiscard]] bool refund_last_purchase();

    // Refunds one rank of a specific item if no owned downstream ability depends on it.
    [[nodiscard]] bool refund_item_rank(ShopItemId id);

    // Exports current ability ranks into PlayerMoveUnlockRanks for VjDecompPlayerCombatMoves.
    [[nodiscard]] PlayerMoveUnlockRanks export_player_unlocks() const noexcept;

    // Simulates a V-Point budget loadout optimization respecting dependency order and priority profile.
    [[nodiscard]] VwatchLoadoutRecommendation recommend_loadout(
        uint32_t budget_v_points,
        VwatchLoadoutPriority priority = VwatchLoadoutPriority::Balanced
    ) const;

    [[nodiscard]] uint32_t v_points() const noexcept { return wallet_.v_points; }
    [[nodiscard]] uint64_t total_spent_v_points() const noexcept { return wallet_.total_spent_v_points; }
    [[nodiscard]] uint8_t life_hearts() const noexcept { return wallet_.life_hearts; }
    [[nodiscard]] uint8_t vfx_gauge_level() const noexcept { return wallet_.vfx_gauge_level; }
    [[nodiscard]] uint8_t owned_rank(ShopItemId id) const noexcept;
    [[nodiscard]] const ShopWalletSnapshot& wallet() const noexcept { return wallet_; }
    [[nodiscard]] const std::vector<VwatchPurchaseRecord>& history() const noexcept { return history_; }

private:
    static uint32_t score_node_for_priority(const VwatchAbilityNode& node, VwatchLoadoutPriority priority) noexcept;
    void apply_stat_delta(ShopItemId id, int32_t rank_delta) noexcept;

    ShopWalletSnapshot                wallet_{};
    std::vector<VwatchPurchaseRecord> history_{};
    uint64_t                          next_tx_id_ = 1ull;
};

} // namespace vj::decompiled
