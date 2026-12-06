#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Lifted Dolphin Memory Card Extended SDK Units:
//   CARDBlock.o (6), CARDDelete.o (2), CARDDir.o (4), CARDOpen.o (6),
//   CARDRdwr.o (2), CARDStat.o (3), CARDUnlock.o (6) — 29 verified symbols.
// Every 0x80xxxxxx entry address is verbatim from re_data/vj_sdk_matches.json
// and verified present in re_data/vj_text_symbols.json (.text 0x80003100..0x801F6760).
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero <windows.h> dependency.
// ============================================================================

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_card_multislot_broker.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::decompiled {

struct CardAdvSdkEntryDescriptor {
    uint32_t         ppc_va = 0u;
    uint32_t         byte_size = 0u;
    const char*      unit_name = "";
    const char*      symbol_name = "";
    LiftedDispatchFn handler = nullptr;
};

struct CardAdvDirEntry {
    bool        in_use         = false;
    bool        opened         = false;
    bool        is_public      = true;
    std::string game_id{"GVFJ08"};
    std::string filename{};
    uint16_t    start_block    = 0xFFFFu;
    uint16_t    block_count    = 0u;
    uint32_t    byte_length    = 0u;
    uint32_t    icon_addr      = 0u;
    uint32_t    comment_addr   = 0u;
    uint8_t     banner_format  = 1u;
    uint8_t     icon_format    = 1u;
    uint8_t     permissions    = 0x04u; // CARD_ATTR_PUBLIC
    uint32_t    icon_offset    = 0u;
    std::vector<uint8_t> data{};
};

struct CardAdvSlotMetrics {
    uint8_t  slot_index        = 0u;
    bool     mounted           = false;
    bool     unlocked          = false;
    uint16_t total_user_blocks = 59u;
    uint16_t free_blocks       = 59u;
    uint32_t active_files      = 0u;
    uint32_t fat_updates       = 0u;
    uint32_t dir_updates       = 0u;
    uint64_t bytes_read        = 0ull;
    uint64_t bytes_written     = 0ull;
};

class VjLiftSdkCardAdvanced {
public:
    static constexpr uint32_t kTextStart = 0x80003100u;
    static constexpr uint32_t kTextEnd   = 0x801F6760u;

    // CARDBlock.o (6)
    static constexpr uint32_t kVaCARDGetFatBlock       = 0x801E15A0u;
    static constexpr uint32_t kVaCARDBlockWriteCb      = 0x801E15A8u;
    static constexpr uint32_t kVaCARDBlockEraseCb      = 0x801E167Cu;
    static constexpr uint32_t kVaCARDAllocBlock        = 0x801E1744u;
    static constexpr uint32_t kVaCARDFreeBlock         = 0x801E185Cu;
    static constexpr uint32_t kVaCARDUpdateFatBlock    = 0x801E18F8u;

    // CARDDelete.o (2)
    static constexpr uint32_t kVaCARDDeleteCallback    = 0x801E4C80u;
    static constexpr uint32_t kVaCARDDeleteAsync       = 0x801E4D24u;

    // CARDDir.o (4)
    static constexpr uint32_t kVaCARDGetDirBlock       = 0x801E19A4u;
    static constexpr uint32_t kVaCARDDirWriteCb        = 0x801E19ACu;
    static constexpr uint32_t kVaCARDDirEraseCb        = 0x801E1A7Cu;
    static constexpr uint32_t kVaCARDUpdateDir         = 0x801E1B44u;

    // CARDOpen.o (6)
    static constexpr uint32_t kVaCARDCompareFileName   = 0x801E3DCCu;
    static constexpr uint32_t kVaCARDAccess            = 0x801E3E34u;
    static constexpr uint32_t kVaCARDIsPublic          = 0x801E3ECCu;
    static constexpr uint32_t kVaCARDGetFileNo         = 0x801E3EFCu;
    static constexpr uint32_t kVaCARDOpen              = 0x801E404Cu;
    static constexpr uint32_t kVaCARDIsOpened          = 0x801E41C4u;

    // CARDRdwr.o (2)
    static constexpr uint32_t kVaCARDRead              = 0x801E6608u;
    static constexpr uint32_t kVaCARDWrite             = 0x801E6748u;

    // CARDStat.o (3)
    static constexpr uint32_t kVaCARDUpdateIconOffsets = 0x801E4E34u;
    static constexpr uint32_t kVaCARDGetStatus         = 0x801E502Cu;
    static constexpr uint32_t kVaCARDSetStatusAsync    = 0x801E5158u;

    // CARDUnlock.o (6)
    static constexpr uint32_t kVaCARDBitrev            = 0x801E52CCu;
    static constexpr uint32_t kVaCARDReadArrayUnlock   = 0x801E5438u;
    static constexpr uint32_t kVaCARDDummyLen          = 0x801E557Cu;
    static constexpr uint32_t kVaCARDUnlock            = 0x801E5640u;
    static constexpr uint32_t kVaCARDUnlockInitCb      = 0x801E6198u;
    static constexpr uint32_t kVaCARDUnlockDoneCb      = 0x801E6208u;

    static constexpr uint16_t kFatFreeEntry            = 0x0000u;
    static constexpr uint16_t kFatEndOfChain           = 0xFFFFu;
    static constexpr size_t   kVerifiedEntryCount      = 29u;

    VjLiftSdkCardAdvanced();

    void reset();
    vj::runtime::CardBrokerStatus mount_slot(
        uint8_t slot,
        vj::runtime::CardBrokerCapacity cap = vj::runtime::CardBrokerCapacity::Blocks59
    );
    vj::runtime::CardBrokerStatus unlock_slot(uint8_t slot, uint32_t card_id = 0x00000004u);

    // FAT block allocation / deallocation (__CARDAllocBlock / __CARDFreeBlock)
    int32_t alloc_blocks(uint8_t slot, uint16_t block_count, uint16_t& out_start_block);
    vj::runtime::CardBrokerStatus free_block_chain(uint8_t slot, uint16_t start_block);
    [[nodiscard]] uint16_t free_block_count(uint8_t slot) const noexcept;

    // File lifecycle: create/open/stat/rename/read/write/delete
    vj::runtime::CardBrokerStatus create_file(
        uint8_t slot,
        std::string_view filename,
        uint32_t byte_length,
        int32_t& out_file_no,
        std::string_view game_id = "GVFJ08"
    );
    vj::runtime::CardBrokerStatus open_file(uint8_t slot, std::string_view filename, int32_t& out_file_no);
    vj::runtime::CardBrokerStatus close_file(uint8_t slot, int32_t file_no);
    [[nodiscard]] bool is_file_opened(uint8_t slot, int32_t file_no) const noexcept;
    [[nodiscard]] int32_t find_file_no(uint8_t slot, std::string_view filename) const noexcept;

    vj::runtime::CardBrokerStatus write_file_data(
        uint8_t slot,
        int32_t file_no,
        uint32_t offset,
        const std::vector<uint8_t>& src
    );
    vj::runtime::CardBrokerStatus read_file_data(
        uint8_t slot,
        int32_t file_no,
        uint32_t offset,
        uint32_t length,
        std::vector<uint8_t>& out_dst
    );

    vj::runtime::CardBrokerStatus get_status(uint8_t slot, int32_t file_no, CardAdvDirEntry& out_stat) const;
    vj::runtime::CardBrokerStatus set_status(uint8_t slot, int32_t file_no, const CardAdvDirEntry& new_stat);
    vj::runtime::CardBrokerStatus rename_file(uint8_t slot, std::string_view old_name, std::string_view new_name);
    vj::runtime::CardBrokerStatus delete_file(uint8_t slot, std::string_view filename);

    // Pure helpers from CARDUnlock.o & CARDOpen.o
    [[nodiscard]] static uint32_t bitrev32(uint32_t val) noexcept;
    [[nodiscard]] static uint32_t dummy_unlock_len(uint32_t seed) noexcept;
    [[nodiscard]] static bool compare_filename(std::string_view a, std::string_view b) noexcept;

    [[nodiscard]] CardAdvSlotMetrics slot_metrics(uint8_t slot) const noexcept;

    [[nodiscard]] static const std::array<CardAdvSdkEntryDescriptor, kVerifiedEntryCount>& descriptors() noexcept;
    [[nodiscard]] static size_t register_known_entries(DecompDispatchRegistry& registry);
    [[nodiscard]] static size_t register_all_handlers(
        DecompDispatchRegistry& registry,
        bool allow_override = false
    );

private:
    struct CardSlot {
        bool                              mounted        = false;
        bool                              unlocked       = false;
        uint32_t                          card_id        = 0u;
        vj::runtime::CardBrokerCapacity   capacity       = vj::runtime::CardBrokerCapacity::Blocks59;
        uint16_t                          total_blocks   = 59u;
        uint16_t                          free_blocks    = 59u;
        std::vector<uint16_t>             fat{};
        std::vector<CardAdvDirEntry>      dir{};
        uint32_t                          fat_updates    = 0u;
        uint32_t                          dir_updates    = 0u;
        uint64_t                          bytes_read     = 0ull;
        uint64_t                          bytes_written  = 0ull;
    };

    static VjLiftSdkCardAdvanced* as_self(void* user_ctx) noexcept;
    static uint32_t compute_icon_offset(const CardAdvDirEntry& e) noexcept;

    static int32_t thunk_get_fat_block(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_block_write_cb(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_block_erase_cb(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_alloc_block(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_free_block(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_update_fat(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_delete_cb(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_delete_async(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_dir_block(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dir_write_cb(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dir_erase_cb(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_update_dir(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_compare_filename(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_card_access(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_card_is_public(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_card_get_file_no(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_card_open(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_card_is_opened(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_card_read(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_card_write(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_update_icon_offsets(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_status(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_set_status_async(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_bitrev(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_read_array_unlock(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dummy_len(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_card_unlock(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_unlock_init_cb(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_unlock_done_cb(void* ctx, uint32_t a0, uint32_t a1);

    std::array<CardSlot, vj::runtime::kCardBrokerSlotCount> slots_{};
};

} // namespace vj::decompiled
