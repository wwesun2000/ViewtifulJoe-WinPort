#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ngc {

// Clean-room, game-agnostic multi-slot quick-savestate serializer & validator.
// Strictly zero platform headers, zero hardcoded game IDs, zero hardcoded RAM addresses.

inline constexpr uint32_t kNgcCleanroomSavestateVersion = 1u;
inline constexpr uint32_t kNgcCleanroomDefaultSlotCount = 4u;
inline constexpr uint32_t kNgcCleanroomMaxSlotCount = 16u;
inline constexpr uint32_t kNgcCleanroomDefaultMem1Limit = 24u * 1024u * 1024u;

struct NgcGameProfile {
    std::string game_id;
    uint32_t anchor_pc = 0u;
    uint32_t mem1_size = kNgcCleanroomDefaultMem1Limit;
};

struct NgcSavestateSnapshot {
    std::string game_id;
    uint64_t frame_counter = 0ull;
    uint32_t pc = 0u;
    uint32_t state_flags = 0u;
    std::array<uint32_t, 32> gpr{};
    std::vector<uint8_t> mem1_raw;
};

enum class NgcSavestateError : uint8_t {
    Ok = 0u,
    InvalidProfile = 1u,
    InvalidSlot = 2u,
    IoError = 3u,
    BadMagic = 4u,
    UnsupportedVersion = 5u,
    GameIdMismatch = 6u,
    ChecksumMismatch = 7u,
    PayloadSizeMismatch = 8u,
    MissingRestoreTarget = 9u
};

struct NgcSavestateLoadResult {
    NgcSavestateError error = NgcSavestateError::Ok;
    bool shadow_dry_run = true;
    bool live_mem1_mutated = false;
    uint64_t verified_fnv1a64 = 0ull;
    NgcSavestateSnapshot snapshot{};
};

class NgcCleanroomSavestateBase {
public:
    explicit NgcCleanroomSavestateBase(
        NgcGameProfile profile,
        std::string slot_directory = {},
        uint32_t ring_slot_count = kNgcCleanroomDefaultSlotCount);

    [[nodiscard]] static uint64_t compute_fnv1a_64(const uint8_t* data, std::size_t len) noexcept;
    [[nodiscard]] static bool is_valid_game_id(const std::string& gid) noexcept;

    [[nodiscard]] const NgcGameProfile& profile() const noexcept { return profile_; }
    [[nodiscard]] uint32_t ring_slot_count() const noexcept { return ring_slot_count_; }
    [[nodiscard]] uint32_t active_ring_slot() const noexcept { return active_ring_slot_; }
    [[nodiscard]] uint32_t advance_ring_slot() noexcept;

    [[nodiscard]] std::string slot_file_path(uint32_t slot) const;

    [[nodiscard]] NgcSavestateError serialize_snapshot(
        const NgcSavestateSnapshot& snapshot,
        std::vector<uint8_t>& out_bytes) const;

    [[nodiscard]] NgcSavestateLoadResult deserialize_snapshot(
        const std::vector<uint8_t>& bytes,
        std::vector<uint8_t>* target_live_mem1 = nullptr,
        bool apply_restore = false) const;

    [[nodiscard]] NgcSavestateError save_slot(uint32_t slot, const NgcSavestateSnapshot& snapshot) const;
    [[nodiscard]] NgcSavestateError save_next_ring_slot(const NgcSavestateSnapshot& snapshot, uint32_t* used_slot = nullptr);

    [[nodiscard]] NgcSavestateLoadResult load_slot(
        uint32_t slot,
        std::vector<uint8_t>* target_live_mem1 = nullptr,
        bool apply_restore = false) const;

private:
    NgcGameProfile profile_{};
    std::string slot_directory_;
    uint32_t ring_slot_count_ = kNgcCleanroomDefaultSlotCount;
    uint32_t active_ring_slot_ = 0u;
};

}  // namespace ngc
