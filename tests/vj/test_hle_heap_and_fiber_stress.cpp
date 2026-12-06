#include "vj_dolphin_hle.hpp"
#include "vj_game_adapter.hpp"
#include "vj_host_common.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check_true((expr), #expr, __LINE__)

void write_heap_and_thread_sdk_json(const std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    std::ofstream out(path, std::ios::trunc);
    out << R"({
  "symbols": [
    {"name": "OSInitAlloc",        "address": "0x801C2000"},
    {"name": "OSCreateHeap",       "address": "0x801C2100"},
    {"name": "OSDestroyHeap",      "address": "0x801C2180"},
    {"name": "OSCheckHeap",        "address": "0x801C21C0"},
    {"name": "OSSetCurrentHeap",   "address": "0x801C2200"},
    {"name": "OSAllocFromHeap",    "address": "0x801C2300"},
    {"name": "OSFreeToHeap",       "address": "0x801C2400"},
    {"name": "OSCreateThread",     "address": "0x801C3200"},
    {"name": "OSResumeThread",     "address": "0x801C3300"},
    {"name": "OSSuspendThread",    "address": "0x801C3400"},
    {"name": "OSSleepThread",      "address": "0x801C3500"},
    {"name": "OSWakeupThread",     "address": "0x801C3600"},
    {"name": "OSSetThreadPriority","address": "0x801C3700"},
    {"name": "OSExitThread",       "address": "0x801C3800"},
    {"name": "OSInitMessageQueue", "address": "0x801C3900"},
    {"name": "OSSendMessage",      "address": "0x801C3A00"},
    {"name": "OSReceiveMessage",   "address": "0x801C3B00"},
    {"name": "SIGetTypeAsync",     "address": "0x801C7D48"}
  ]
})";
}

bool call_hle(
    vj::runtime::PpcInterpreter& interp,
    vj::runtime::PPCContext& ctx,
    vj::runtime::Memory& mem,
    uint32_t entry_va
) {
    ctx.pc = entry_va;
    ctx.lr = 0u;
    const auto res = interp.run_budget(ctx, mem, 1u);
    return res.executed > 0u || res.status == vj::runtime::StepStatus::HookHandled ||
           res.status == vj::runtime::StepStatus::HaltedReturnToZero ||
           res.status == vj::runtime::StepStatus::FrameYield ||
           res.status == vj::runtime::StepStatus::ThreadYield;
}

