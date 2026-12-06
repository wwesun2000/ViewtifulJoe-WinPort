#include "vj_mem_arena_mmu_guard.hpp"

#include <cstdint>
#include <iostream>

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

void test_arena_bumping_and_alignment() {
    vj::runtime::VjMemArenaMmuGuard mmu;
    const uint32_t base = vj::runtime::kMemGuardCachedBase;

    VJ_EXPECT(mmu.os_set_mem1_arena_lo(base + 0x00400001u));
    VJ_EXPECT(mmu.os_set_mem1_arena_hi(base + 0x00401000u));
    VJ_EXPECT(mmu.arena_free_bytes() == 0x0FFFu);

    // 32-byte aligned allocation from ArenaLo
    const uint32_t p1 = mmu.os_alloc_from_mem1_arena_lo(128u, 32u);
    VJ_EXPECT(p1 == base + 0x00400020u);
    VJ_EXPECT((p1 % 32u) == 0u);
    VJ_EXPECT(mmu.os_get_mem1_arena_lo() == base + 0x004000A0u);

    // 64-byte aligned allocation from ArenaHi downward
    const uint32_t p2 = mmu.os_alloc_from_mem1_arena_hi(100u, 64u);
    VJ_EXPECT((p2 % 64u) == 0u);
    VJ_EXPECT(p2 == base + 0x00400F80u);
    VJ_EXPECT(mmu.os_get_mem1_arena_hi() == p2);

    // Exhaustion logs ArenaExhausted fault
    const uint32_t p_fail = mmu.os_alloc_from_mem1_arena_lo(0x10000u, 32u);
    VJ_EXPECT(p_fail == 0u);
    VJ_EXPECT(!mmu.fault_log().empty());
    VJ_EXPECT(mmu.fault_log().back().fault_kind == vj::runtime::MemGuardFaultKind::ArenaExhausted);
}

void test_cached_uncached_aliases_and_l1_dma() {
    vj::runtime::VjMemArenaMmuGuard mmu;
    const uint32_t cached_va   = vj::runtime::kMemGuardCachedBase + 0x00123400u;
    const uint32_t uncached_va = vj::runtime::kMemGuardUncachedBase + 0x00123400u;

    VJ_EXPECT(vj::runtime::VjMemArenaMmuGuard::to_uncached_va(cached_va) == uncached_va);
    VJ_EXPECT(vj::runtime::VjMemArenaMmuGuard::to_cached_va(uncached_va) == cached_va);
    VJ_EXPECT(vj::runtime::VjMemArenaMmuGuard::are_mem1_aliases(cached_va, uncached_va));
    VJ_EXPECT(!vj::runtime::VjMemArenaMmuGuard::are_mem1_aliases(cached_va, cached_va + 4u));

    const auto tc = mmu.translate(cached_va, 64u);
    const auto tu = mmu.translate(uncached_va, 64u);
    VJ_EXPECT(tc.valid && tu.valid);
    VJ_EXPECT(tc.region == vj::runtime::MemGuardRegion::Mem1Cached);
    VJ_EXPECT(tu.region == vj::runtime::MemGuardRegion::Mem1Uncached);
    VJ_EXPECT(tc.physical_off == tu.physical_off);
    VJ_EXPECT(tc.cached_alias == tu.cached_alias);
    VJ_EXPECT(tc.uncached_alias == tu.uncached_alias);

    // ARAM translation succeeds within 16 MiB window
    const auto ta = mmu.translate(vj::runtime::kMemGuardAramBase + 0x1000u, 256u);
    VJ_EXPECT(ta.valid && ta.region == vj::runtime::MemGuardRegion::Aram);

    // Locked-L1 access fails when disabled, succeeds once enabled
    const uint32_t l1_va = vj::runtime::kMemGuardLockedL1Base + 0x0040u;
    VJ_EXPECT(!mmu.validate_access(l1_va, 32u, vj::runtime::MemGuardAccessKind::Read, 1u));
    VJ_EXPECT(mmu.fault_log().back().fault_kind == vj::runtime::MemGuardFaultKind::LockedL1Disabled);

    mmu.set_locked_l1_enabled(true);
    VJ_EXPECT(mmu.validate_access(l1_va, 32u, vj::runtime::MemGuardAccessKind::Read, 1u));

    // Unaligned Locked-L1 DMA rejected
    VJ_EXPECT(!mmu.dma_locked_l1_cachelines(cached_va + 4u, l1_va, 64u, false));
    VJ_EXPECT(mmu.fault_log().back().fault_kind == vj::runtime::MemGuardFaultKind::UnalignedCacheline);

    // 32-byte aligned Locked-L1 DMA succeeds
    VJ_EXPECT(mmu.dma_locked_l1_cachelines(cached_va, l1_va, 128u, true));
    VJ_EXPECT(mmu.stats().l1_dma_transfers == 1ull);
    VJ_EXPECT(mmu.stats().l1_dma_bytes == 128ull);
}

void test_stack_guard_violation_and_oob_telemetry() {
    vj::runtime::VjMemArenaMmuGuard mmu;
    const uint32_t stack_bot = vj::runtime::kMemGuardCachedBase + 0x01700000u;
    const uint32_t stack_top = stack_bot + 0x4000u;

    VJ_EXPECT(mmu.register_stack_guard(77u, stack_bot, stack_top, 256u, vj::runtime::kMemGuardDefaultCanary));
    VJ_EXPECT(mmu.find_stack_guard(77u) != nullptr);

    // Valid SP above guard zone with intact canary
    VJ_EXPECT(mmu.check_stack_pointer(77u, stack_bot + 512u, vj::runtime::kMemGuardDefaultCanary));
    VJ_EXPECT(!mmu.find_stack_guard(77u)->violated);

    // Corrupted canary triggers StackGuardViolation
    VJ_EXPECT(!mmu.check_stack_pointer(77u, stack_bot + 512u, 0xBAD00000u));
    VJ_EXPECT(mmu.find_stack_guard(77u)->violated);
    VJ_EXPECT(mmu.fault_log().back().fault_kind == vj::runtime::MemGuardFaultKind::StackGuardViolation);

    // Uncached write intersecting stack guard page also triggers StackGuardViolation
    const uint32_t uncached_guard = vj::runtime::VjMemArenaMmuGuard::to_uncached_va(stack_bot + 16u);
    VJ_EXPECT(!mmu.validate_access(uncached_guard, 8u, vj::runtime::MemGuardAccessKind::Write, 77u));
    VJ_EXPECT(mmu.fault_log().back().fault_kind == vj::runtime::MemGuardFaultKind::StackGuardViolation);

    // Out-of-range trap telemetry
    VJ_EXPECT(!mmu.validate_access(0x70000000u, 4u, vj::runtime::MemGuardAccessKind::Read, 99u));
    VJ_EXPECT(mmu.fault_log().back().fault_kind == vj::runtime::MemGuardFaultKind::OutOfRange);
    VJ_EXPECT(mmu.fault_log().back().context_tag == 99u);
    VJ_EXPECT(mmu.unregister_stack_guard(77u));
    VJ_EXPECT(mmu.stats().active_stack_guards == 0u);
}

} // namespace

int main() {
    test_arena_bumping_and_alignment();
    test_cached_uncached_aliases_and_l1_dma();
    test_stack_guard_violation_and_oob_telemetry();

    std::cout << "test_mem_arena_mmu_guard: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
