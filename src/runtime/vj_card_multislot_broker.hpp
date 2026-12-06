#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin Memory Card Dual-Slot (A/B)
// Hot-Swap Broker, 59/251/1019 Block Geometry & Atomic .gci/.raw Sync
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct CardBroker* identifiers to coexist cleanly with
// vj_card_memcard.hpp, vj_save_manager.hpp, and vj_save_and_card_bridge.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

inline constexpr uint8_t  kCardBrokerSlotCount     = 2u;     // Slot A (0), Slot B (1)
inline constexpr uint32_t kCardBrokerSectorBytes   = 8192u;  // 8 KiB per GameCube MemCard block
inline constexpr uint32_t kCardBrokerSystemBlocks  = 5u;     // Header + Dir(2) + FAT(2)
inline constexpr size_t   kCardBrokerGciHeaderSize = 64u;
inline constexpr uint32_t kCardBrokerMaxDirFiles   = 127u;

enum class CardBrokerCapacity : uint16_t {
    Blocks59   = 59u,   // 4 Mbit  (64 total sectors, 512 KiB)
    Blocks251  = 251u,  // 16 Mbit (256 total sectors, 2 MiB)
    Blocks1019 = 1019u  // 64 Mbit (1024 total sectors, 8 MiB)
};

enum class CardBrokerStatus : int32_t {
    Ready       = 0,
    Busy        = -1,
    NoCard      = -3,
    NoFile      = -4,
    IoError     = -5,
    Broken      = -6,
    Exist       = -7,
    InsSpace    = -9,
    InvalidArg  = -15
};

struct CardBrokerFileMetadata {
    std::string game_id{"GVFJ08"};     // 6-char GameID (4B game + 2B maker)
    std::string filename{};            // <= 32 bytes
    std::string banner_title_utf8{};
    std::string comment_utf8{};
    uint16_t    block_count = 0u;
    uint32_t    byte_size   = 0u;
    uint32_t    mod_time    = 0u;
    uint32_t    payload_crc = 0u;
};

struct CardBrokerSlotGeometry {
    CardBrokerCapacity capacity      = CardBrokerCapacity::Blocks59;
    uint16_t           user_blocks   = 59u;
    uint16_t           total_blocks  = 64u;
    uint16_t           used_blocks   = 0u;
    uint16_t           free_blocks   = 59u;
    uint32_t           free_bytes    = 59u * kCardBrokerSectorBytes;
    uint32_t           used_files    = 0u;
    uint32_t           free_files    = kCardBrokerMaxDirFiles;
};

struct CardBrokerSlotSnapshot {
    uint8_t                slot_index      = 0u;
    bool                   mounted         = false;
    bool                   corrupted       = false;
    uint32_t               cooldown_frames = 0u;
    CardBrokerSlotGeometry geometry{};
};

class VjCardMultislotBroker {
public:
    VjCardMultislotBroker() = default;

    void reset();
    void set_hotswap_cooldown_frames(uint32_t frames) noexcept { hotswap_cooldown_frames_ = frames; }
    [[nodiscard]] uint32_t hotswap_cooldown_frames() const noexcept { return hotswap_cooldown_frames_; }

    // Advances hot-swap busy countdown by one frame across both slots.
    void step_frame() noexcept;

    // Independent Slot A (0) / Slot B (1) mount, unmount, and hot-swap with cooldown.
    CardBrokerStatus mount_slot(uint8_t slot, CardBrokerCapacity cap = CardBrokerCapacity::Blocks59);
    CardBrokerStatus unmount_slot(uint8_t slot);
    CardBrokerStatus hotswap_slot(uint8_t slot, CardBrokerCapacity new_cap);

    // File CRUD with block accounting and UTF-8 banner/comment metadata.
    CardBrokerStatus write_file(
        uint8_t slot,
        const CardBrokerFileMetadata& meta,
        std::span<const uint8_t> payload,
        bool overwrite = true
    );
    CardBrokerStatus read_file(
        uint8_t slot,
        const std::string& filename,
        std::vector<uint8_t>& out_payload,
        CardBrokerFileMetadata* out_meta = nullptr
    ) const;
    CardBrokerStatus delete_file(uint8_t slot, const std::string& filename);

    // Atomic .gci export & import (closes streams explicitly before atomic rename/cleanup).
    CardBrokerStatus export_file_gci(
        uint8_t slot,
        const std::string& filename,
        const std::filesystem::path& gci_path
    ) const;
    CardBrokerStatus import_file_gci(
        uint8_t slot,
        const std::filesystem::path& gci_path,
        bool overwrite = true
    );

    // Corruption injection & safe fallback recovery (re-initializes clean slot geometry).
    bool inject_slot_corruption(uint8_t slot) noexcept;
    CardBrokerStatus recover_corrupted_slot(uint8_t slot);

    [[nodiscard]] CardBrokerSlotSnapshot slot_snapshot(uint8_t slot) const noexcept;
    [[nodiscard]] std::vector<CardBrokerFileMetadata> list_files(uint8_t slot) const;
    [[nodiscard]] static uint16_t blocks_for_bytes(uint32_t byte_size) noexcept;
    [[nodiscard]] static uint32_t compute_crc32(std::span<const uint8_t> data) noexcept;

private:
    struct StoredFile {
        CardBrokerFileMetadata meta{};
        std::vector<uint8_t>   payload{};
    };

    struct SlotState {
        bool                                         mounted         = false;
        bool                                         corrupted       = false;
        uint32_t                                     cooldown_frames = 0u;
        CardBrokerCapacity                           capacity        = CardBrokerCapacity::Blocks59;
        std::unordered_map<std::string, StoredFile>  files{};
    };

    static CardBrokerSlotGeometry compute_geometry(const SlotState& s) noexcept;
    static void write_be16(uint8_t* p, uint16_t v) noexcept;
    static void write_be32(uint8_t* p, uint32_t v) noexcept;
    static uint16_t read_be16(const uint8_t* p) noexcept;
    static uint32_t read_be32(const uint8_t* p) noexcept;

    std::array<SlotState, kCardBrokerSlotCount> slots_{};
    uint32_t                                    hotswap_cooldown_frames_ = 6u;
};

} // namespace vj::runtime
