#include "decompiled/vj_lift_sdk_dvd_extended.hpp"

#include <algorithm>

namespace vj::decompiled {

VjLiftSdkDvdExtended::VjLiftSdkDvdExtended() {
    reset();
}

void VjLiftSdkDvdExtended::reset() {
    current_disk_id_ = DvdExtDiskId{};
    stats_           = DvdExtStats{};
    last_fatal_msg_.clear();
    clear_waiting_queue();
}

void VjLiftSdkDvdExtended::dvd_init() {
    stats_.initialized = true;
    stats_.drive_state = DvdExtDriveState::End;
    stats_.fatal_message_shown = false;
    clear_waiting_queue();
}

bool VjLiftSdkDvdExtended::compare_disk_id(
    const DvdExtDiskId& a,
    const DvdExtDiskId& b
) noexcept {
    // 0 in game_name or company acts as wildcard per Dolphin DVDCompareDiskID
    const bool a_has_name = (a.game_name[0] != '\0');
    const bool b_has_name = (b.game_name[0] != '\0');
    if (a_has_name && b_has_name && a.game_name != b.game_name) {
        return false;
    }
    const bool a_has_co = (a.company[0] != '\0');
    const bool b_has_co = (b.company[0] != '\0');
    if (a_has_co && b_has_co && a.company != b.company) {
        return false;
    }
    if (a.disk_number != 0xFFu && b.disk_number != 0xFFu && a.disk_number != b.disk_number) {
        return false;
    }
    if (a.game_version != 0xFFu && b.game_version != 0xFFu && a.game_version != b.game_version) {
        return false;
    }
    return true;
}

uint32_t VjLiftSdkDvdExtended::categorize_error(uint32_t hardware_error) noexcept {
    if (hardware_error == 0u) {
        return 0u;
    }
    const uint32_t code = hardware_error & 0x00FFFFFFu;
    if (code == 0x01023Au || code == 0x020400u) {
        return 3u; // Cover open / medium not present
    }
    if (code == 0x031100u || code == 0x030200u) {
        return 1u; // Retryable read/seek error
    }
    return 2u; // Unrecoverable fatal error
}

void VjLiftSdkDvdExtended::signal_cover_open() noexcept {
    stats_.drive_state = DvdExtDriveState::CoverOpen;
}

void VjLiftSdkDvdExtended::signal_cover_closed() noexcept {
    if (stats_.drive_state == DvdExtDriveState::CoverOpen ||
        stats_.drive_state == DvdExtDriveState::NoDisk) {
        stats_.drive_state = DvdExtDriveState::Covering;
    }
}

void VjLiftSdkDvdExtended::signal_motor_stopped() noexcept {
    stats_.drive_state = DvdExtDriveState::MotorStopped;
}

void VjLiftSdkDvdExtended::trigger_fatal_error(uint32_t err_code, std::string_view message) {
    stats_.last_error_code     = err_code;
    stats_.last_error_category = categorize_error(err_code);
    stats_.drive_state         = DvdExtDriveState::FatalError;
    stats_.fatal_message_shown = true;
    last_fatal_msg_            = std::string(message);
}

bool VjLiftSdkDvdExtended::resume_drive() noexcept {
    if (stats_.drive_state == DvdExtDriveState::FatalError) {
        return false;
    }
    stats_.drive_state = has_waiting_items() ? DvdExtDriveState::Busy : DvdExtDriveState::End;
    return true;
}

void VjLiftSdkDvdExtended::clear_waiting_queue() noexcept {
    for (auto& q : queues_) {
        q.clear();
    }
}

bool VjLiftSdkDvdExtended::push_waiting_queue(
    uint8_t priority,
    uint32_t block_id,
    uint32_t offset,
    uint32_t length
) {
    if (priority >= kPriorityLevels) {
        return false;
    }
    queues_[priority].push_back(DvdExtQueueItem{block_id, priority, offset, length});
    ++stats_.reads_queued;
    if (stats_.drive_state == DvdExtDriveState::End) {
        stats_.drive_state = DvdExtDriveState::Busy;
    }
    return true;
}

bool VjLiftSdkDvdExtended::pop_waiting_queue(DvdExtQueueItem& out_item) noexcept {
    for (uint8_t prio = 0u; prio < kPriorityLevels; ++prio) {
        auto& q = queues_[prio];
        if (!q.empty()) {
            out_item = q.front();
            q.erase(q.begin());
            ++stats_.reads_popped;
            if (!has_waiting_items() && stats_.drive_state == DvdExtDriveState::Busy) {
                stats_.drive_state = DvdExtDriveState::End;
            }
            return true;
        }
    }
    return false;
}

bool VjLiftSdkDvdExtended::dequeue_waiting_queue(uint32_t block_id) noexcept {
    for (auto& q : queues_) {
        auto it = std::find_if(q.begin(), q.end(), [block_id](const DvdExtQueueItem& item) {
            return item.block_id == block_id;
        });
        if (it != q.end()) {
            q.erase(it);
            ++stats_.reads_canceled;
            if (!has_waiting_items() && stats_.drive_state == DvdExtDriveState::Busy) {
                stats_.drive_state = DvdExtDriveState::End;
            }
            return true;
        }
    }
    return false;
}

bool VjLiftSdkDvdExtended::has_waiting_items() const noexcept {
    for (const auto& q : queues_) {
        if (!q.empty()) {
            return true;
        }
    }
    return false;
}

size_t VjLiftSdkDvdExtended::waiting_queue_size() const noexcept {
    size_t total = 0u;
    for (const auto& q : queues_) {
        total += q.size();
    }
    return total;
}

VjLiftSdkDvdExtended* VjLiftSdkDvdExtended::as_self(void* user_ctx) noexcept {
    return static_cast<VjLiftSdkDvdExtended*>(user_ctx);
}

int32_t VjLiftSdkDvdExtended::thunk_print_fatal(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->trigger_fatal_error(a0, "An error has occurred. Turn the power off and refer to the Instruction Booklet.");
    return 0;
}

int32_t VjLiftSdkDvdExtended::thunk_compare_disk_id(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    DvdExtDiskId probe = self->current_disk_id_;
    if (a0 != 0u) {
        probe.game_name[0] = static_cast<char>((a0 >> 24u) & 0xFFu);
        probe.game_name[1] = static_cast<char>((a0 >> 16u) & 0xFFu);
        probe.game_name[2] = static_cast<char>((a0 >> 8u) & 0xFFu);
        probe.game_name[3] = static_cast<char>(a0 & 0xFFu);
    }
    if (a1 != 0u) {
        probe.company[0] = static_cast<char>((a1 >> 8u) & 0xFFu);
        probe.company[1] = static_cast<char>(a1 & 0xFFu);
    }
    return compare_disk_id(self->current_disk_id_, probe) ? 1 : 0;
}

int32_t VjLiftSdkDvdExtended::thunk_dummy_write(void* ctx, uint32_t, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    ++self->stats_.dummy_writes;
    return static_cast<int32_t>(a1);
}

int32_t VjLiftSdkDvdExtended::thunk_dvd_init(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->dvd_init();
    return 0;
}

int32_t VjLiftSdkDvdExtended::thunk_categorize_error(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    const uint32_t cat = categorize_error(a0);
    if (self) {
        self->stats_.last_error_code = a0;
        self->stats_.last_error_category = cat;
    }
    return static_cast<int32_t>(cat);
}

int32_t VjLiftSdkDvdExtended::thunk_state_cover_closed(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->signal_cover_closed();
    return static_cast<int32_t>(self->stats_.drive_state);
}

int32_t VjLiftSdkDvdExtended::thunk_state_motor_stopped(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->signal_motor_stopped();
    return static_cast<int32_t>(self->stats_.drive_state);
}

int32_t VjLiftSdkDvdExtended::thunk_state_ready(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->stats_.drive_state = self->has_waiting_items() ? DvdExtDriveState::Busy : DvdExtDriveState::End;
    return static_cast<int32_t>(self->stats_.drive_state);
}

int32_t VjLiftSdkDvdExtended::thunk_state_retry(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->stats_.drive_state = DvdExtDriveState::Retry;
    return static_cast<int32_t>(self->stats_.drive_state);
}

int32_t VjLiftSdkDvdExtended::thunk_state_error(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->trigger_fatal_error(a0, "DVD unrecovered hardware error");
    return static_cast<int32_t>(self->stats_.drive_state);
}

int32_t VjLiftSdkDvdExtended::thunk_state_generic(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->stats_.drive_state) : -1;
}

