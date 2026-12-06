#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Deterministic Fixed-Capacity Generational Actor Pool
// Zero dynamic allocation mid-frame; priority bucket iteration order:
//   Player -> Enemy -> Projectile -> Gimmick -> Particle
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct EntPool* identifiers to coexist cleanly with
// vj_decomp_abi_types.hpp and vj_decomp_collision_solver.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

namespace vj::decompiled {

enum class EntPoolBucket : uint8_t {
    Player     = 0u,
    Enemy      = 1u,
    Projectile = 2u,
    Gimmick    = 3u,
    Particle   = 4u
};

inline constexpr size_t kEntPoolBucketCount = 5u;

struct EntPoolHandle {
    uint16_t slot_index = 0xFFFFu;
    uint16_t generation = 0u;

    [[nodiscard]] constexpr bool is_null() const noexcept {
        return slot_index == 0xFFFFu || generation == 0u;
    }
    [[nodiscard]] constexpr bool operator==(const EntPoolHandle& rhs) const noexcept {
        return slot_index == rhs.slot_index && generation == rhs.generation;
    }
    [[nodiscard]] constexpr bool operator!=(const EntPoolHandle& rhs) const noexcept {
        return !(*this == rhs);
    }
};

struct EntPoolActorData {
    EntPoolBucket bucket       = EntPoolBucket::Particle;
    uint32_t      archetype_id = 0u;
    uint32_t      flags        = 0u;
    float         pos_x        = 0.0f;
    float         pos_y        = 0.0f;
    float         vel_x        = 0.0f;
    float         vel_y        = 0.0f;
    float         hp           = 100.0f;
    uint32_t      age_frames   = 0u;
};

struct EntPoolStats {
    size_t                                 capacity            = 0u;
    size_t                                 live_count          = 0u;
    size_t                                 free_count          = 0u;
    uint64_t                               total_spawns        = 0ull;
    uint64_t                               total_destroys      = 0ull;
    uint64_t                               spawn_rejections    = 0ull;
    uint64_t                               stale_handle_checks = 0ull;
    std::array<size_t, kEntPoolBucketCount> per_bucket_counts{};
};

class VjDecompEntityPool {
public:
    static constexpr size_t kCapacity = 256u;

    VjDecompEntityPool() noexcept;

    void reset() noexcept;

    // Allocates an actor slot with deterministic LIFO/lowest-free reuse.
    // Returns null handle when capacity is saturated.
    [[nodiscard]] EntPoolHandle spawn(
        EntPoolBucket bucket,
        uint32_t archetype_id,
        float pos_x = 0.0f,
        float pos_y = 0.0f,
        float hp = 100.0f
    ) noexcept;

    // Destroys a live actor and bumps its slot generation to invalidate stale handles.
    bool destroy(EntPoolHandle handle) noexcept;

    [[nodiscard]] bool is_alive(EntPoolHandle handle) const noexcept;
    [[nodiscard]] EntPoolActorData* get(EntPoolHandle handle) noexcept;
    [[nodiscard]] const EntPoolActorData* get(EntPoolHandle handle) const noexcept;

    // Visits all live actors strictly in priority bucket order:
    // Player -> Enemy -> Projectile -> Gimmick -> Particle (ascending slot_index per bucket).
    size_t for_each_by_priority(
        const std::function<void(EntPoolHandle, EntPoolActorData&)>& visitor
    );

    // Advances age_frames for all live actors in deterministic priority order.
    size_t tick_all_ages() noexcept;

    [[nodiscard]] size_t live_count() const noexcept { return live_count_; }
    [[nodiscard]] size_t capacity() const noexcept { return kCapacity; }
    [[nodiscard]] size_t count_in_bucket(EntPoolBucket bucket) const noexcept;
    [[nodiscard]] EntPoolStats stats() const noexcept;
    [[nodiscard]] static std::string_view bucket_to_string(EntPoolBucket bucket) noexcept;

private:
    struct Slot {
        uint16_t         generation = 1u;
        bool             occupied   = false;
        EntPoolActorData data{};
    };

    bool validate_handle_internal(EntPoolHandle handle) const noexcept;

    std::array<Slot, kCapacity>             slots_{};
    std::array<size_t, kEntPoolBucketCount> bucket_counts_{};
    size_t                                  live_count_          = 0u;
    uint64_t                                total_spawns_        = 0ull;
    uint64_t                                total_destroys_      = 0ull;
    uint64_t                                spawn_rejections_    = 0ull;
    mutable uint64_t                        stale_handle_checks_ = 0ull;
};

} // namespace vj::decompiled
