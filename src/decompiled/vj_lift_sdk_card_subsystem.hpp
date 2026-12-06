#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK:
//   CARDBios.o / CARDCheck.o / CARDMount.o / CARDCreate.o /
//   CARDRead.o / CARDWrite.o / CARDFormat.o
// Every 0x80xxxxxx entry-point address is verified verbatim against
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json (GVFJ08 Rev 0).
// Standalone C++20, zero fabricated addresses, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace sdk_card_anchors {

// CARDBios.o (24 verified symbols)
inline constexpr uint32_t kCARDSyncCallback       = 0x801E02C0u;
inline constexpr uint32_t kCARDExtHandler         = 0x801E02F4u;
inline constexpr uint32_t kCARDExiHandler         = 0x801E03CCu;
inline constexpr uint32_t kCARDTxHandler          = 0x801E04E4u;
inline constexpr uint32_t kCARDUnlockedHandler    = 0x801E058Cu;
inline constexpr uint32_t kCARDEnableInterrupt    = 0x801E0610u;
inline constexpr uint32_t kCARDReadStatus         = 0x801E06D0u;
inline constexpr uint32_t kCARDClearStatus        = 0x801E07C0u;
inline constexpr uint32_t kCARDTimeoutHandler     = 0x801E086Cu;
inline constexpr uint32_t kCARDRetry              = 0x801E0910u;
inline constexpr uint32_t kCARDUnlockedCallback   = 0x801E0B3Cu;
inline constexpr uint32_t kCARDStart              = 0x801E0C4Cu;
inline constexpr uint32_t kCARDReadSegment        = 0x801E0E00u;
inline constexpr uint32_t kCARDWritePage          = 0x801E0F34u;
inline constexpr uint32_t kCARDEraseSector        = 0x801E1050u;
inline constexpr uint32_t kCARDInit               = 0x801E1130u;
inline constexpr uint32_t kCARDGetFontEncode      = 0x801E11DCu;
inline constexpr uint32_t kCARDSetDiskID          = 0x801E11E4u;
inline constexpr uint32_t kCARDGetControlBlock    = 0x801E121Cu;
inline constexpr uint32_t kCARDPutControlBlock    = 0x801E12D4u;
inline constexpr uint32_t kCARDGetResultCode      = 0x801E1338u;
inline constexpr uint32_t kCARDFreeBlocks         = 0x801E1368u;
inline constexpr uint32_t kCARDSync               = 0x801E14B8u;
inline constexpr uint32_t kCARDOnReset            = 0x801E1550u;

// CARDCheck.o (7 verified symbols)
inline constexpr uint32_t kCARDCheckSum           = 0x801E1C08u;
inline constexpr uint32_t kVerifyID               = 0x801E1DB8u;
inline constexpr uint32_t kVerifyDir              = 0x801E203Cu;
inline constexpr uint32_t kVerifyFAT              = 0x801E227Cu;
inline constexpr uint32_t kCARDVerify             = 0x801E2500u;
inline constexpr uint32_t kCARDCheckExAsync       = 0x801E258Cu;
inline constexpr uint32_t kCARDCheck              = 0x801E2B1Cu;

// CARDMount.o (7 verified symbols)
inline constexpr uint32_t kIsCard                 = 0x801E2B70u;
inline constexpr uint32_t kCARDProbeEx            = 0x801E2C3Cu;
inline constexpr uint32_t kDoMount                = 0x801E2DB8u;
inline constexpr uint32_t kCARDMountCallback      = 0x801E31C8u;
inline constexpr uint32_t kCARDMountAsync         = 0x801E3300u;
inline constexpr uint32_t kDoUnmount              = 0x801E34A0u;
inline constexpr uint32_t kCARDUnmount            = 0x801E353Cu;

// CARDCreate.o (2 verified symbols)
inline constexpr uint32_t kCreateCallbackFat      = 0x801E41CCu;
inline constexpr uint32_t kCARDCreateAsync        = 0x801E42FCu;