int32_t VjLiftSdkDvdExtended::thunk_read_abs_async_prio(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    const uint8_t prio = static_cast<uint8_t>(a1 & 0x03u);
    return self->push_waiting_queue(prio, a0, 0u, 2048u) ? 1 : 0;
}

int32_t VjLiftSdkDvdExtended::thunk_read_disk_id(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    return (self->stats_.drive_state != DvdExtDriveState::CoverOpen &&
            self->stats_.drive_state != DvdExtDriveState::FatalError) ? 1 : 0;
}

int32_t VjLiftSdkDvdExtended::thunk_cancel_stream_async(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    ++self->stats_.stream_cancels;
    return 1;
}

int32_t VjLiftSdkDvdExtended::thunk_inquiry_async(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    ++self->stats_.inquiries_completed;
    return 1;
}

int32_t VjLiftSdkDvdExtended::thunk_dvd_reset(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->clear_waiting_queue();
    self->stats_.drive_state = DvdExtDriveState::End;
    ++self->stats_.resets_completed;
    return 0;
}

int32_t VjLiftSdkDvdExtended::thunk_get_cmd_status(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->stats_.drive_state) : -1;
}

int32_t VjLiftSdkDvdExtended::thunk_get_drive_status(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return self ? static_cast<int32_t>(self->stats_.drive_state) : -1;
}

