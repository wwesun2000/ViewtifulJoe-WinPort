#include "decompiled/vj_lift_sdk_dvd_extended.hpp"

#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;

    DecompDispatchRegistry registry(
        VjLiftSdkDvdExtended::kTextStart,
        VjLiftSdkDvdExtended::kTextEnd
    );

    // 1. Register all 49 verified DVD SDK entry points & handlers
    VJ_CHECK(VjLiftSdkDvdExtended::register_known_entries(registry) == 49u);
    VJ_CHECK(VjLiftSdkDvdExtended::register_all_handlers(registry, false) == 49u);

    // Non-entry mid-function address inside DVDCompareDiskID must be rejected
    const auto bad_reg = registry.register_handler(
        VjLiftSdkDvdExtended::kVaDVDCompareDiskID + 4u,
        "InvalidMidDvd",
        VjLiftSdkDvdExtended::descriptors()[0u].handler,
        false
    );
    VJ_CHECK(bad_reg == DispatchRegisterStatus::NonEntryHookRejected);

    VjLiftSdkDvdExtended dvd{};
    int32_t rc = 0;

    // 2. DVDInit & Disk ID comparison (exact match, wildcard, mismatch)
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDInit, &dvd, 0u, 0u, rc));
    VJ_CHECK(dvd.stats().initialized);
    VJ_CHECK(dvd.stats().drive_state == DvdExtDriveState::End);

    DvdExtDiskId gvfj{};
    DvdExtDiskId same{};
    DvdExtDiskId wild{};
    wild.game_name = {'\0', '\0', '\0', '\0'};
    wild.disk_number = 0xFFu;
    wild.game_version = 0xFFu;
    DvdExtDiskId other{};
    other.game_name = {'G', 'V', 'F', 'E'};

    VJ_CHECK(VjLiftSdkDvdExtended::compare_disk_id(gvfj, same));
    VJ_CHECK(VjLiftSdkDvdExtended::compare_disk_id(gvfj, wild));
    VJ_CHECK(!VjLiftSdkDvdExtended::compare_disk_id(gvfj, other));

    // Dispatch DVDCompareDiskID & DVDGetCurrentDiskID
    const uint32_t packed_gvfj = 0x4756464Au; // "GVFJ"
    const uint32_t packed_08   = 0x00003038u; // "08"
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDCompareDiskID, &dvd, packed_gvfj, packed_08, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDCompareDiskID, &dvd, 0x47564645u, packed_08, rc));
    VJ_CHECK(rc == 0);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDGetCurrentDiskID, &dvd, 0u, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == packed_gvfj);

    // 3. Priority queue dispatch (prio 0 highest .. prio 3 lowest)
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDCheckWaitingQueue, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == 0);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDPushWaitingQueue, &dvd, 3u, 300u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDPushWaitingQueue, &dvd, 1u, 100u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDPushWaitingQueue, &dvd, 0u, 50u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDPushWaitingQueue, &dvd, 1u, 101u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(dvd.waiting_queue_size() == 4u);
    VJ_CHECK(dvd.stats().drive_state == DvdExtDriveState::Busy);

    // Pop order must strictly respect priority (0 -> 1 FIFO -> 3)
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDPopWaitingQueue, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == 50);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDDequeueWaitingQueue, &dvd, 100u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDPopWaitingQueue, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == 101);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDPopWaitingQueue, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == 300);
    VJ_CHECK(dvd.waiting_queue_size() == 0u);
    VJ_CHECK(dvd.stats().drive_state == DvdExtDriveState::End);

    // 4. Busy / CoverOpen / CoverClosed / MotorStopped / Retry / FatalError transitions
    dvd.signal_cover_open();
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDGetDriveStatus, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == static_cast<int32_t>(DvdExtDriveState::CoverOpen));
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDReadDiskID, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == 0);

    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaStateCoverClosed, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == static_cast<int32_t>(DvdExtDriveState::Covering));
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaStateReady, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == static_cast<int32_t>(DvdExtDriveState::End));

    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaStateMotorStopped, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == static_cast<int32_t>(DvdExtDriveState::MotorStopped));
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDResume, &dvd, 0u, 0u, rc));
    VJ_CHECK(rc == 1 && dvd.stats().drive_state == DvdExtDriveState::End);

    // Error categorization & fatal message handler
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaCategorizeError, &dvd, 0x01023Au, 0u, rc));
    VJ_CHECK(rc == 3);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaCategorizeError, &dvd, 0x031100u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDPrintFatalMessage, &dvd, 0x052000u, 0u, rc));
    VJ_CHECK(dvd.stats().fatal_message_shown);
    VJ_CHECK(dvd.stats().drive_state == DvdExtDriveState::FatalError);
    VJ_CHECK(!dvd.resume_drive());

    // dummy.o _write & DVDReset recovery
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDummyWrite, &dvd, 1u, 16u, rc));
    VJ_CHECK(rc == 16 && dvd.stats().dummy_writes == 1ull);
    VJ_CHECK(registry.dispatch(VjLiftSdkDvdExtended::kVaDVDReset, &dvd, 0u, 0u, rc));
    VJ_CHECK(dvd.stats().drive_state == DvdExtDriveState::End);

    std::cout << "test_lift_sdk_dvd_extended: "
              << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
