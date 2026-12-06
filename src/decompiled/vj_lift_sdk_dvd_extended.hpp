#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Lifted Dolphin DVD Extended SDK Units:
//   dvdFatal.o (1), dvdidutils.o (1), dummy.o (1), dvd.o (41), dvdqueue.o (5)
//   Total: 49 verified symbols.
// Every 0x80xxxxxx entry address is verbatim from re_data/vj_sdk_matches.json
// and verified present in re_data/vj_text_symbols.json (.text 0x80003100..0x801F6760).
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero <windows.h> dependency.
// ============================================================================

#include "decompiled/vj_decomp_dispatch_registry.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj::decompiled {

struct DvdExtSdkEntryDescriptor {
    uint32_t         ppc_va = 0u;
    uint32_t         byte_size = 0u;
    const char*      unit_name = "";
    const char*      symbol_name = "";
    LiftedDispatchFn handler = nullptr;
};

// Standard Dolphin DVD drive/command block state codes
enum class DvdExtDriveState : int32_t {
    FatalError   = -1,
    End          = 0,
    Busy         = 1,
    Waiting      = 2,
    Covering     = 3,
    NoDisk       = 4,
    CoverOpen    = 5,
    WrongDisk    = 6,
    MotorStopped = 7,
    Paused       = 8,
    Ignored      = 9,
    Canceled     = 10,
    Retry        = 11
};

// Dolphin DVDDiskID (32 bytes: gameName[4], company[2], diskNumber, gameVersion, streaming, streamingBufSize)
struct DvdExtDiskId {
    std::array<char, 4u> game_name{'G', 'V', 'F', 'J'};
    std::array<char, 2u> company{'0', '8'};
    uint8_t              disk_number        = 0u;
    uint8_t              game_version       = 0u;
    uint8_t              streaming          = 0u;
    uint8_t              streaming_buf_size = 0u;
};

struct DvdExtQueueItem {
    uint32_t block_id = 0u;
    uint8_t  priority = 2u; // 0 = highest .. 3 = lowest
    uint32_t offset   = 0u;
    uint32_t length   = 0u;
};

struct DvdExtStats {
    bool             initialized         = false;
    bool             auto_invalidation   = true;
    bool             fatal_message_shown = false;
    DvdExtDriveState drive_state         = DvdExtDriveState::End;
    uint32_t         last_error_code     = 0u;
    uint32_t         last_error_category = 0u;
    uint64_t         reads_queued        = 0ull;
    uint64_t         reads_popped        = 0ull;
    uint64_t         reads_canceled      = 0ull;
    uint64_t         stream_cancels      = 0ull;
    uint64_t         inquiries_completed = 0ull;
    uint64_t         resets_completed    = 0ull;
    uint64_t         dummy_writes        = 0ull;
};

class VjLiftSdkDvdExtended {
public:
    static constexpr uint32_t kTextStart = 0x80003100u;
    static constexpr uint32_t kTextEnd   = 0x801F6760u;

    // dvdFatal.o (1)
    static constexpr uint32_t kVaDVDPrintFatalMessage       = 0x801CC2BCu;
    // dvdidutils.o (1)
    static constexpr uint32_t kVaDVDCompareDiskID           = 0x801CC1C4u;
    // dummy.o (1)
    static constexpr uint32_t kVaDummyWrite                 = 0x801B3D4Cu;

    // dvd.o (41)
    static constexpr uint32_t kVaDVDInit                    = 0x801C9650u;
    static constexpr uint32_t kVaStateReadingFST            = 0x801C971Cu;
    static constexpr uint32_t kVaCbForStateReadingFST       = 0x801C97B0u;
    static constexpr uint32_t kVaCbForStateError            = 0x801C983Cu;
    static constexpr uint32_t kVaStateTimeout               = 0x801C98E8u;
    static constexpr uint32_t kVaStateGettingError          = 0x801C991Cu;
    static constexpr uint32_t kVaCategorizeError            = 0x801C9944u;
    static constexpr uint32_t kVaCbForStateGettingError     = 0x801C99F8u;
    static constexpr uint32_t kVaCbForUnrecoveredError      = 0x801C9C8Cu;
    static constexpr uint32_t kVaCbForUnrecoveredErrorRetry = 0x801C9CF4u;
    static constexpr uint32_t kVaStateGoToRetry             = 0x801C9D8Cu;
    static constexpr uint32_t kVaCbForStateGoToRetry        = 0x801C9DB4u;
    static constexpr uint32_t kVaStateCheckID               = 0x801C9F0Cu;
    static constexpr uint32_t kVaStateCheckID3              = 0x801C9FECu;
    static constexpr uint32_t kVaStateCheckID2a             = 0x801CA020u;
    static constexpr uint32_t kVaCbForStateCheckID2a        = 0x801CA054u;
    static constexpr uint32_t kVaStateCheckID2              = 0x801CA0C8u;
    static constexpr uint32_t kVaCbForStateCheckID1         = 0x801CA100u;
    static constexpr uint32_t kVaCbForStateCheckID2         = 0x801CA214u;
    static constexpr uint32_t kVaCbForStateCheckID3         = 0x801CA2F8u;
    static constexpr uint32_t kVaAlarmHandler               = 0x801CA3F4u;
    static constexpr uint32_t kVaStateCoverClosed           = 0x801CA438u;
    static constexpr uint32_t kVaStateCoverClosedCMD        = 0x801CA504u;
    static constexpr uint32_t kVaCbForStateCoverClosed      = 0x801CA534u;
    static constexpr uint32_t kVaStateMotorStopped          = 0x801CA5A4u;
    static constexpr uint32_t kVaCbForStateMotorStopped     = 0x801CA5CCu;
    static constexpr uint32_t kVaStateReady                 = 0x801CA6B0u;
    static constexpr uint32_t kVaDVDReadAbsAsyncPrio        = 0x801CB238u;
    static constexpr uint32_t kVaDVDReadAbsAsyncForBS       = 0x801CB314u;
    static constexpr uint32_t kVaDVDReadDiskID              = 0x801CB3E4u;
    static constexpr uint32_t kVaDVDCancelStreamAsync       = 0x801CB4B8u;
    static constexpr uint32_t kVaDVDInquiryAsync            = 0x801CB574u;
    static constexpr uint32_t kVaDVDReset                   = 0x801CB644u;
    static constexpr uint32_t kVaDVDGetCommandBlockStatus   = 0x801CB688u;
    static constexpr uint32_t kVaDVDGetDriveStatus          = 0x801CB6D4u;
    static constexpr uint32_t kVaDVDSetAutoInvalidation     = 0x801CB780u;
    static constexpr uint32_t kVaDVDResume                  = 0x801CB790u;
    static constexpr uint32_t kVaDVDCancel                  = 0x801CBA5Cu;
    static constexpr uint32_t kVaDVDCancelAllAsync          = 0x801CBB2Cu;
    static constexpr uint32_t kVaDVDGetCurrentDiskID        = 0x801CBC18u;
    static constexpr uint32_t kVaDVDPrepareResetAsync       = 0x801CBD18u;

