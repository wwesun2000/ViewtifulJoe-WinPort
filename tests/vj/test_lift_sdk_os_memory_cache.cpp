#include "decompiled/vj_lift_sdk_os_memory_cache.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::decompiled::sdk_os_mem_anchors;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    const size_t known = register_os_memory_cache_known_entries(reg);
    VJ_CHECK(known == kTotalVerifiedSymbols);

    // Reject non-entry offset (+4 inside OSAllocFromHeap)
    auto dummy_fn = [](void*, uint32_t, uint32_t) -> int32_t { return 0; };
    VJ_CHECK(reg.register_handler(kOSAllocFromHeap + 4u, "bad_non_entry", dummy_fn) ==
             DispatchRegisterStatus::NonEntryHookRejected);
    VJ_CHECK(reg.register_handler(kOSAllocFromHeap + 2u, "bad_unaligned", dummy_fn) ==
             DispatchRegisterStatus::UnalignedAddress);

    const size_t hooked = register_os_memory_cache_hooks(reg);
    VJ_CHECK(hooked == kTotalVerifiedSymbols);
    VJ_CHECK(reg.audit_report().rejected_non_entry == 1u);
    VJ_CHECK(reg.audit_report().registered_handler_count == kTotalVerifiedSymbols);

    OsMemoryCacheState st{};
    vj::runtime::PPCContext ctx{};
    vj::runtime::Memory mem{};
    ctx.reset(kOSInitAlloc);
    ctx.lr = kOSGetArenaLo;

    OsMemoryCacheExecContext exec{ &st, &ctx, &mem };
    int32_t rc = -1;

    // 1. OSArena round-trip
    const uint32_t test_lo = vj::runtime::kGcRamBase + 0x00410000u;
    const uint32_t test_hi = vj::runtime::kGcRamBase + 0x01000000u;
    ctx.r[3] = test_lo;
    VJ_CHECK(reg.dispatch(kOSSetArenaLo, &exec, 0u, 0u, rc) && rc == 0);
    ctx.r[3] = test_hi;
    VJ_CHECK(reg.dispatch(kOSSetArenaHi, &exec, 0u, 0u, rc) && rc == 0);
    VJ_CHECK(reg.dispatch(kOSGetArenaLo, &exec, 0u, 0u, rc) && ctx.r[3] == test_lo);
    VJ_CHECK(reg.dispatch(kOSGetArenaHi, &exec, 0u, 0u, rc) && ctx.r[3] == test_hi);

    // 2. OSAlloc: Init, CreateHeap, Alloc, Free + Coalesce
    ctx.r[3] = test_lo;
    ctx.r[4] = test_hi;
    ctx.r[5] = 4u;
    VJ_CHECK(reg.dispatch(kOSInitAlloc, &exec, 0u, 0u, rc) && rc == 0);
    const uint32_t heap_start = ctx.r[3];
    VJ_CHECK(heap_start > test_lo && (heap_start & 31u) == 0u);
    VJ_CHECK(mem.read_u32(test_lo) == 0xFFFFFFFFu);

    ctx.r[3] = heap_start;
    ctx.r[4] = heap_start + 0x10000u;
    VJ_CHECK(reg.dispatch(kOSCreateHeap, &exec, 0u, 0u, rc) && rc == 0 && ctx.r[3] == 0u);
    const uint32_t heap_id = ctx.r[3];

    ctx.r[3] = heap_id;
    ctx.r[4] = 128u;
    VJ_CHECK(reg.dispatch(kOSAllocFromHeap, &exec, 0u, 0u, rc) && rc == 0);
    const uint32_t p1 = ctx.r[3];
    VJ_CHECK(p1 >= heap_start + 32u && (p1 & 31u) == 0u);

    ctx.r[3] = heap_id;
    ctx.r[4] = 256u;
    VJ_CHECK(reg.dispatch(kOSAllocFromHeap, &exec, 0u, 0u, rc) && rc == 0);
    const uint32_t p2 = ctx.r[3];
    VJ_CHECK(p2 > p1 && st.heaps[0].active_allocs == 2u);

    ctx.r[3] = heap_id;
    ctx.r[4] = p1;
    VJ_CHECK(reg.dispatch(kOSFreeToHeap, &exec, 0u, 0u, rc) && rc == 0);
    ctx.r[3] = heap_id;
    ctx.r[4] = p2;
    VJ_CHECK(reg.dispatch(kOSFreeToHeap, &exec, 0u, 0u, rc) && rc == 0);
    VJ_CHECK(st.heaps[0].active_allocs == 0u);
    // Coalesced back into a single full-size free cell
    VJ_CHECK(mem.read_u32(st.heaps[0].free_list_va + 8u) == 0x10000u);

    // 3. OSMemory
    VJ_CHECK(reg.dispatch(kOSInitMemoryProtection, &exec, 0u, 0u, rc) && st.mem_protection_init);
    ctx.r[3] = kOSGetArenaHi;
    VJ_CHECK(reg.dispatch(kOSMemoryRealMode, &exec, 0u, 0u, rc) && st.real_mode_calls == 1u);
    VJ_CHECK(reg.dispatch(kOSMemoryOnReset, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);

    // 4. OSCache
    VJ_CHECK(reg.dispatch(kOSCacheInit, &exec, 0u, 0u, rc) && st.cache_initialized && st.dc_enabled && st.ic_enabled);
    ctx.r[3] = test_lo;
    ctx.r[4] = 96u;
    VJ_CHECK(reg.dispatch(kDCFlushRange, &exec, 0u, 0u, rc) && st.dc_flush_lines == 3ull && st.dc_sync_count == 1ull);
    ctx.r[3] = test_lo;
    ctx.r[4] = 64u;
    VJ_CHECK(reg.dispatch(kDCStoreRangeNoSync, &exec, 0u, 0u, rc) && st.dc_store_lines == 2ull && st.dc_sync_count == 1ull);
    ctx.r[3] = test_lo;
    ctx.r[4] = 128u;
    VJ_CHECK(reg.dispatch(kICInvalidateRange, &exec, 0u, 0u, rc) && st.ic_invalidate_lines == 4ull);
    VJ_CHECK(reg.dispatch(kLCEnable, &exec, 0u, 0u, rc) && st.lc_enabled && ((ctx.hid2 & 0x10000000u) != 0u));
    VJ_CHECK(reg.dispatch(kLCDisable, &exec, 0u, 0u, rc) && !st.lc_enabled);
    VJ_CHECK(reg.dispatch(kL2GlobalInvalidate, &exec, 0u, 0u, rc) && st.l2_invalidate_count == 1u);

    // 5. OSInterrupt
    VJ_CHECK(reg.dispatch(kOSInterruptInit, &exec, 0u, 0u, rc) && st.interrupts_initialized);
    ctx.r[3] = 0u; // disable
    VJ_CHECK(reg.dispatch(kOSRestoreInterrupts, &exec, 0u, 0u, rc) && ctx.r[3] == 1u && ((ctx.msr & 0x8000u) == 0u));
    VJ_CHECK(reg.dispatch(kOSEnableInterrupts, &exec, 0u, 0u, rc) && ctx.r[3] == 0u && ((ctx.msr & 0x8000u) != 0u));
    ctx.r[3] = 4u;
    ctx.r[4] = kDMAErrorHandler;
    VJ_CHECK(reg.dispatch(kOSSetInterruptHandler, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);
    ctx.r[3] = 4u;
    VJ_CHECK(reg.dispatch(kOSGetInterruptHandler, &exec, 0u, 0u, rc) && ctx.r[3] == kDMAErrorHandler);
    ctx.r[3] = 0x00000010u;
    VJ_CHECK(reg.dispatch(kOSUnmaskInterrupts, &exec, 0u, 0u, rc) && ((st.global_irq_mask & 0x10u) == 0u));
    ctx.r[3] = 0x00000010u;
    VJ_CHECK(reg.dispatch(kOSMaskInterrupts, &exec, 0u, 0u, rc) && ((st.global_irq_mask & 0x10u) != 0u));

    // 6. OSTime & Calendar round-trip
    const uint64_t sample_ticks = (86400ull * 366ull + 3661ull) * OsMemoryCacheState::kTimerClockHz + 20250000ull;
    ctx.tb_ticks = sample_ticks;
    VJ_CHECK(reg.dispatch(kOSGetTime, &exec, 0u, 0u, rc));
    VJ_CHECK(ctx.r[3] == static_cast<uint32_t>(sample_ticks >> 32u));
    VJ_CHECK(ctx.r[4] == static_cast<uint32_t>(sample_ticks & 0xFFFFFFFFull));

    const uint32_t cal_va = vj::runtime::kGcRamBase + 0x00401000u;
    ctx.r[3] = static_cast<uint32_t>(sample_ticks >> 32u);
    ctx.r[4] = static_cast<uint32_t>(sample_ticks & 0xFFFFFFFFull);
    ctx.r[5] = cal_va;
    VJ_CHECK(reg.dispatch(kOSTicksToCalendarTime, &exec, 0u, 0u, rc) && rc == 0);
    VJ_CHECK(mem.read_s32(cal_va + 20u) == 2001); // 2000 was leap year (366 days) -> 2001-01-01
    VJ_CHECK(mem.read_s32(cal_va + 16u) == 0);    // Jan
    VJ_CHECK(mem.read_s32(cal_va + 12u) == 1);    // day 1
    VJ_CHECK(mem.read_s32(cal_va +  8u) == 1);    // 01:01:01.500
    VJ_CHECK(mem.read_s32(cal_va +  4u) == 1);
    VJ_CHECK(mem.read_s32(cal_va +  0u) == 1);
    VJ_CHECK(mem.read_s32(cal_va + 32u) == 500);

    ctx.r[3] = cal_va;
    VJ_CHECK(reg.dispatch(kOSCalendarTimeToTicks, &exec, 0u, 0u, rc) && rc == 0);
    const uint64_t rt_ticks = (static_cast<uint64_t>(ctx.r[3]) << 32u) | static_cast<uint64_t>(ctx.r[4]);
    VJ_CHECK(rt_ticks == sample_ticks);

    std::printf("test_lift_sdk_os_memory_cache: %d assertions, %d failures\n", g_assertions, g_failures);
    return (g_failures == 0 && g_assertions >= 30) ? EXIT_SUCCESS : EXIT_FAILURE;
}
