#include "../../src/runtime/vj_v6_fiber_dvd_watchdog.hpp"

#include <cassert>
#include <iostream>

namespace {

void test_branch_bounds_and_null_vtable() {
    vj::VjV6FiberDvdWatchdog wd{};
    assert(wd.is_shadow_mode());
    assert(wd.is_healthy());

    // Valid verified GVFJ08 .text anchor (main_loop_entry 0x800E1D58)
    assert(wd.check_indirect_branch_target(0x800E1D58u) == vj::VjV6WatchdogAnomaly::None);
    assert(wd.is_healthy());

    // DEC-024 null-vtable blrl regression check
    assert(wd.check_indirect_branch_target(0u, 0x800E389Cu) == vj::VjV6WatchdogAnomaly::NullVtableBranch);
    assert(wd.check_indirect_branch_target(0x800E1D5Au) == vj::VjV6WatchdogAnomaly::MisalignedBranchPc);
    assert(wd.check_indirect_branch_target(0x8030C9A0u) == vj::VjV6WatchdogAnomaly::OutOfRangeBranchPc);
    assert(!wd.is_healthy());
    assert(wd.events().size() == 3u);
}

void test_spin_dvd_ax_and_fiber_starvation() {
    vj::VjV6WatchdogConfig cfg{};
    cfg.dvd_async_max_pending_frames = 10u;
    cfg.fiber_starvation_max_idle_frames = 5u;
    cfg.ax_underrun_spike_threshold = 3u;
    vj::VjV6FiberDvdWatchdog wd(cfg);

    wd.register_fiber(1u, 0x800E20A8u);
    wd.record_dvd_async_enqueue(101u, 65536u);
    assert(wd.pending_dvd_count() == 1u);

    assert(wd.record_os_receive_msg_spin(200u) == vj::VjV6WatchdogAnomaly::OsReceiveMsgSpinWarning);
    assert(wd.record_os_receive_msg_spin(256u) == vj::VjV6WatchdogAnomaly::OsReceiveMsgSpinCeiling);

    for (uint64_t f = 1ull; f <= 12ull; ++f) {
        wd.advance_frame(f);
    }
    wd.record_dvd_async_complete(101u);
    assert(wd.pending_dvd_count() == 0u);

    assert(wd.record_ax_frame(16u, 4u) == vj::VjV6WatchdogAnomaly::AxVoiceUnderrunSpike);

    const std::string json = wd.export_mcp_diag_json();
    assert(json.find("\"component\":\"VjV6FiberDvdWatchdog\"") != std::string::npos);
    assert(json.find("\"healthy\":false") != std::string::npos);
    assert(json.find("\"last_anomaly\":\"AxVoiceUnderrunSpike\"") != std::string::npos);
}

} // namespace

int main() {
    test_branch_bounds_and_null_vtable();
    test_spin_dvd_ax_and_fiber_starvation();
    std::cout << "[PASS] test_v6_fiber_dvd_watchdog (all assertions passed)\n";
    return 0;
}
