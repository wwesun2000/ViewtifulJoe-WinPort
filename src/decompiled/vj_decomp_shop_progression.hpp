#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace vj::decompiled {

inline constexpr size_t kShopItemCount = 10u;
inline constexpr uint32_t kShopMaxVPoints = 9999999u;
inline constexpr uint8_t kBaseLifeHearts = 5u;
inline constexpr uint8_t kBaseVfxGaugeLevel = 1u;
inline constexpr uint8_t kDefaultConsumableSlotLimit = 12u;

enum class ShopItemId : uint8_t {
    Sliding          = 0u,
    AirJoe           = 1u,
    RedHotOneHundred = 2u,
    ViewtifulForever = 3u,
    Ukemi            = 4u,
    Take2            = 5u,
    LifeUp           = 6u,
    VfxTurboCharger  = 7u,
    ShockingPink     = 8u,
    Voomerang        = 9u
};

enum class ShopItemCategory : uint8_t {
    Ability     = 0u,
    StatUpgrade = 1u,
    Consumable  = 2u
};

enum class PurchaseError : uint8_t {
    Ok                    = 0u,
    InvalidItem           = 1u,
    RankLimitReached      = 2u,
    PrerequisiteMissing   = 3u,
    InsufficientVPoints   = 4u,
    ItemSlotCapacityFull  = 5u,
    CommitFailedRolledBack = 6u
};

struct ShopItemDescriptor {
    ShopItemId id = ShopItemId::Sliding;
    ShopItemCategory category = ShopItemCategory::Ability;
    std::string_view slug{};
    std::string_view display_name{};
    uint32_t base_cost = 0u;
    uint32_t cost_step_per_rank = 0u;
    uint8_t rank_cap = 1u;
    std::optional<ShopItemId> prerequisite{};
    uint8_t prerequisite_rank = 0u;
};

struct ShopWalletSnapshot {
    uint32_t v_points = 0u;
    uint64_t total_spent_v_points = 0u;
    uint8_t life_hearts = kBaseLifeHearts;
    uint8_t vfx_gauge_level = kBaseVfxGaugeLevel;
    uint8_t consumable_slot_limit = kDefaultConsumableSlotLimit;
    std::array<uint8_t, kShopItemCount> owned_ranks{};
};

struct PurchaseResult {
    bool ok = false;
    bool rolled_back = false;
    PurchaseError error = PurchaseError::Ok;
    uint32_t cost_charged = 0u;
    uint8_t new_rank = 0u;
    uint32_t remaining_v_points = 0u;
};

[[nodiscard]] const std::array<ShopItemDescriptor, kShopItemCount>& get_shop_catalog() noexcept;
[[nodiscard]] const ShopItemDescriptor* find_shop_item(ShopItemId id) noexcept;
[[nodiscard]] std::string_view purchase_error_to_string(PurchaseError err) noexcept;

class VWatchShop {
public:
    VWatchShop() noexcept = default;
    explicit VWatchShop(uint32_t initial_v_points, uint8_t consumable_slot_limit = kDefaultConsumableSlotLimit) noexcept;

    void reset(uint32_t initial_v_points = 0u) noexcept;
    void add_v_points(uint32_t delta) noexcept;

    [[nodiscard]] uint32_t v_points() const noexcept { return state_.v_points; }
    [[nodiscard]] uint64_t total_spent_v_points() const noexcept { return state_.total_spent_v_points; }
    [[nodiscard]] uint8_t life_hearts() const noexcept { return state_.life_hearts; }
    [[nodiscard]] uint8_t vfx_gauge_level() const noexcept { return state_.vfx_gauge_level; }
    [[nodiscard]] uint8_t consumable_slot_limit() const noexcept { return state_.consumable_slot_limit; }
    [[nodiscard]] uint8_t owned_rank(ShopItemId id) const noexcept;
    [[nodiscard]] uint8_t total_consumables_held() const noexcept;
    [[nodiscard]] ShopWalletSnapshot snapshot() const noexcept { return state_; }
    void restore_snapshot(const ShopWalletSnapshot& snap) noexcept { state_ = snap; }

    [[nodiscard]] std::optional<uint32_t> next_purchase_cost(ShopItemId id) const noexcept;
    [[nodiscard]] PurchaseError validate_purchase(ShopItemId id) const noexcept;

    [[nodiscard]] PurchaseResult try_purchase(ShopItemId id, bool simulate_commit_failure = false) noexcept;
    [[nodiscard]] PurchaseResult try_purchase_bundle(std::span<const ShopItemId> items) noexcept;
    [[nodiscard]] bool consume_item(ShopItemId id) noexcept;

private:
    ShopWalletSnapshot state_{};
};

} // namespace vj::decompiled
