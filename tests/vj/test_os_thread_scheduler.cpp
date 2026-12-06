#include "vj_os_thread_scheduler.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_priority_preemption_and_suspend_resume() {
    vj::runtime::VjOsThreadScheduler sched;

    // Invalid creation guards
    VJ_EXPECT(!sched.os_create_thread(0u, 0x1000u, 0u, 0x20000u, 4096u, 16));
    VJ_EXPECT(!sched.os_create_thread(1u, 0x1000u, 0u, 0x20000u, 4096u, -1));
    VJ_EXPECT(!sched.os_create_thread(1u, 0x1000u, 0u, 0x20000u, 4096u, 32));
    VJ_EXPECT(!sched.os_create_thread(1u, 0x1000u, 0u, 0x20000u, 0u, 16));

    // Create low-priority worker (prio 20) and high-priority audio/VFX thread (prio 5)
    VJ_EXPECT(sched.os_create_thread(101u, 0x1000u, 1u, 0x10000u, 8192u, 20, false, "worker_low"));
    VJ_EXPECT(!sched.os_create_thread(101u, 0x1000u, 1u, 0x10000u, 8192u, 20)); // duplicate id rejected
    VJ_EXPECT(sched.os_create_thread(102u, 0x2000u, 2u, 0x20000u, 8192u, 5, false, "audio_high"));

    // Newly created threads start suspended with suspend_count == 1
    VJ_EXPECT(sched.os_get_current_thread() == 0u);
    VJ_EXPECT(sched.find_thread(101u)->suspend_count == 1);
    VJ_EXPECT(sched.find_thread(101u)->state == vj::runtime::OsSchedThreadState::Suspended);

    // Resume low-priority thread -> becomes running immediately
    VJ_EXPECT(sched.os_resume_thread(101u) == 1);
    VJ_EXPECT(sched.os_get_current_thread() == 101u);
    VJ_EXPECT(sched.find_thread(101u)->state == vj::runtime::OsSchedThreadState::Running);

    // Resume high-priority thread -> preempts 101 immediately
    VJ_EXPECT(sched.os_resume_thread(102u) == 1);
    VJ_EXPECT(sched.os_get_current_thread() == 102u);
    VJ_EXPECT(sched.find_thread(101u)->state == vj::runtime::OsSchedThreadState::Ready);
    VJ_EXPECT(sched.stats().preemptions == 1ull);

    // Nested suspend on 102 requires matching resumes
    VJ_EXPECT(sched.os_suspend_thread(102u) == 0);
    VJ_EXPECT(sched.os_get_current_thread() == 101u);
    VJ_EXPECT(sched.os_suspend_thread(102u) == 1);
    VJ_EXPECT(sched.find_thread(102u)->suspend_count == 2);
    VJ_EXPECT(sched.os_resume_thread(102u) == 2);
    VJ_EXPECT(sched.os_get_current_thread() == 101u); // still suspended (count == 1)
    VJ_EXPECT(sched.os_resume_thread(102u) == 1);
    VJ_EXPECT(sched.os_get_current_thread() == 102u); // preempts 101 again
    VJ_EXPECT(sched.stats().preemptions == 2ull);

    // Dynamic priority boost on 101 above 102 triggers preemption
    VJ_EXPECT(sched.os_set_thread_priority(101u, 2));
    VJ_EXPECT(sched.os_get_thread_priority(101u) == 2);
    VJ_EXPECT(sched.os_get_current_thread() == 101u);
    VJ_EXPECT(sched.stats().preemptions == 3ull);

    // Exit 101 -> falls back to 102
    VJ_EXPECT(sched.os_exit_thread(0xCAFEu));
    VJ_EXPECT(sched.find_thread(101u)->state == vj::runtime::OsSchedThreadState::Moribund);
    VJ_EXPECT(sched.find_thread(101u)->exit_value == 0xCAFEu);
    VJ_EXPECT(sched.os_get_current_thread() == 102u);
}

void test_round_robin_same_priority_yield() {
    vj::runtime::VjOsThreadScheduler sched;
    VJ_EXPECT(sched.os_create_thread(201u, 0x3000u, 0u, 0x30000u, 4096u, 16, false, "rr_a"));
    VJ_EXPECT(sched.os_create_thread(202u, 0x3100u, 0u, 0x34000u, 4096u, 16, false, "rr_b"));
    VJ_EXPECT(sched.os_create_thread(203u, 0x3200u, 0u, 0x38000u, 4096u, 16, false, "rr_c"));

    sched.os_resume_thread(201u);
    sched.os_resume_thread(202u);
    sched.os_resume_thread(203u);

    VJ_EXPECT(sched.os_get_current_thread() == 201u);
    VJ_EXPECT(sched.os_yield_thread() == 202u);
    VJ_EXPECT(sched.os_yield_thread() == 203u);
    VJ_EXPECT(sched.os_yield_thread() == 201u);
    VJ_EXPECT(sched.stats().yields == 3ull);
}