int32_t VjLiftSdkDvdExtended::thunk_set_auto_invalidation(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    const bool prev = self->stats_.auto_invalidation;
    self->stats_.auto_invalidation = (a0 != 0u);
    return prev ? 1 : 0;
}

int32_t VjLiftSdkDvdExtended::thunk_dvd_resume(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return (self && self->resume_drive()) ? 1 : 0;
}

int32_t VjLiftSdkDvdExtended::thunk_dvd_cancel(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    return (self && self->dequeue_waiting_queue(a0)) ? 0 : -1;
}

int32_t VjLiftSdkDvdExtended::thunk_dvd_cancel_all(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    self->stats_.reads_canceled += self->waiting_queue_size();
    self->clear_waiting_queue();
    if (self->stats_.drive_state == DvdExtDriveState::Busy) {
        self->stats_.drive_state = DvdExtDriveState::Canceled;
    }
    return 1;
}

int32_t VjLiftSdkDvdExtended::thunk_get_current_disk_id(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    const auto& g = self->current_disk_id_.game_name;
    const uint32_t packed =
        (static_cast<uint32_t>(static_cast<uint8_t>(g[0])) << 24u) |
        (static_cast<uint32_t>(static_cast<uint8_t>(g[1])) << 16u) |
        (static_cast<uint32_t>(static_cast<uint8_t>(g[2])) << 8u)  |
        static_cast<uint32_t>(static_cast<uint8_t>(g[3]));
    return static_cast<int32_t>(packed);
}

int32_t VjLiftSdkDvdExtended::thunk_clear_queue(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    self->clear_waiting_queue();
    return 0;
}

int32_t VjLiftSdkDvdExtended::thunk_push_queue(void* ctx, uint32_t a0, uint32_t a1) {
    auto* self = as_self(ctx);
    if (!self) return 0;
    return self->push_waiting_queue(static_cast<uint8_t>(a0), a1) ? 1 : 0;
}

int32_t VjLiftSdkDvdExtended::thunk_pop_queue(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    if (!self) return -1;
    DvdExtQueueItem item{};
    return self->pop_waiting_queue(item) ? static_cast<int32_t>(item.block_id) : -1;
}

int32_t VjLiftSdkDvdExtended::thunk_check_queue(void* ctx, uint32_t, uint32_t) {
    auto* self = as_self(ctx);
    return (self && self->has_waiting_items()) ? 1 : 0;
}