// CARDRead.o (3 verified symbols)
inline constexpr uint32_t kCARDSeek               = 0x801E451Cu;
inline constexpr uint32_t kReadCallback           = 0x801E46D4u;
inline constexpr uint32_t kCARDReadAsync          = 0x801E4804u;

// CARDWrite.o (3 verified symbols)
inline constexpr uint32_t kWriteCallback          = 0x801E494Cu;
inline constexpr uint32_t kEraseCallback          = 0x801E4ABCu;
inline constexpr uint32_t kCARDWriteAsync         = 0x801E4B6Cu;

// CARDFormat.o (3 verified symbols)
inline constexpr uint32_t kFormatCallback         = 0x801E35E8u;
inline constexpr uint32_t kCARDFormatRegionAsync  = 0x801E372Cu;
inline constexpr uint32_t kCARDFormatAsync        = 0x801E3D84u;

inline constexpr size_t kTotalVerifiedSymbols     = 49u;

} // namespace sdk_card_anchors

namespace card_result {
inline constexpr int32_t kReady      =  0;
inline constexpr int32_t kBusy       = -1;
inline constexpr int32_t kWrongDev   = -2;
inline constexpr int32_t kNoCard     = -3;
inline constexpr int32_t kNoFile     = -4;
inline constexpr int32_t kIoError    = -5;
inline constexpr int32_t kBroken     = -6;
inline constexpr int32_t kExist      = -7;
inline constexpr int32_t kNoEnt      = -8;
inline constexpr int32_t kInsSpace   = -9;
inline constexpr int32_t kNoPerm     = -10;
inline constexpr int32_t kLimit      = -11;
inline constexpr int32_t kNameTooLng = -12;
inline constexpr int32_t kEncoding   = -13;
inline constexpr int32_t kFatal      = -128;
} // namespace card_result

struct VirtualCardFile {
    bool                 used        = false;
    std::string          filename{};
    uint32_t             byte_length = 0u;
    uint32_t             start_block = 0u;
    uint32_t             block_count = 0u;
    std::vector<uint8_t> data{};
};

struct VirtualCardSlot {
    static constexpr uint32_t kSectorSize      = 8192u;
    static constexpr uint32_t kMemSizeMb       = 4u;   // 4 Mbit = 512 KB (59 user blocks)
    static constexpr uint32_t kTotalUserBlocks = 59u;
    static constexpr size_t   kMaxFiles        = 127u;

    bool     inserted         = false;
    bool     mounted          = false;
    bool     formatted        = false;
    bool     locked           = false;
    int32_t  last_result      = card_result::kNoCard;
    uint32_t work_area_va     = 0u;
    uint32_t disk_id_va       = 0u;
    uint16_t encode           = 1u; // Shift-JIS
    uint8_t  status_reg       = 0x01u; // READY
    uint32_t free_blocks      = kTotalUserBlocks;
    uint32_t read_ops         = 0u;
    uint32_t write_ops        = 0u;
    uint32_t erase_ops        = 0u;
    std::array<VirtualCardFile, kMaxFiles> files{};
};

struct CardSubsystemState {
    static constexpr size_t kNumSlots = 2u;

    bool     initialized  = false;
    uint16_t font_encode  = 1u; // Shift-JIS
    std::array<VirtualCardSlot, kNumSlots> slots{};

    void reset() noexcept;
};

struct CardSubsystemExecContext {
    CardSubsystemState*      state = nullptr;
    vj::runtime::PPCContext* ctx   = nullptr;
    vj::runtime::Memory*     mem   = nullptr;
};

[[nodiscard]] size_t register_card_subsystem_known_entries(DecompDispatchRegistry& reg);
[[nodiscard]] size_t register_card_subsystem_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

// Direct C++ entry points
int32_t lift_card_mount_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_card_format_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_card_create_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_card_read_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_card_write_async(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_card_checksum(CardSubsystemState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);

} // namespace vj::decompiled
