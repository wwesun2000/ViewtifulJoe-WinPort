#include "runtime/vj_host_lifecycle_supervisor.hpp"

#include <iostream>
#include <string>
#include <vector>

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

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_lifecycle_transitions_and_pause_freeze() {
    using namespace vj::runtime;
    VjHostLifecycleSupervisor sup(500ull);
    CHECK(sup.state() == HostLifeState::Unloaded);

    // Invalid jump: Unloaded -> Running must be rejected
    CHECK(!sup.transition_to(HostLifeState::Running));
    CHECK(sup.state() == HostLifeState::Unloaded);
    CHECK(sup.stats().rejected_transitions == 1ull);

    // Valid boot chain: Unloaded -> Probing -> Booted -> Running
    CHECK(sup.transition_to(HostLifeState::Probing));
    CHECK(sup.transition_to(HostLifeState::Booted));
    CHECK(sup.transition_to(HostLifeState::Running));
    CHECK(sup.is_running());

    // Heartbeat works while Running
    CHECK(sup.record_frame_heartbeat(1ull));
    CHECK(!sup.step_watchdog_ms(200ull));
    CHECK(sup.stats().stalled_ms == 200ull);

    // Pause freezes watchdog & rejects heartbeats
    CHECK(sup.pause());
    CHECK(sup.is_paused());
    CHECK(!sup.record_frame_heartbeat(2ull));
    CHECK(!sup.step_watchdog_ms(5000ull));
    CHECK(!sup.is_watchdog_tripped());
    CHECK(sup.stats().stalled_ms == 200ull);

    // Resume resets stall timer and allows heartbeats again
    CHECK(sup.resume());
    CHECK(sup.stats().stalled_ms == 0ull);
    CHECK(sup.record_frame_heartbeat(2ull));
    CHECK(sup.stats().frame_heartbeats == 2ull);
}

void test_watchdog_trip_reset_and_ordered_shutdown() {
    using namespace vj::runtime;
    VjHostLifecycleSupervisor sup(300ull);

    uint64_t cb_trips = 0ull;
    uint64_t cb_last_frame = 0ull;
    sup.set_watchdog_callback([&](const HostLifeWatchdogEvent& ev) {
        cb_trips = ev.trip_count;
        cb_last_frame = ev.last_frame_index;
    });

    CHECK(sup.transition_to(HostLifeState::Probing));
    CHECK(sup.transition_to(HostLifeState::Booted));
    CHECK(sup.transition_to(HostLifeState::Running));
    CHECK(sup.record_frame_heartbeat(42ull));

    // Advance 200ms -> not tripped; advance another 150ms -> trips once!
    CHECK(!sup.step_watchdog_ms(200ull));
    CHECK(sup.step_watchdog_ms(150ull));
    CHECK(sup.is_watchdog_tripped());
    CHECK(cb_trips == 1ull && cb_last_frame == 42ull);
    // Repeated ticks while already tripped do not double-fire callback
    CHECK(!sup.step_watchdog_ms(100ull));
    CHECK(cb_trips == 1ull);

    // Reset cycle increments reset_count and clears tripped flag
    CHECK(sup.begin_reset());
    CHECK(sup.state() == HostLifeState::Resetting);
    CHECK(sup.stats().reset_count == 1ull);
    CHECK(sup.complete_reset_to_booted());
    CHECK(sup.state() == HostLifeState::Booted);
    CHECK(!sup.is_watchdog_tripped());

    // Register out-of-order teardown stages; verify priority order on shutdown
    std::vector<std::string> call_log;
    sup.register_shutdown_stage(30u, "memory", [&]() { call_log.push_back("memory"); });
    sup.register_shutdown_stage(10u, "audio",  [&]() { call_log.push_back("audio"); });
    sup.register_shutdown_stage(20u, "gx",     [&]() { call_log.push_back("gx"); });

    CHECK(sup.shutdown());
    CHECK(sup.state() == HostLifeState::Shutdown);
    CHECK(call_log.size() == 3u);
    CHECK(call_log[0] == "audio" && call_log[1] == "gx" && call_log[2] == "memory");
    CHECK(sup.executed_shutdown_order() == call_log);

    // Shutdown is terminal: cannot transition back to Probing or Running
    CHECK(!sup.transition_to(HostLifeState::Probing));
    CHECK(!sup.transition_to(HostLifeState::Running));
}

} // namespace

int main() {
    test_lifecycle_transitions_and_pause_freeze();
    test_watchdog_trip_reset_and_ordered_shutdown();

    std::cout << "VjHostLifecycleSupervisor tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
