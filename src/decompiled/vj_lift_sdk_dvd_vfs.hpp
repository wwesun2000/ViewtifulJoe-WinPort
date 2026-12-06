#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK:
//   dvd.o / dvdfs.o / dvdlow.o / dvdqueue.o / dvderror.o / fstload.o / fileserver.o
// Every 0x80xxxxxx entry-point address is verified verbatim against
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json (GVFJ08 Rev 0).
// Standalone C++20, zero fabricated addresses, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace sdk_dvd_anchors {

// dvdfs.o (8 verified symbols)
inline constexpr uint32_t kDVDFSInit                  = 0x801C8EA0u;
inline constexpr uint32_t kDVDConvertPathToEntrynum   = 0x801C8ED8u;
inline constexpr uint32_t kDVDFastOpen                = 0x801C91CCu;
inline constexpr uint32_t kDVDOpen                    = 0x801C9240u;
inline constexpr uint32_t kDVDClose                   = 0x801C9308u;
inline constexpr uint32_t kEntryToPath                = 0x801C932Cu;
inline constexpr uint32_t kDVDGetCurrentDir           = 0x801C948Cu;
inline constexpr uint32_t kDVDReadAsyncPrio           = 0x801C9550u;

// dvd.o (41 verified symbols)
inline constexpr uint32_t kDVDInit                    = 0x801C9650u;
inline constexpr uint32_t kStateReadingFST            = 0x801C971Cu;
inline constexpr uint32_t kCbForStateReadingFST       = 0x801C97B0u;
inline constexpr uint32_t kCbForStateError            = 0x801C983Cu;
inline constexpr uint32_t kStateTimeout               = 0x801C98E8u;
inline constexpr uint32_t kStateGettingError          = 0x801C991Cu;
inline constexpr uint32_t kCategorizeError            = 0x801C9944u;
inline constexpr uint32_t kCbForStateGettingError     = 0x801C99F8u;
inline constexpr uint32_t kCbForUnrecoveredError      = 0x801C9C8Cu;
inline constexpr uint32_t kCbForUnrecoveredErrorRetry = 0x801C9CF4u;
inline constexpr uint32_t kStateGoToRetry             = 0x801C9D8Cu;
inline constexpr uint32_t kCbForStateGoToRetry        = 0x801C9DB4u;
inline constexpr uint32_t kStateCheckID               = 0x801C9F0Cu;
inline constexpr uint32_t kStateCheckID3              = 0x801C9FECu;
inline constexpr uint32_t kStateCheckID2a             = 0x801CA020u;
inline constexpr uint32_t kCbForStateCheckID2a        = 0x801CA054u;
inline constexpr uint32_t kStateCheckID2              = 0x801CA0C8u;
inline constexpr uint32_t kCbForStateCheckID1         = 0x801CA100u;
inline constexpr uint32_t kCbForStateCheckID2         = 0x801CA214u;
inline constexpr uint32_t kCbForStateCheckID3         = 0x801CA2F8u;
inline constexpr uint32_t kDVDAlarmHandler            = 0x801CA3F4u;
inline constexpr uint32_t kStateCoverClosed           = 0x801CA438u;
inline constexpr uint32_t kStateCoverClosedCMD        = 0x801CA504u;
inline constexpr uint32_t kCbForStateCoverClosed      = 0x801CA534u;
inline constexpr uint32_t kStateMotorStopped          = 0x801CA5A4u;
inline constexpr uint32_t kCbForStateMotorStopped     = 0x801CA5CCu;
inline constexpr uint32_t kStateReady                 = 0x801CA6B0u;
inline constexpr uint32_t kDVDReadAbsAsyncPrio        = 0x801CB238u;
inline constexpr uint32_t kDVDReadAbsAsyncForBS       = 0x801CB314u;
inline constexpr uint32_t kDVDReadDiskID              = 0x801CB3E4u;
inline constexpr uint32_t kDVDCancelStreamAsync       = 0x801CB4B8u;
inline constexpr uint32_t kDVDInquiryAsync            = 0x801CB574u;
inline constexpr uint32_t kDVDReset                   = 0x801CB644u;
inline constexpr uint32_t kDVDGetCommandBlockStatus   = 0x801CB688u;
inline constexpr uint32_t kDVDGetDriveStatus          = 0x801CB6D4u;
inline constexpr uint32_t kDVDSetAutoInvalidation     = 0x801CB780u;
inline constexpr uint32_t kDVDResume                  = 0x801CB790u;
inline constexpr uint32_t kDVDCancel                  = 0x801CBA5Cu;
inline constexpr uint32_t kDVDCancelAllAsync          = 0x801CBB2Cu;
inline constexpr uint32_t kDVDGetCurrentDiskID        = 0x801CBC18u;
inline constexpr uint32_t kDVDPrepareResetAsync       = 0x801CBD18u;