int32_t VjLiftSdkDvdExtended::thunk_dequeue_queue(void* ctx, uint32_t a0, uint32_t) {
    auto* self = as_self(ctx);
    return (self && self->dequeue_waiting_queue(a0)) ? 1 : 0;
}

const std::array<DvdExtSdkEntryDescriptor, VjLiftSdkDvdExtended::kVerifiedEntryCount>&
VjLiftSdkDvdExtended::descriptors() noexcept {
    static constexpr std::array<DvdExtSdkEntryDescriptor, kVerifiedEntryCount> kTable{{
        // dvdFatal.o (1)
        {kVaDVDPrintFatalMessage,       48u,  "dvdFatal.o",   "__DVDPrintFatalMessage",     &thunk_print_fatal},
        // dvdidutils.o (1)
        {kVaDVDCompareDiskID,           248u, "dvdidutils.o", "DVDCompareDiskID",           &thunk_compare_disk_id},
        // dummy.o (1)
        {kVaDummyWrite,                 80u,  "dummy.o",      "_write",                     &thunk_dummy_write},
        // dvd.o (41)
        {kVaDVDInit,                    204u, "dvd.o",        "DVDInit",                    &thunk_dvd_init},
        {kVaStateReadingFST,            148u, "dvd.o",        "stateReadingFST",            &thunk_state_generic},
        {kVaCbForStateReadingFST,       140u, "dvd.o",        "cbForStateReadingFST",       &thunk_state_generic},
        {kVaCbForStateError,            172u, "dvd.o",        "cbForStateError",            &thunk_state_error},
        {kVaStateTimeout,               52u,  "dvd.o",        "stateTimeout",               &thunk_state_retry},
        {kVaStateGettingError,          40u,  "dvd.o",        "stateGettingError",          &thunk_state_generic},
        {kVaCategorizeError,            180u, "dvd.o",        "CategorizeError",            &thunk_categorize_error},
        {kVaCbForStateGettingError,     660u, "dvd.o",        "cbForStateGettingError",     &thunk_state_generic},
        {kVaCbForUnrecoveredError,      104u, "dvd.o",        "cbForUnrecoveredError",      &thunk_state_error},
        {kVaCbForUnrecoveredErrorRetry, 152u, "dvd.o",        "cbForUnrecoveredErrorRetry", &thunk_state_retry},
        {kVaStateGoToRetry,             40u,  "dvd.o",        "stateGoToRetry",             &thunk_state_retry},
        {kVaCbForStateGoToRetry,        344u, "dvd.o",        "cbForStateGoToRetry",        &thunk_state_retry},
        {kVaStateCheckID,               224u, "dvd.o",        "stateCheckID",               &thunk_state_generic},
        {kVaStateCheckID3,              52u,  "dvd.o",        "stateCheckID3",              &thunk_state_generic},
        {kVaStateCheckID2a,             52u,  "dvd.o",        "stateCheckID2a",             &thunk_state_generic},
        {kVaCbForStateCheckID2a,        116u, "dvd.o",        "cbForStateCheckID2a",        &thunk_state_generic},
        {kVaStateCheckID2,              56u,  "dvd.o",        "stateCheckID2",              &thunk_state_generic},
        {kVaCbForStateCheckID1,         276u, "dvd.o",        "cbForStateCheckID1",         &thunk_state_generic},
        {kVaCbForStateCheckID2,         228u, "dvd.o",        "cbForStateCheckID2",         &thunk_state_generic},
        {kVaCbForStateCheckID3,         252u, "dvd.o",        "cbForStateCheckID3",         &thunk_state_generic},
        {kVaAlarmHandler,               68u,  "dvd.o",        "AlarmHandler",               &thunk_state_generic},
        {kVaStateCoverClosed,           204u, "dvd.o",        "stateCoverClosed",           &thunk_state_cover_closed},
        {kVaStateCoverClosedCMD,        48u,  "dvd.o",        "stateCoverClosed_CMD",       &thunk_state_cover_closed},
        {kVaCbForStateCoverClosed,      112u, "dvd.o",        "cbForStateCoverClosed",      &thunk_state_cover_closed},
        {kVaStateMotorStopped,          40u,  "dvd.o",        "stateMotorStopped",          &thunk_state_motor_stopped},
        {kVaCbForStateMotorStopped,     228u, "dvd.o",        "cbForStateMotorStopped",     &thunk_state_motor_stopped},
        {kVaStateReady,                 560u, "dvd.o",        "stateReady",                 &thunk_state_ready},
        {kVaDVDReadAbsAsyncPrio,        220u, "dvd.o",        "DVDReadAbsAsyncPrio",        &thunk_read_abs_async_prio},
        {kVaDVDReadAbsAsyncForBS,       208u, "dvd.o",        "DVDReadAbsAsyncForBS",       &thunk_read_abs_async_prio},
        {kVaDVDReadDiskID,              212u, "dvd.o",        "DVDReadDiskID",              &thunk_read_disk_id},
        {kVaDVDCancelStreamAsync,       188u, "dvd.o",        "DVDCancelStreamAsync",       &thunk_cancel_stream_async},
        {kVaDVDInquiryAsync,            208u, "dvd.o",        "DVDInquiryAsync",            &thunk_inquiry_async},
        {kVaDVDReset,                   68u,  "dvd.o",        "DVDReset",                   &thunk_dvd_reset},
        {kVaDVDGetCommandBlockStatus,   76u,  "dvd.o",        "DVDGetCommandBlockStatus",   &thunk_get_cmd_status},
        {kVaDVDGetDriveStatus,          172u, "dvd.o",        "DVDGetDriveStatus",          &thunk_get_drive_status},
        {kVaDVDSetAutoInvalidation,     16u,  "dvd.o",        "DVDSetAutoInvalidation",     &thunk_set_auto_invalidation},
        {kVaDVDResume,                  80u,  "dvd.o",        "DVDResume",                  &thunk_dvd_resume},
        {kVaDVDCancel,                  172u, "dvd.o",        "DVDCancel",                  &thunk_dvd_cancel},
        {kVaDVDCancelAllAsync,          236u, "dvd.o",        "DVDCancelAllAsync",          &thunk_dvd_cancel_all},
        {kVaDVDGetCurrentDiskID,        8u,   "dvd.o",        "DVDGetCurrentDiskID",        &thunk_get_current_disk_id},
        {kVaDVDPrepareResetAsync,       284u, "dvd.o",        "__DVDPrepareResetAsync",     &thunk_dvd_reset},
        // dvdqueue.o (5)
        {kVaDVDClearWaitingQueue,       56u,  "dvdqueue.o",   "__DVDClearWaitingQueue",     &thunk_clear_queue},
        {kVaDVDPushWaitingQueue,        104u, "dvdqueue.o",   "__DVDPushWaitingQueue",      &thunk_push_queue},
        {kVaDVDPopWaitingQueue,         160u, "dvdqueue.o",   "__DVDPopWaitingQueue",       &thunk_pop_queue},
        {kVaDVDCheckWaitingQueue,       88u,  "dvdqueue.o",   "__DVDCheckWaitingQueue",     &thunk_check_queue},
        {kVaDVDDequeueWaitingQueue,     96u,  "dvdqueue.o",   "__DVDDequeueWaitingQueue",   &thunk_dequeue_queue}
    }};
    return kTable;
}

size_t VjLiftSdkDvdExtended::register_known_entries(DecompDispatchRegistry& registry) {
    size_t count = 0u;
    for (const auto& d : descriptors()) {
        if (registry.register_known_entry_point(d.ppc_va, d.symbol_name)) {
            ++count;
        }
    }
    return count;
}

size_t VjLiftSdkDvdExtended::register_all_handlers(
    DecompDispatchRegistry& registry,
    bool allow_override
) {
    size_t registered = 0u;
    for (const auto& d : descriptors()) {
        if (registry.register_handler(d.ppc_va, d.symbol_name, d.handler, allow_override) ==
            DispatchRegisterStatus::Ok) {
            ++registered;
        }
    }
    return registered;
}

} // namespace vj::decompiled