void test_osheap_freelist_coalescing_and_reuse_stress() {
    vj::runtime::IsoStreamReader iso;
    vj::runtime::VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> pads{};
    vj::runtime::VjDolphinHle hle(iso, audio, pads);
    vj::runtime::PpcInterpreter interp;
    vj::runtime::Memory mem;
    vj::runtime::PPCContext ctx;

    const std::string json_path = "build/test_w27_sdk_matches.json";
    write_heap_and_thread_sdk_json(json_path);
    hle.reset(0x80340000u, 0x817B0000u);
    CHECK(hle.register_from_sdk_matches_json(interp, json_path) >= 16u);
    ctx.reset(0x80003100u, 0x817FFF00u, 0x80340440u, 0x80350440u);

    // Create a 64 KiB heap [0x80400000, 0x80410000)
    constexpr uint32_t kHeapStart = 0x80400000u;
    constexpr uint32_t kHeapSize  = 65536u;
    ctx.r[3] = kHeapStart;
    ctx.r[4] = kHeapStart + kHeapSize;
    CHECK(call_hle(interp, ctx, mem, 0x801C2100u));
    const int32_t heap_id = static_cast<int32_t>(ctx.r[3]);
    CHECK(heap_id >= 0);

    // Set current heap
    ctx.r[3] = static_cast<uint32_t>(heap_id);
    CHECK(call_hle(interp, ctx, mem, 0x801C2200u));

    // Stress 250 stage-load cycles allocating 4 x 4096 B = 16 KiB per cycle (> 4 MB cumulative in 64 KiB heap!)
    for (int cycle = 0; cycle < 250; ++cycle) {
        std::array<uint32_t, 4> ptrs{};
        for (size_t i = 0u; i < ptrs.size(); ++i) {
            ctx.r[3] = static_cast<uint32_t>(heap_id);
            ctx.r[4] = 4096u;
            CHECK(call_hle(interp, ctx, mem, 0x801C2300u));
            ptrs[i] = ctx.r[3];
            CHECK(ptrs[i] >= kHeapStart && (ptrs[i] + 4096u) <= (kHeapStart + kHeapSize));
            CHECK((ptrs[i] & 31u) == 0u);
        }
        // Free in non-sequential order (1, 3, 0, 2) to exercise both predecessor and successor coalescing
        const std::array<size_t, 4> free_order = {1u, 3u, 0u, 2u};
        for (size_t idx : free_order) {
            ctx.r[3] = static_cast<uint32_t>(heap_id);
            ctx.r[4] = ptrs[idx];
            CHECK(call_hle(interp, ctx, mem, 0x801C2400u));
        }
    }

    // After all frees, entire 64 KiB heap must be coalesced back into a single 64 KiB free block
    const auto st = hle.heap_stats(heap_id);
    CHECK(st.active);
    CHECK(st.total_bytes == kHeapSize);
    CHECK(st.allocated_bytes == 0u);
    CHECK(st.free_bytes == kHeapSize);
    CHECK(st.active_allocations == 0u);
    CHECK(st.free_block_count == 1u);
    CHECK(st.total_alloc_calls == 1000ull);
    CHECK(st.total_free_calls == 1000ull);
    CHECK(st.coalesced_merges >= 750ull);

    // OSCheckHeap must report full 64 KiB free
    ctx.r[3] = static_cast<uint32_t>(heap_id);
    CHECK(call_hle(interp, ctx, mem, 0x801C21C0u));
    CHECK(ctx.r[3] == kHeapSize);

    // Allocate the entire 64 KiB as one contiguous block (proves coalescing succeeded!)
    ctx.r[3] = static_cast<uint32_t>(heap_id);
    ctx.r[4] = kHeapSize;
    CHECK(call_hle(interp, ctx, mem, 0x801C2300u));
    const uint32_t full_ptr = ctx.r[3];
    CHECK(full_ptr == kHeapStart);

    // Double-free & null-free safety
    ctx.r[3] = static_cast<uint32_t>(heap_id);
    ctx.r[4] = full_ptr;
    CHECK(call_hle(interp, ctx, mem, 0x801C2400u));
    ctx.r[3] = static_cast<uint32_t>(heap_id);
    ctx.r[4] = full_ptr; // double-free must be ignored cleanly
    CHECK(call_hle(interp, ctx, mem, 0x801C2400u));
    ctx.r[3] = static_cast<uint32_t>(heap_id);
    ctx.r[4] = 0u; // null-free must be ignored cleanly
    CHECK(call_hle(interp, ctx, mem, 0x801C2400u));

    const auto st2 = hle.heap_stats(heap_id);
    CHECK(st2.free_bytes == kHeapSize && st2.free_block_count == 1u);
}