// dvdlow.o (19 verified symbols)
inline constexpr uint32_t kDVDInterruptHandler        = 0x801CC56Cu;
inline constexpr uint32_t kDVDLowAlarmHandler         = 0x801CC84Cu;
inline constexpr uint32_t kDVDLowAlarmTimeout         = 0x801CC8D0u;
inline constexpr uint32_t kDVDLowReadInternal         = 0x801CC940u;
inline constexpr uint32_t kSeekTwiceBeforeRead        = 0x801CCA50u;
inline constexpr uint32_t kDVDLowRead                 = 0x801CCAD0u;
inline constexpr uint32_t kDVDLowSeek                 = 0x801CCD68u;
inline constexpr uint32_t kDVDLowWaitCoverClose       = 0x801CCDFCu;
inline constexpr uint32_t kDVDLowReadDiskID           = 0x801CCE28u;
inline constexpr uint32_t kDVDLowStopMotor            = 0x801CCECCu;
inline constexpr uint32_t kDVDLowRequestError         = 0x801CCF58u;
inline constexpr uint32_t kDVDLowInquiry              = 0x801CCFE4u;
inline constexpr uint32_t kDVDLowAudioStream          = 0x801CD080u;
inline constexpr uint32_t kDVDLowRequestAudioStatus   = 0x801CD118u;
inline constexpr uint32_t kDVDLowAudioBufferConfig    = 0x801CD1A4u;
inline constexpr uint32_t kDVDLowReset                = 0x801CD240u;
inline constexpr uint32_t kDVDLowBreak                = 0x801CD2FCu;
inline constexpr uint32_t kDVDLowClearCallback        = 0x801CD310u;
inline constexpr uint32_t kDVDLowSetWAType            = 0x801CD328u;

// dvdqueue.o (5 verified symbols)
inline constexpr uint32_t kDVDClearWaitingQueue       = 0x801CBE34u;
inline constexpr uint32_t kDVDPushWaitingQueue        = 0x801CBE6Cu;
inline constexpr uint32_t kDVDPopWaitingQueue         = 0x801CBED4u;
inline constexpr uint32_t kDVDCheckWaitingQueue       = 0x801CBF74u;
inline constexpr uint32_t kDVDDequeueWaitingQueue     = 0x801CBFCCu;

// dvderror.o (2 verified symbols)
inline constexpr uint32_t kErrorCode2Num              = 0x801CC02Cu;
inline constexpr uint32_t kDVDStoreErrorCode          = 0x801CC148u;

// fstload.o (2 verified symbols)
inline constexpr uint32_t kFstLoadCallback            = 0x801CC2ECu;
inline constexpr uint32_t kFstLoad                    = 0x801CC3C4u;

// fileserver.o (1 verified symbol)
inline constexpr uint32_t kFileServerEntry            = 0x801B33A0u;

inline constexpr size_t kTotalVerifiedSymbols         = 78u;

} // namespace sdk_dvd_anchors

struct VirtualFstEntry {
    int32_t              entrynum    = 0;
    std::string          path{};
    uint32_t             disc_offset = 0u;
    std::vector<uint8_t> payload{};
};

struct DvdVfsState {
    static constexpr size_t   kQueuePriorities = 4u;
    static constexpr uint32_t kDiskIdVa        = vj::runtime::kGcRamBase + 0x00000000u;

    bool        dvd_initialized      = false;
    bool        dvdfs_initialized    = false;
    bool        fst_loaded           = false;
    bool        auto_invalidation    = true;
    int32_t     drive_status         = 0; // DVD_STATE_END (ready)
    uint32_t    last_error_code      = 0u;
    uint32_t    wa_type              = 0u;
    uint32_t    audio_stream_enabled = 0u;
    uint32_t    low_read_calls       = 0u;
    uint32_t    low_seek_calls       = 0u;
    uint64_t    total_bytes_read     = 0ull;
    std::string current_dir          = "/";

    std::vector<VirtualFstEntry> fst_entries{};
    std::array<std::deque<uint32_t>, kQueuePriorities> waiting_queues{};

    void reset() noexcept;
    int32_t add_virtual_file(std::string path, uint32_t disc_offset, std::vector<uint8_t> payload);
};

struct DvdVfsExecContext {
    DvdVfsState*             state = nullptr;
    vj::runtime::PPCContext* ctx   = nullptr;
    vj::runtime::Memory*     mem   = nullptr;
};

[[nodiscard]] size_t register_dvd_vfs_known_entries(DecompDispatchRegistry& reg);
[[nodiscard]] size_t register_dvd_vfs_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

// Direct C++ entry points
int32_t lift_dvd_convert_path_to_entrynum(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_dvd_fast_open(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_dvd_open(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_dvd_read_async_prio(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_dvd_push_waiting_queue(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_dvd_pop_waiting_queue(DvdVfsState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);

} // namespace vj::decompiled