    // dvdqueue.o (5)
    static constexpr uint32_t kVaDVDClearWaitingQueue       = 0x801CBE34u;
    static constexpr uint32_t kVaDVDPushWaitingQueue        = 0x801CBE6Cu;
    static constexpr uint32_t kVaDVDPopWaitingQueue         = 0x801CBED4u;
    static constexpr uint32_t kVaDVDCheckWaitingQueue       = 0x801CBF74u;
    static constexpr uint32_t kVaDVDDequeueWaitingQueue     = 0x801CBFCCu;

    static constexpr uint8_t kPriorityLevels    = 4u; // 0 (highest) .. 3 (lowest)
    static constexpr size_t  kVerifiedEntryCount = 49u;

    VjLiftSdkDvdExtended();

    void reset();
    void dvd_init();
    void set_current_disk_id(const DvdExtDiskId& id) noexcept { current_disk_id_ = id; }
    [[nodiscard]] const DvdExtDiskId& current_disk_id() const noexcept { return current_disk_id_; }

    // Dolphin DVDCompareDiskID: 0 bytes in game_name/company act as wildcards,
    // 0xFF in disk_number/game_version act as wildcards.
    [[nodiscard]] static bool compare_disk_id(
        const DvdExtDiskId& a,
        const DvdExtDiskId& b
    ) noexcept;

    // Dolphin CategorizeError: 0=no-retry, 1=retry, 2=fatal, 3=cover-open/no-disk
    [[nodiscard]] static uint32_t categorize_error(uint32_t hardware_error) noexcept;

    // Drive state transitions (Busy, CoverOpen, CoverClosed -> Ready, MotorStopped, FatalError, Resume)
    void set_drive_state(DvdExtDriveState state) noexcept { stats_.drive_state = state; }
    void signal_cover_open() noexcept;
    void signal_cover_closed() noexcept;
    void signal_motor_stopped() noexcept;
    void trigger_fatal_error(uint32_t err_code, std::string_view message);
    bool resume_drive() noexcept;

    // 4-level priority waiting queue (dvdqueue.o)
    void clear_waiting_queue() noexcept;
    bool push_waiting_queue(uint8_t priority, uint32_t block_id, uint32_t offset = 0u, uint32_t length = 0u);
    bool pop_waiting_queue(DvdExtQueueItem& out_item) noexcept;
    bool dequeue_waiting_queue(uint32_t block_id) noexcept;
    [[nodiscard]] bool has_waiting_items() const noexcept;
    [[nodiscard]] size_t waiting_queue_size() const noexcept;

    [[nodiscard]] const DvdExtStats& stats() const noexcept { return stats_; }
    [[nodiscard]] const std::string& last_fatal_message() const noexcept { return last_fatal_msg_; }

    [[nodiscard]] static const std::array<DvdExtSdkEntryDescriptor, kVerifiedEntryCount>& descriptors() noexcept;
    [[nodiscard]] static size_t register_known_entries(DecompDispatchRegistry& registry);
    [[nodiscard]] static size_t register_all_handlers(
        DecompDispatchRegistry& registry,
        bool allow_override = false
    );

private:
    static VjLiftSdkDvdExtended* as_self(void* user_ctx) noexcept;

    static int32_t thunk_print_fatal(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_compare_disk_id(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dummy_write(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dvd_init(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_categorize_error(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_state_cover_closed(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_state_motor_stopped(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_state_ready(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_state_retry(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_state_error(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_state_generic(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_read_abs_async_prio(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_read_disk_id(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_cancel_stream_async(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_inquiry_async(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dvd_reset(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_cmd_status(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_drive_status(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_set_auto_invalidation(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dvd_resume(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dvd_cancel(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dvd_cancel_all(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_get_current_disk_id(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_clear_queue(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_push_queue(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_pop_queue(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_check_queue(void* ctx, uint32_t a0, uint32_t a1);
    static int32_t thunk_dequeue_queue(void* ctx, uint32_t a0, uint32_t a1);

    DvdExtDiskId                                              current_disk_id_{};
    DvdExtStats                                               stats_{};
    std::string                                               last_fatal_msg_{};
    std::array<std::vector<DvdExtQueueItem>, kPriorityLevels> queues_{};
};

} // namespace vj::decompiled
