#include "runtime/vj_dvd_stream_scheduler.hpp"

#include <cstdint>
#include <iostream>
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

void test_priority_preemption_and_cancellation() {
    using namespace vj::runtime;
    VjDvdStreamScheduler sched(1024u);

    std::vector<uint8_t> disc(4096u);
    for (size_t i = 0u; i < disc.size(); ++i) {
        disc[i] = static_cast<uint8_t>((i * 7u + 3u) & 0xFFu);
    }

    sched.set_backing_reader([&](uint32_t off, uint32_t len, std::vector<uint8_t>& out) -> bool {
        if (static_cast<size_t>(off) + len > disc.size()) return false;
        out.assign(disc.begin() + static_cast<std::ptrdiff_t>(off),
                   disc.begin() + static_cast<std::ptrdiff_t>(off + len));
        return true;
    });

    std::vector<uint64_t> exec_order;
    std::vector<DvdSchedStatus> statuses;
    auto cb = [&](const DvdSchedCompletion& c) {
        exec_order.push_back(c.request_id);
        statuses.push_back(c.status);
    };

    const uint64_t id_low   = sched.enqueue_read(0u, 32u, 3u, cb);
    const uint64_t id_med   = sched.enqueue_read(32u, 32u, 2u, cb);
    const uint64_t id_hi1   = sched.enqueue_read(64u, 32u, 0u, cb);
    const uint64_t id_hi2   = sched.enqueue_read(96u, 32u, 0u, cb);
    const uint64_t id_can   = sched.enqueue_read(128u, 32u, 1u, cb);

    // Cancel id_can before pumping
    CHECK(sched.cancel_request(id_can));
    CHECK(!sched.cancel_request(9999ull));
    CHECK(sched.stats().pending_requests == 4u);
    CHECK(sched.stats().canceled == 1ull);

    CHECK(sched.pump_all() == 4u);
    CHECK(sched.stats().pending_requests == 0u);
    CHECK(sched.stats().completed == 4ull);

    CHECK(sched.flush_callbacks() == 5u);
    CHECK(exec_order.size() == 5u);
    // Cancel callback was queued first, then prio 0 FIFO (hi1, hi2), then prio 2 (med), then prio 3 (low)
    CHECK(exec_order[0] == id_can && statuses[0] == DvdSchedStatus::Canceled);
    CHECK(exec_order[1] == id_hi1 && statuses[1] == DvdSchedStatus::Completed);
    CHECK(exec_order[2] == id_hi2 && statuses[2] == DvdSchedStatus::Completed);
    CHECK(exec_order[3] == id_med && statuses[3] == DvdSchedStatus::Completed);
    CHECK(exec_order[4] == id_low && statuses[4] == DvdSchedStatus::Completed);

    // Out-of-bounds read yields IoError cleanly
    DvdSchedStatus err_st = DvdSchedStatus::Queued;
    (void)sched.enqueue_read(8000u, 64u, 1u, [&](const DvdSchedCompletion& c) { err_st = c.status; });
    CHECK(sched.pump_next());
    CHECK(sched.flush_callbacks() == 1u);
    CHECK(err_st == DvdSchedStatus::IoError);
    CHECK(sched.stats().io_errors == 1ull);
}

void test_stream_ring_continuity_and_cancel() {
    using namespace vj::runtime;
    VjDvdStreamScheduler sched(512u);

    std::vector<uint8_t> track(1200u);
    for (size_t i = 0u; i < track.size(); ++i) {
        track[i] = static_cast<uint8_t>(i & 0xFFu);
    }

    sched.set_backing_reader([&](uint32_t off, uint32_t len, std::vector<uint8_t>& out) -> bool {
        if (static_cast<size_t>(off) + len > track.size()) return false;
        out.assign(track.begin() + static_cast<std::ptrdiff_t>(off),
                   track.begin() + static_cast<std::ptrdiff_t>(off + len));
        return true;
    });

    bool ready_fired = false;
    CHECK(sched.prepare_stream_async(0u, 1200u, 256u, true, [&](const DvdSchedCompletion& c) {
        ready_fired = (c.status == DvdSchedStatus::Completed && c.bytes_transferred == 256u);
    }));
    CHECK(sched.flush_callbacks() == 1u);
    CHECK(ready_fired);
    CHECK(sched.stream_state().active);
    CHECK(sched.stream_state().ring_buffered == 256u);

    // Prefetch second chunk (fills 512-byte ring)
    CHECK(sched.prefetch_stream_chunk() == 256u);
    CHECK(sched.stream_state().ring_buffered == 512u);

    // Consume 400 bytes, then prefetch across ring wraparound, verify byte-exact continuity across loop
    std::vector<uint8_t> consumed_all;
    uint8_t tmp[400]{};
    CHECK(sched.consume_stream_bytes(tmp, 400u) == 400u);
    consumed_all.insert(consumed_all.end(), tmp, tmp + 400u);
    CHECK(sched.stream_state().ring_buffered == 112u);

    // Pull remaining track chunks + loop wraparound
    for (int step = 0; step < 6; ++step) {
        (void)sched.prefetch_stream_chunk();
        uint8_t block[200]{};
        const size_t got = sched.consume_stream_bytes(block, 200u);
        consumed_all.insert(consumed_all.end(), block, block + got);
    }

    CHECK(consumed_all.size() >= 1400u);
    bool byte_match = true;
    for (size_t i = 0u; i < consumed_all.size(); ++i) {
        if (consumed_all[i] != track[i % track.size()]) {
            byte_match = false;
            break;
        }
    }
    CHECK(byte_match);

    // Cancel stream cleans up ring buffer and emits cancellation callback
    bool cancel_fired = false;
    sched.cancel_stream([&](const DvdSchedCompletion& c) {
        cancel_fired = (c.status == DvdSchedStatus::Canceled);
    });
    CHECK(!sched.stream_state().active);
    CHECK(sched.stream_state().ring_buffered == 0u);
    CHECK(sched.flush_callbacks() == 1u);
    CHECK(cancel_fired);
}

} // namespace

int main() {
    test_priority_preemption_and_cancellation();
    test_stream_ring_continuity_and_cancel();

    std::cout << "VjDvdStreamScheduler tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