void test_sleep_and_wakeup_thread_queue() {
    vj::runtime::VjOsThreadScheduler sched;
    VJ_EXPECT(sched.os_init_thread_queue(500u));
    VJ_EXPECT(sched.os_create_thread(301u, 0x4000u, 0u, 0x40000u, 4096u, 8, false, "waiter_hi"));
    VJ_EXPECT(sched.os_create_thread(302u, 0x4100u, 0u, 0x44000u, 4096u, 16, false, "waker_lo"));

    sched.os_resume_thread(301u);
    sched.os_resume_thread(302u);
    VJ_EXPECT(sched.os_get_current_thread() == 301u);

    // 301 sleeps on queue 500 -> 302 runs
    VJ_EXPECT(sched.os_sleep_thread(500u));
    VJ_EXPECT(sched.os_get_current_thread() == 302u);
    VJ_EXPECT(sched.find_thread(301u)->state == vj::runtime::OsSchedThreadState::Waiting);

    // 302 wakes queue 500 -> 301 immediately preempts 302
    VJ_EXPECT(sched.os_wakeup_thread(500u) == 1u);
    VJ_EXPECT(sched.os_get_current_thread() == 301u);
    VJ_EXPECT(sched.find_thread(301u)->state == vj::runtime::OsSchedThreadState::Running);
}

void test_blocking_and_jam_message_queues() {
    vj::runtime::VjOsThreadScheduler sched;
    VJ_EXPECT(sched.os_init_message_queue(700u, 2u));

    // Create consumer (prio 10) and producer (prio 14)
    VJ_EXPECT(sched.os_create_thread(401u, 0x5000u, 0u, 0x50000u, 4096u, 10, false, "consumer"));
    VJ_EXPECT(sched.os_create_thread(402u, 0x5100u, 0u, 0x54000u, 4096u, 14, false, "producer"));
    sched.os_resume_thread(401u);
    sched.os_resume_thread(402u);
    VJ_EXPECT(sched.os_get_current_thread() == 401u);

    // Non-blocking receive on empty queue returns QueueEmpty
    uint32_t rx = 0u;
    VJ_EXPECT(sched.os_receive_message(700u, rx, vj::runtime::OsSchedMsgFlags::NoBlock) ==
              vj::runtime::OsSchedMsgStatus::QueueEmpty);

    // Blocking receive on empty queue blocks 401 -> switches to 402
    VJ_EXPECT(sched.os_receive_message(700u, rx, vj::runtime::OsSchedMsgFlags::Block) ==
              vj::runtime::OsSchedMsgStatus::Blocked);
    VJ_EXPECT(sched.os_get_current_thread() == 402u);

    // Producer sends message -> direct handoff wakes 401 and preempts 402
    VJ_EXPECT(sched.os_send_message(700u, 0x1111u, vj::runtime::OsSchedMsgFlags::Block) ==
              vj::runtime::OsSchedMsgStatus::Delivered);
    VJ_EXPECT(sched.os_get_current_thread() == 401u);
    VJ_EXPECT(sched.find_thread(401u)->has_received_msg);
    VJ_EXPECT(sched.find_thread(401u)->received_msg == 0x1111u);

    // Fill queue capacity (2) using send + jam (jam inserts at front)
    VJ_EXPECT(sched.os_send_message(700u, 0x2222u, vj::runtime::OsSchedMsgFlags::NoBlock) ==
              vj::runtime::OsSchedMsgStatus::Delivered);
    VJ_EXPECT(sched.os_jam_message(700u, 0x3333u, vj::runtime::OsSchedMsgFlags::NoBlock) ==
              vj::runtime::OsSchedMsgStatus::Delivered);
    VJ_EXPECT(sched.os_send_message(700u, 0x4444u, vj::runtime::OsSchedMsgFlags::NoBlock) ==
              vj::runtime::OsSchedMsgStatus::QueueFull);

    // Blocking send on full queue blocks 401 -> switches to 402
    VJ_EXPECT(sched.os_send_message(700u, 0x5555u, vj::runtime::OsSchedMsgFlags::Block) ==
              vj::runtime::OsSchedMsgStatus::Blocked);
    VJ_EXPECT(sched.os_get_current_thread() == 402u);

    // 402 receives jammed message 0x3333 first -> unblocks 401 (whose 0x5555 enters queue) and preempts 402
    VJ_EXPECT(sched.os_receive_message(700u, rx, vj::runtime::OsSchedMsgFlags::NoBlock) ==
              vj::runtime::OsSchedMsgStatus::Delivered);
    VJ_EXPECT(rx == 0x3333u);
    VJ_EXPECT(sched.os_get_current_thread() == 401u);

    // Remaining FIFO order in queue should be 0x2222 then 0x5555
    VJ_EXPECT(sched.os_receive_message(700u, rx, vj::runtime::OsSchedMsgFlags::NoBlock) ==
              vj::runtime::OsSchedMsgStatus::Delivered);
    VJ_EXPECT(rx == 0x2222u);
    VJ_EXPECT(sched.os_receive_message(700u, rx, vj::runtime::OsSchedMsgFlags::NoBlock) ==
              vj::runtime::OsSchedMsgStatus::Delivered);
    VJ_EXPECT(rx == 0x5555u);
    VJ_EXPECT(sched.find_message_queue(700u)->messages.empty());
}

