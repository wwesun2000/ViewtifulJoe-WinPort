#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

inline constexpr size_t   kVjSaveSlotCount      = 3u;
inline constexpr uint32_t kVjSaveFormatVersion  = 1u;
inline constexpr uint32_t kVjMaxVPoints         = 9999999u;
inline constexpr size_t   kVjMaxSlotLabelBytes  = 32u;

enum class VjDifficulty : uint8_t {
    Sweet       = 0u, // Revival GVFJ08 Sweet Mode
    Kids        = 1u,
    Adults      = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

// Difficulty clear bitmask flags
inline constexpr uint8_t kClearFlagSweet       = 1u << 0u;
inline constexpr uint8_t kClearFlagKids        = 1u << 1u;
inline constexpr uint8_t kClearFlagAdults      = 1u << 2u;
inline constexpr uint8_t kClearFlagVRated      = 1u << 3u;
inline constexpr uint8_t kClearFlagUltraVRated = 1u << 4u;

// Playable character unlock bitmask flags
inline constexpr uint8_t kCharFlagJoe         = 1u << 0u;
inline constexpr uint8_t kCharFlagSylvia      = 1u << 1u;
inline constexpr uint8_t kCharFlagAlastor     = 1u << 2u;
inline constexpr uint8_t kCharFlagCaptainBlue = 1u << 3u;
inline constexpr uint8_t kCharFlagSuperJoe    = 1u << 4u;

struct VjSaveSlot {
    bool         occupied            = false;
    std::string  label{};
    uint8_t      episode             = 1u;
    uint8_t      scene               = 1u;
    VjDifficulty active_difficulty   = VjDifficulty::Kids;
    uint8_t      clear_flags         = 0u;
    bool         sweet_mode_unlocked = false;
    uint8_t      unlocked_characters = kCharFlagJoe;
    uint32_t     v_points            = 0u;
    uint32_t     play_time_seconds   = 0u;
    uint8_t      life_hearts         = 5u;
    uint8_t      vfx_gauge_level     = 1u;
    uint32_t     save_revision       = 0u;
};

struct SaveLoadReport {
    bool        ok                    = false;
    bool        recovered_from_backup = false;
    uint32_t    checksum              = 0u;
    std::string message{};
};

class VjSaveManager {
public:
    VjSaveManager() noexcept;

    void reset() noexcept;

    // Slot CRUD & progression helpers
    [[nodiscard]] const VjSaveSlot* get_slot(size_t slot_index) const noexcept;
    bool create_or_update_slot(size_t slot_index, const VjSaveSlot& data);
    bool erase_slot(size_t slot_index) noexcept;
    bool copy_slot(size_t src_slot, size_t dst_slot);

    bool add_v_points(size_t slot_index, uint32_t delta) noexcept;
    bool spend_v_points(size_t slot_index, uint32_t cost) noexcept;
    bool set_sweet_mode_unlocked(size_t slot_index, bool unlocked) noexcept;
    bool unlock_character(size_t slot_index, uint8_t char_flag) noexcept;
    bool mark_difficulty_cleared(size_t slot_index, VjDifficulty diff) noexcept;

    // Clean-room deterministic binary container ("VJS1") with IEEE 802.3 CRC32
    [[nodiscard]] static uint32_t compute_crc32(std::span<const uint8_t> bytes) noexcept;
    [[nodiscard]] std::vector<uint8_t> serialize() const;
    SaveLoadReport deserialize(std::span<const uint8_t> raw_bytes);

    // Atomic file persistence with .tmp staging and .bak backup rotation
    bool save_to_file(const std::filesystem::path& primary_path, std::string& err_msg) const;
    SaveLoadReport load_from_file(const std::filesystem::path& primary_path);

    [[nodiscard]] static std::filesystem::path backup_path_for(const std::filesystem::path& primary_path);

private:
    std::array<VjSaveSlot, kVjSaveSlotCount> slots_{};
};

} // namespace vj::runtime
