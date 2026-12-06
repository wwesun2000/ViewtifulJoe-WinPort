#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Virtual CARD Memory Card <-> 3-Slot Save Manager
// Persistence Bridge with CRC32 Validation & Atomic .bak Rollback
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "vj_save_manager.hpp"

namespace vj::runtime {

class VjCardMemCard;

inline constexpr const char* kVjCardSaveFileName = "VJOE_SAVE";
inline constexpr uint32_t    kVjCardSectorBytes  = 8192u;
inline constexpr uint32_t    kVjCardDefaultBlocks = 64u; // 512 KiB (59 user blocks)

struct SaveCardBridgeConfig {
    std::filesystem::path saves_root     = "saves";
    std::string           game_id        = "GVFJ08";
    int32_t               card_slot_chan = 0;
    uint32_t              total_blocks   = kVjCardDefaultBlocks;
    std::string           save_filename  = kVjCardSaveFileName;
};

struct SaveCardSyncReport {
    bool        ok                    = false;
    bool        recovered_from_backup = false;
    bool        card_checked_ok       = false;
    uint32_t    payload_bytes         = 0u;
    uint32_t    payload_crc32         = 0u;
    std::string image_path{};
    std::string backup_path{};
    std::string message{};
};

class VjSaveAndCardBridge {
public:
    explicit VjSaveAndCardBridge(const SaveCardBridgeConfig& cfg = SaveCardBridgeConfig{});
    ~VjSaveAndCardBridge();

    VjSaveAndCardBridge(const VjSaveAndCardBridge&) = delete;
    VjSaveAndCardBridge& operator=(const VjSaveAndCardBridge&) = delete;

    // Mounts the 512 KiB / 2 MiB virtual CARD image, runs CARDCheck, and loads VJOE_SAVE
    // into VjSaveManager with CRC32 validation and automatic .bak rollback on corruption.
    SaveCardSyncReport mount_and_load();

    // Serializes all 3 VjSaveManager slots into a CRC32-protected VJOE_SAVE GCI block,
    // rotates the previous healthy card image to .bak, and flushes to disk.
    SaveCardSyncReport commit_to_card();

    // Unmounts and remounts from disk to verify persisted CRC32 and slot fidelity.
    SaveCardSyncReport remount_and_verify();

    bool unmount();
    void reset_slots() noexcept;

    [[nodiscard]] bool is_mounted() const noexcept;
    [[nodiscard]] std::filesystem::path resolved_card_path() const;
    [[nodiscard]] std::filesystem::path resolved_backup_path() const;
    [[nodiscard]] const SaveCardBridgeConfig& config() const noexcept { return cfg_; }

    [[nodiscard]] VjSaveManager& save_manager() noexcept { return save_mgr_; }
    [[nodiscard]] const VjSaveManager& save_manager() const noexcept { return save_mgr_; }

private:
    static void write_be32(uint8_t* dst, uint32_t val) noexcept;
    static uint32_t read_be32(const uint8_t* src) noexcept;
    static std::vector<uint8_t> pack_card_block(const std::vector<uint8_t>& vjs_payload, uint32_t& out_crc32);
    static bool unpack_card_block(
        std::span<const uint8_t> block_bytes,
        std::vector<uint8_t>& out_payload,
        uint32_t& out_crc32,
        std::string& out_err
    );
    static bool copy_file_atomic_closed(
        const std::filesystem::path& src,
        const std::filesystem::path& dst,
        std::string& out_err
    );

    SaveCardSyncReport load_from_mounted_card();

    SaveCardBridgeConfig           cfg_{};
    VjSaveManager                  save_mgr_{};
    std::unique_ptr<VjCardMemCard> card_;
};

} // namespace vj::runtime
