#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher Memory Card Slot A/B Save Browser
// & Backup Recovery Model (DEC-004 Strictly Static Zero-Motion Model)
// Lists Slot A/B save files, .bak recovery timestamps, IEEE 802.3 CRC32
// health badges, and non-destructive export confirmations.
// Zero Win32 headers, zero timers, zero animations, standalone C++20.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace vj::launcher {

enum class SaveCardSlot : uint8_t {
    SlotA = 0u,
    SlotB = 1u
};

enum class SaveSlotCrcHealth : uint8_t {
    EmptySlot         = 0u,
    Healthy           = 1u,
    CorruptWithBackup = 2u,
    CorruptNoBackup   = 3u
};

struct SaveSlotEntry {
    SaveCardSlot          slot                  = SaveCardSlot::SlotA;
    std::string           file_name{};
    std::filesystem::path primary_path{};
    std::filesystem::path backup_path{};
    uint64_t              file_size_bytes       = 0ull;
    uint32_t              stored_crc32          = 0u;
    uint32_t              computed_crc32        = 0u;
    bool                  has_backup            = false;
    bool                  backup_crc_valid      = false;
    int64_t               backup_timestamp_sec  = 0ll;
    std::string           backup_timestamp_text{};
    SaveSlotCrcHealth     health                = SaveSlotCrcHealth::EmptySlot;
    std::string           health_badge_text{};
    std::string           warning_message{};
};

struct SaveExportConfirmation {
    bool                  pending          = false;
    SaveCardSlot          source_slot      = SaveCardSlot::SlotA;
    std::size_t           entry_index      = 0u;
    std::filesystem::path source_path{};
    std::filesystem::path destination_path{};
    bool                  dest_exists      = false;
    std::string           prompt_text{};
};

struct SaveSlotActionResult {
    bool        ok      = false;
    std::string message{};
};

struct SaveSlotStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_win32_headers      = false;
};

class VjLauncherSaveSlotPanel {
public:
    VjLauncherSaveSlotPanel() = default;

    // Configures Slot A and Slot B root directories.
    void set_slot_directories(const std::filesystem::path& slot_a_dir,
                              const std::filesystem::path& slot_b_dir);

    // Switches active Memory Card slot (Slot A / Slot B).
    void set_active_slot(SaveCardSlot slot) noexcept;
    [[nodiscard]] SaveCardSlot active_slot() const noexcept { return active_slot_; }

    // Scans both Slot A and Slot B directories, checking CRC32 and paired .bak files.
    bool refresh_slots();

    // Lists entries for a specific slot or the currently active slot.
    [[nodiscard]] const std::vector<SaveSlotEntry>& entries_for_slot(SaveCardSlot slot) const noexcept;
    [[nodiscard]] const std::vector<SaveSlotEntry>& active_entries() const noexcept;

    // Selects an entry in the active slot.
    bool select_entry(std::size_t index) noexcept;
    [[nodiscard]] std::size_t selected_entry_index() const noexcept { return selected_index_; }

    // Non-destructive export confirmation workflow (never modifies source save).
    [[nodiscard]] SaveExportConfirmation request_export(std::size_t entry_index,
                                                        const std::filesystem::path& dest_path);
    [[nodiscard]] SaveSlotActionResult confirm_export();
    void cancel_export() noexcept;
    [[nodiscard]] const SaveExportConfirmation& pending_export() const noexcept { return pending_export_; }

    // Restores a corrupt primary save from its verified .bak file (preserving .corrupt copy).
    [[nodiscard]] SaveSlotActionResult restore_entry_from_backup(std::size_t entry_index);

    // IEEE 802.3 CRC32 and clean-room "VJS1" framed container verification helpers.
    [[nodiscard]] static uint32_t compute_crc32(std::span<const uint8_t> bytes) noexcept;
    [[nodiscard]] static std::vector<uint8_t> encode_framed_save(std::span<const uint8_t> payload);
    [[nodiscard]] static bool verify_framed_save(std::span<const uint8_t> raw,
                                                 uint32_t& out_stored_crc,
                                                 uint32_t& out_computed_crc) noexcept;

    [[nodiscard]] static std::filesystem::path backup_path_for(const std::filesystem::path& primary_path);

    // DEC-004 static-only compliance descriptor.
    [[nodiscard]] static constexpr SaveSlotStaticCompliance static_compliance() noexcept {
        return SaveSlotStaticCompliance{true, false, false, false};
    }

private:
    static bool is_save_extension(const std::filesystem::path& p);
    static bool read_file_bytes(const std::filesystem::path& p, std::vector<uint8_t>& out_bytes);
    static bool write_file_bytes(const std::filesystem::path& p, std::span<const uint8_t> bytes);
    static int64_t file_mtime_epoch_sec(const std::filesystem::path& p) noexcept;
    static std::string format_epoch_utc(int64_t epoch_sec);
    static void scan_directory(SaveCardSlot slot,
                               const std::filesystem::path& dir,
                               std::vector<SaveSlotEntry>& out_entries);

    std::filesystem::path       slot_a_dir_{};
    std::filesystem::path       slot_b_dir_{};
    SaveCardSlot                active_slot_    = SaveCardSlot::SlotA;
    std::size_t                 selected_index_ = 0u;
    std::vector<SaveSlotEntry>  slot_a_entries_{};
    std::vector<SaveSlotEntry>  slot_b_entries_{};
    SaveExportConfirmation      pending_export_{};
};

} // namespace vj::launcher