void test_six_million_insn_stage_loader_and_blocking_receive() {
    vj::runtime::IsoStreamReader iso;
    vj::runtime::VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> pads{};
    vj::runtime::VjDolphinHle hle(iso, audio, pads);
    vj::runtime::PpcInterpreter interp;
    vj::runtime::Memory mem;
    vj::runtime::PPCContext ctx;

    const std::string json_path = "build/test_w27_sdk_matches.json";
    hle.reset(0x80340000u, 0x817B0000u);
    CHECK(hle.register_from_sdk_matches_json(interp, json_path) >= 16u);
    ctx.reset(0x80003100u, 0x817FFF00u, 0x80340440u, 0x80350440u);

    const uint32_t mq_va     = 0x80024000u;
    const uint32_t mq_buf    = 0x80024100u;
    const uint32_t out_va    = 0x80024200u;
    const uint32_t th_loader = 0x80025000u;
    const uint32_t fn_loader = 0x80012000u;
    const uint32_t fn_send   = 0x80012040u;
    const uint32_t cb_va     = 0x80012080u;

    // Initialize message queue (capacity 4)
    ctx.r[3] = mq_va; ctx.r[4] = mq_buf; ctx.r[5] = 4u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3900u));

    // Write real PPC guest loop at fn_loader (0x80012000) executing > 6,300,000 instructions:
    //   0x80012000: lis   r20, 0x0020          (0x3E800020) -> 2,097,152 iterations * 3 insns = 6,291,456 insns
    //   0x80012004: addi  r20, r20, -1         (0x3A94FFFF)
    //   0x80012008: cmpwi cr0, r20, 0          (0x2C140000)
    //   0x8001200C: bne   0x80012004 (-8)      (0x4082FFF8)
    //   0x80012010: b     0x80012040 (+0x30)   (0x48000030)
    mem.write_u32(fn_loader + 0x00u, 0x3E800020u);
    mem.write_u32(fn_loader + 0x04u, 0x3A94FFFFu);
    mem.write_u32(fn_loader + 0x08u, 0x2C140000u);
    mem.write_u32(fn_loader + 0x0Cu, 0x4082FFF8u);
    mem.write_u32(fn_loader + 0x10u, 0x48000030u);

    // At fn_send (0x80012040): queue a deferred callback via SIGetTypeAsync; that callback sends the completion message!
    bool deferred_cb_fired = false;
    mem.write_u32(cb_va, 0x4E800020u);
    interp.register_hook(cb_va, [&](vj::runtime::PPCContext& tc, vj::runtime::Memory& m) {
        deferred_cb_fired = true;
        tc.r[3] = mq_va;
        tc.r[4] = 0x57A6E10Du;
        tc.r[5] = 0u;
        tc.lr   = 0u;
        tc.pc   = 0x801C3A00u; // OSSendMessage
        (void)interp.run_budget(tc, m, 1u);
        tc.pc = 0u;
        return true;
    });

    uint64_t loader_insns_at_completion = 0ull;
    mem.write_u32(fn_send, 0x4E800020u);
    interp.register_hook(fn_send, [&](vj::runtime::PPCContext& tc, vj::runtime::Memory& m) {
        loader_insns_at_completion = tc.insn_count;
        // Enqueue deferred callback via SIGetTypeAsync(0, cb_va)
        tc.r[3] = 0u;
        tc.r[4] = cb_va;
        tc.lr   = 0u;
        tc.pc   = 0x801C7D48u;
        (void)interp.run_budget(tc, m, 1u);
        tc.pc = 0u; // Exit worker thread
        return true;
    });

    // Create background stage-loader thread (priority 12) and resume it
    ctx.r[3] = th_loader; ctx.r[4] = fn_loader; ctx.r[5] = 0u;
    ctx.r[6] = 0x8003A000u; ctx.r[7] = 0x2000u; ctx.r[8] = 12u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3200u));

    ctx.r[3] = th_loader;
    CHECK(call_hle(interp, ctx, mem, 0x801C3300u));
    // First OSResumeThread only runs 400k insns, so loader is still running (NOT finished yet!)
    CHECK(!deferred_cb_fired);

    // Main thread now calls blocking OSReceiveMessage(mq_va, out_va, OS_MESSAGE_BLOCK=1)
    ctx.r[3] = mq_va; ctx.r[4] = out_va; ctx.r[5] = 1u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3B00u));
    CHECK(ctx.r[3] == 1u);
    CHECK(deferred_cb_fired);
    CHECK(mem.read_u32(out_va) == 0x57A6E10Du);
    CHECK(loader_insns_at_completion >= 6000000ull);
    CHECK(hle.blocking_msg_timeouts() == 0u);
    CHECK(hle.blocking_msg_spins() >= 10u);
}

void test_blocking_receive_deadlock_timeout_guard() {
    vj::runtime::IsoStreamReader iso;
    vj::runtime::VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> pads{};
    vj::runtime::VjDolphinHle hle(iso, audio, pads);
    vj::runtime::PpcInterpreter interp;
    vj::runtime::Memory mem;
    vj::runtime::PPCContext ctx;

    const std::string json_path = "build/test_w27_sdk_matches.json";
    hle.reset(0x80340000u, 0x817B0000u);
    CHECK(hle.register_from_sdk_matches_json(interp, json_path) >= 16u);
    ctx.reset(0x80003100u, 0x817FFF00u, 0x80340440u, 0x80350440u);

    const uint32_t mq_va  = 0x80026000u;
    const uint32_t mq_buf = 0x80026100u;
    const uint32_t out_va = 0x80026200u;
    ctx.r[3] = mq_va; ctx.r[4] = mq_buf; ctx.r[5] = 2u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3900u));

    // No producer thread exists: blocking OSReceiveMessage must break out cleanly via deadlock guard
    ctx.r[3] = mq_va; ctx.r[4] = out_va; ctx.r[5] = 1u;
    CHECK(call_hle(interp, ctx, mem, 0x801C3B00u));
    CHECK(ctx.r[3] == 0u);
    CHECK(hle.blocking_msg_timeouts() == 1u);
}

} // namespace

int main() {
    test_osheap_freelist_coalescing_and_reuse_stress();
    test_six_million_insn_stage_loader_and_blocking_receive();
    test_blocking_receive_deadlock_timeout_guard();

    if (g_failures != 0) {
        std::cerr << "[FAIL] test_hle_heap_and_fiber_stress: " << g_failures << " failure(s).\n";
        return 1;
    }
    std::cout << "[PASS] test_hle_heap_and_fiber_stress: all checks passed.\n";
    return 0;
}
