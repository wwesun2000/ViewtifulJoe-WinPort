#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08 / GVFE08 / GVFP08) — Virtual GameCube CARD
// Memory Card Subsystem (Clean-Room C++20, Zero Copyright Assets)
//
// Features:
//   - Aligned with Dolphin SDK CARD HLE contract (CARDProbeEx / CARDMountAsync
//     / CARDCheck / CARDFreeBlocks / CARDCreateAsync / CARDOpen / CARDReadAsync
//     / CARDWriteAsync / CARDDeleteAsync / CARDClose / CARDUnmount)
//   - Standard 59-block (512 KiB) & 251-block (2 MiB) raw .raw layout:
//       Block 0: Primary + Mirror Header with dual-complement 16-bit checksums
//       Block 1/2: Dual-copy Directory (127 x 64B entries + update counter + checksums)
//       Block 3/4: Dual-copy FAT (free/EOF/bad-block markers + update counter + checksums)
//   - Multi-region GameID isolation (GVFJ08 / GVFE08 / GVFP08 / GVJJ08 / GVJE08 / GVJP08)
//   - Bad-block isolation (0xFFFE) & corrupted header/Dir/FAT auto-recovery
//   - Structured saves/ path indexing & Sweet/KIDS/ADULT progress integrity codec
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::runtime {

enum class CardResult : int32_t {
    Ready       = 0,
    Busy        = -1,
    WrongDevice = -2,
    NoCard      = -3,
    NoFile      = -4,
    IoError     = -5,
    Broken      = -6,
    Exist       = -7,
    NoEnt       = -8,
    InsSpace    = -9,
    NoPerm      = -10,
    Limit       = -11,
    NameTooLong = -12,
    Encoding    = -13,
    Canceled    = -14,
    FatalError  = -128
};

struct CardChecksumPair {
    uint16_t sum     = 0u;
    uint16_t inv_sum = 0u;
};

struct CardFileHandle {
    int32_t     chan      = 0;
    int32_t     file_no   = -1;
    uint32_t    offset    = 0u;
    uint32_t    byte_size = 0u;
    std::string game_id;
    std::string filename;
    bool        is_open   = false;
};

struct CardDirEntryInfo {
    int32_t     file_no     = -1;
    std::string game_id;
    std::string filename;
    uint16_t    first_block = 0u;
    uint16_t    block_count = 0u;
    uint32_t    byte_length = 0u;
    uint32_t    mod_time    = 0u;
};

struct CardCheckReport {
    bool     header_primary_ok  = false;
    bool     header_backup_ok   = false;
    bool     header_recovered   = false;
    bool     dir_a_ok           = false;
    bool     dir_b_ok           = false;
    bool     dir_recovered      = false;
    uint32_t active_dir_block   = 1u;
    bool     fat_a_ok           = false;
    bool     fat_b_ok           = false;
    bool     fat_recovered      = false;
    uint32_t active_fat_block   = 3u;
    uint16_t free_blocks        = 0u;
    uint16_t bad_blocks         = 0u;
    uint32_t valid_file_entries = 0u;
};

enum class VjDifficulty : uint8_t {
    Sweet       = 0u,
    Kids        = 1u,
    Adult       = 2u,
    VRated      = 3u,
    UltraVRated = 4u
};

struct VjProgressRecord {
    std::string  game_id       = "GVFJ08";
    VjDifficulty difficulty    = VjDifficulty::Kids;
    uint8_t      cleared_stage = 0u;   // 0..7
    uint32_t     v_points      = 0u;
    uint8_t      lives         = 3u;
    uint8_t      vfx_gauge_max = 10u;
    uint32_t     unlock_flags  = 0u;   // Mirrors g_sys+0xD4 difficulty unlock bits
    uint32_t     play_time_sec = 0u;
};

// Computes standard GameCube CARD dual-complement 16-bit checksums over big-endian u16 words.
[[nodiscard]] CardChecksumPair compute_gc_card_checksums(std::span<const uint8_t> data) noexcept;

// Resolves a structured relative save image path under saves/ (zero hardcoded drive letters).
// Example: saves/GVFJ08/card_a.raw (slot 0) or saves/GVFE08/card_b.raw (slot 1).
[[nodiscard]] std::string resolve_card_save_path(
    std::string_view saves_root,
    std::string_view game_id,
    int32_t slot_chan = 0
);

// Serializes/deserializes a clean-room Sweet/KIDS/ADULT progress record with integrity checksum.
[[nodiscard]] std::vector<uint8_t> serialize_vj_progress_record(const VjProgressRecord& rec);
[[nodiscard]] std::optional<VjProgressRecord> deserialize_vj_progress_record(std::span<const uint8_t> bytes);

class VjCardMemCard {
public:
    static constexpr uint32_t kSectorSize         = 8192u;
    static constexpr uint32_t kCard59TotalBlocks  = 64u;   // 512 KiB (4 Mbit, 59 user blocks)
    static constexpr uint32_t kCard251TotalBlocks = 256u;  // 2 MiB   (16 Mbit, 251 user blocks)
    static constexpr uint32_t kSystemBlocks       = 5u;    // Header(0) + Dir(1,2) + FAT(3,4)
    static constexpr uint32_t kMaxDirEntries      = 127u;
    static constexpr uint32_t kDirEntryBytes      = 64u;
    static constexpr uint32_t kMaxFileNameLen     = 32u;

    static constexpr uint16_t kFatFree            = 0x0000u;
    static constexpr uint16_t kFatBadBlock        = 0xFFFEu;
    static constexpr uint16_t kFatEof             = 0xFFFFu;

    VjCardMemCard() = default;

    // CARDProbeEx equivalent: reports card capacity in Mbits (4 or 16) and sector size (8192).
    CardResult probe_ex(int32_t& out_mem_size_mbits, int32_t& out_sector_size) const noexcept;

    // CARDMountAsync equivalent: mounts (or formats if missing) a raw memory card image scoped to game_id.
    CardResult mount(
        const std::string& image_path,
        const std::string& game_id,
        bool create_if_missing = true,
        uint32_t total_blocks = kCard59TotalBlocks,
        int32_t chan = 0
    );

    // CARDUnmount equivalent: flushes dirty state and unmounts.
    CardResult unmount();

    // CARDCheck equivalent: validates Header/Dir/FAT checksums and auto-recovers single-copy corruption.
    CardResult check(CardCheckReport* out_report = nullptr);

    // Formats the mounted image cleanly (preserving isolated bad blocks if requested).
    CardResult format(bool preserve_bad_blocks = true);

    // CARDFreeBlocks equivalent: reports remaining free bytes and free directory entries.
    CardResult free_blocks(int32_t& out_bytes_not_used, int32_t& out_files_not_used) const noexcept;

    // CARDCreateAsync / CARDOpen / CARDReadAsync / CARDWriteAsync / CARDDeleteAsync / CARDClose equivalents.
    CardResult create(const std::string& filename, uint32_t byte_size, CardFileHandle& out_handle);
    CardResult open(const std::string& filename, CardFileHandle& out_handle) const;
    CardResult read(const CardFileHandle& handle, uint8_t* dst, uint32_t length, uint32_t offset) const;
    CardResult write(const CardFileHandle& handle, const uint8_t* src, uint32_t length, uint32_t offset);
    CardResult delete_file(const std::string& filename);
    CardResult close(CardFileHandle& handle) const noexcept;

    // Switches active 6-character GameID (e.g. GVFJ08 / GVFE08 / GVFP08) on the same mounted card.
    bool set_active_game_id(const std::string& game_id);
    const std::string& active_game_id() const noexcept { return active_game_id_; }

    // Bad-block isolation management.
    CardResult mark_bad_block(uint16_t block_index);
    uint16_t bad_block_count() const noexcept;

    // Inspection & persistence helpers.
    bool is_mounted() const noexcept { return mounted_; }
    uint32_t total_blocks() const noexcept { return total_blocks_; }
    const std::string& image_path() const noexcept { return image_path_; }
    std::vector<CardDirEntryInfo> list_files(bool all_regions = false) const;
    CardResult flush();

    // Raw image access for deterministic diagnostics and fault-injection tests.
    const std::vector<uint8_t>& raw_image() const noexcept { return raw_image_; }
    std::vector<uint8_t>& raw_image_mutable() noexcept { return raw_image_; }

private:
    static std::string normalize_game_id(std::string_view gid);
    bool verify_header_slice(size_t base_off) const noexcept;
    void write_header_block();
    bool verify_dir_block(uint32_t block_idx, uint16_t& out_update_cnt) const noexcept;
    bool verify_fat_block(uint32_t block_idx, uint16_t& out_update_cnt) const noexcept;
    void stamp_and_mirror_dir();
    void stamp_and_mirror_fat();
    uint16_t fat_get(uint32_t fat_block, uint16_t block_idx) const noexcept;
    void fat_set(uint32_t fat_block, uint16_t block_idx, uint16_t val) noexcept;
    uint16_t count_free_blocks_in_fat(uint32_t fat_block) const noexcept;
    uint16_t count_bad_blocks_in_fat(uint32_t fat_block) const noexcept;
    int32_t find_dir_entry_for_active_game(const std::string& filename) const;
    bool allocate_chain(uint16_t blocks_needed, uint16_t& out_first_block);
    void free_chain(uint16_t first_block, uint16_t expected_blocks);
    bool collect_chain(uint16_t first_block, uint16_t expected_blocks, std::vector<uint16_t>& out_blocks) const;

    bool                 mounted_        = false;
    int32_t              chan_           = 0;
    uint32_t             total_blocks_   = kCard59TotalBlocks;
    uint32_t             active_dir_blk_ = 1u;
    uint32_t             active_fat_blk_ = 3u;
    uint32_t             logical_clock_  = 1u;
    std::string          image_path_;
    std::string          active_game_id_ = "GVFJ08";
    std::vector<uint8_t> raw_image_;
};

} // namespace vj::runtime