void test_oneshot_and_periodic_alarms() {
    vj::runtime::VjOsThreadScheduler sched;
    VJ_EXPECT(sched.os_create_alarm(901u));
    VJ_EXPECT(sched.os_create_alarm(902u));
    VJ_EXPECT(sched.os_create_alarm(903u));

    std::vector<uint32_t> fired_order;
    std::vector<uint64_t> fired_ticks;

    // One-shot alarm at 500,000 ticks (fires before first VI retrace at 675,000)
    VJ_EXPECT(sched.os_set_alarm(
        901u,
        500000ull,
        [&](uint32_t id, uint64_t tick, uint32_t tag) {
            VJ_EXPECT(tag == 11u);
            fired_order.push_back(id);
            fired_ticks.push_back(tick);
        },
        11u
    ));

    // Periodic alarm starting at 300,000 ticks, period 300,000 ticks
    VJ_EXPECT(sched.os_set_periodic_alarm(
        902u,
        300000ull,
        300000ull,
        [&](uint32_t id, uint64_t tick, uint32_t tag) {
            VJ_EXPECT(tag == 22u);
            fired_order.push_back(id);
            fired_ticks.push_back(tick);
        },
        22u
    ));

    // Canceled alarm must never fire
    bool canceled_fired = false;
    VJ_EXPECT(sched.os_set_alarm(
        903u,
        100000ull,
        [&](uint32_t, uint64_t, uint32_t) { canceled_fired = true; },
        33u
    ));
    VJ_EXPECT(sched.os_cancel_alarm(903u));
    VJ_EXPECT(!sched.os_cancel_alarm(903u));

    // Advance 1 VI retrace (675,000 ticks): expect 902@300k, 901@500k, 902@600k
    const uint32_t count1 = sched.on_vi_retrace();
    VJ_EXPECT(count1 == 3u);
    VJ_EXPECT(!canceled_fired);
    VJ_EXPECT(fired_order.size() == 3u);
    VJ_EXPECT(fired_order[0] == 902u && fired_ticks[0] == 300000ull);
    VJ_EXPECT(fired_order[1] == 901u && fired_ticks[1] == 500000ull);
    VJ_EXPECT(fired_order[2] == 902u && fired_ticks[2] == 600000ull);
    VJ_EXPECT(!sched.find_alarm(901u)->active);
    VJ_EXPECT(sched.find_alarm(902u)->active);

    // Advance decrementer by 250,000 ticks -> total 925,000 -> expect 902@900k
    const uint32_t count2 = sched.on_decrementer_tick(250000ull);
    VJ_EXPECT(count2 == 1u);
    VJ_EXPECT(fired_order.size() == 4u);
    VJ_EXPECT(fired_order[3] == 902u && fired_ticks[3] == 900000ull);
    VJ_EXPECT(sched.find_alarm(902u)->fire_count == 3ull);

    const auto st = sched.stats();
    VJ_EXPECT(st.vi_retrace_count == 1ull);
    VJ_EXPECT(st.decrementer_events == 1ull);
    VJ_EXPECT(st.alarms_fired == 4ull);
    VJ_EXPECT(st.active_alarm_count == 1u);
}

} // namespace

int main() {
    test_priority_preemption_and_suspend_resume();
    test_round_robin_same_priority_yield();
    test_sleep_and_wakeup_thread_queue();
    test_blocking_and_jam_message_queues();
    test_oneshot_and_periodic_alarms();

    std::cout << "test_os_thread_scheduler: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
