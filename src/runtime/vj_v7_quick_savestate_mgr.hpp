#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj {

inline constexpr uint32_t kVjV7SavestateSchemaVersion = 1u;
inline constexpr uint32_t kVjV7MaxSavestateSlots = 10u; // Slots 0..9 (F5/F9)

struct VjV7SavestateSnapshot {
    std::string game_id = "GVFJ08"; // GVFJ08 / GVFE08 / GVFP08
    uint64_t frame_counter = 0ull;
    uint32_t pc = 0x800E1D58u;
    uint32_t vfx_flags = 0u;
    std::array<uint32_t, 32> gpr{};
    std::vector<uint8_t> mem1_raw;
};

enum class VjV7SavestateError : uint8_t {
    Ok = 0u,
    InvalidSlot = 1u,
    IoError = 2u,
    BadMagic = 3u,
    UnsupportedVersion = 4u,
    GameIdMismatch = 5u,
    CrcMismatch = 6u,
    CorruptRlePayload = 7u
};

struct VjV7SavestateLoadResult {
    VjV7SavestateError error = VjV7SavestateError::Ok;
    bool shadow_dry_run = true;
    bool live_mem1_mutated = false;
    uint32_t verified_crc32 = 0u;
    VjV7SavestateSnapshot snapshot{};
};

class VjV7QuickSavestateMgr {
public:
    explicit VjV7QuickSavestateMgr(std::string slot_directory, std::string expected_game_id = "GVFJ08");

    [[nodiscard]] static uint32_t compute_ieee_crc32(const uint8_t* data, size_t len) noexcept;
    [[nodiscard]] static std::vector<uint8_t> rle_compress(const std::vector<uint8_t>& raw);
    [[nodiscard]] static bool rle_decompress(const uint8_t* data, size_t len, size_t expected_size, std::vector<uint8_t>& out);
    [[nodiscard]] static bool is_supported_game_id(const std::string& gid) noexcept;

    [[nodiscard]] std::string slot_file_path(uint32_t slot) const;

    [[nodiscard]] VjV7SavestateError save_slot(uint32_t slot, const VjV7SavestateSnapshot& snapshot) const;

    // Default Read-Only Shadow Mode (apply_restore = false) validates container & CRC32
    // without mutating target_live_mem1 unless apply_restore == true.
    [[nodiscard]] VjV7SavestateLoadResult load_slot(
        uint32_t slot,
        std::vector<uint8_t>* target_live_mem1 = nullptr,
        bool apply_restore = false
    ) const;

private:
    std::string slot_directory_;
    std::string expected_game_id_;
};

} // namespace vj
