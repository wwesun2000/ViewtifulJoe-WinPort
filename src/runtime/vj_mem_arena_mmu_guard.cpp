#include "vj_mem_arena_mmu_guard.hpp"

#include <algorithm>
#include <utility>

namespace vj::runtime {

VjMemArenaMmuGuard::VjMemArenaMmuGuard() {
    reset();
}

void VjMemArenaMmuGuard::reset() {
    arena_lo_          = kMemGuardCachedBase + 0x00340000u;
    arena_hi_          = kMemGuardCachedBase + 0x017C0000u;
    locked_l1_enabled_ = false;
    translations_ok_   = 0ull;
    faults_recorded_   = 0ull;
    l1_dma_transfers_  = 0ull;
    l1_dma_bytes_      = 0ull;
    stack_guards_.clear();
    fault_log_.clear();
}

uint32_t VjMemArenaMmuGuard::align_up(uint32_t val, uint32_t alignment) noexcept {
    const uint32_t mask = alignment - 1u;
    return (val + mask) & ~mask;
}

uint32_t VjMemArenaMmuGuard::align_down(uint32_t val, uint32_t alignment) noexcept {
    const uint32_t mask = alignment - 1u;
    return val & ~mask;
}

bool VjMemArenaMmuGuard::os_set_mem1_arena_lo(uint32_t vaddr) noexcept {
    const uint32_t cached = to_cached_va(vaddr);
    if (cached < kMemGuardCachedBase || cached > (kMemGuardCachedBase + kMemGuardMem1Size)) {
        return false;
    }
    if (cached > arena_hi_) {
        return false;
    }
    arena_lo_ = cached;
    return true;
}

bool VjMemArenaMmuGuard::os_set_mem1_arena_hi(uint32_t vaddr) noexcept {
    const uint32_t cached = to_cached_va(vaddr);
    if (cached < kMemGuardCachedBase || cached > (kMemGuardCachedBase + kMemGuardMem1Size)) {
        return false;
    }
    if (cached < arena_lo_) {
        return false;
    }
    arena_hi_ = cached;
    return true;
}

uint32_t VjMemArenaMmuGuard::os_alloc_from_mem1_arena_lo(uint32_t byte_size, uint32_t alignment) {
    if (byte_size == 0u || !is_valid_power_of_two(alignment)) {
        return 0u;
    }
    const uint32_t aligned_lo = align_up(arena_lo_, alignment);
    if (aligned_lo < arena_lo_ || aligned_lo > arena_hi_ || (arena_hi_ - aligned_lo) < byte_size) {
        record_fault(
            MemGuardFaultKind::ArenaExhausted,
            MemGuardAccessKind::Write,
            arena_lo_,
            byte_size,
            0u,
            "MEM1 ArenaLo allocation exceeded ArenaHi"
        );
        return 0u;
    }
    arena_lo_ = aligned_lo + byte_size;
    return aligned_lo;
}

uint32_t VjMemArenaMmuGuard::os_alloc_from_mem1_arena_hi(uint32_t byte_size, uint32_t alignment) {
    if (byte_size == 0u || !is_valid_power_of_two(alignment)) {
        return 0u;
    }
    if (arena_hi_ < arena_lo_ || (arena_hi_ - arena_lo_) < byte_size) {
        record_fault(
            MemGuardFaultKind::ArenaExhausted,
            MemGuardAccessKind::Write,
            arena_hi_,
            byte_size,
            0u,
            "MEM1 ArenaHi allocation underflowed ArenaLo"
        );
        return 0u;
    }
    const uint32_t candidate = align_down(arena_hi_ - byte_size, alignment);
    if (candidate < arena_lo_) {
        record_fault(
            MemGuardFaultKind::ArenaExhausted,
            MemGuardAccessKind::Write,
            arena_hi_,
            byte_size,
            0u,
            "MEM1 aligned ArenaHi allocation underflowed ArenaLo"
        );
        return 0u;
    }
    arena_hi_ = candidate;
    return candidate;
}

uint32_t VjMemArenaMmuGuard::to_cached_va(uint32_t vaddr) noexcept {
    if (vaddr >= kMemGuardUncachedBase && vaddr < (kMemGuardUncachedBase + kMemGuardMem1Size)) {
        return kMemGuardCachedBase + (vaddr - kMemGuardUncachedBase);
    }
    return vaddr;
}

uint32_t VjMemArenaMmuGuard::to_uncached_va(uint32_t vaddr) noexcept {
    if (vaddr >= kMemGuardCachedBase && vaddr < (kMemGuardCachedBase + kMemGuardMem1Size)) {
        return kMemGuardUncachedBase + (vaddr - kMemGuardCachedBase);
    }
    return vaddr;
}

bool VjMemArenaMmuGuard::are_mem1_aliases(uint32_t va_a, uint32_t va_b) noexcept {
    const uint32_t ca = to_cached_va(va_a);
    const uint32_t cb = to_cached_va(va_b);
    const bool a_in_mem1 = (ca >= kMemGuardCachedBase) && (ca < (kMemGuardCachedBase + kMemGuardMem1Size));
    const bool b_in_mem1 = (cb >= kMemGuardCachedBase) && (cb < (kMemGuardCachedBase + kMemGuardMem1Size));
    return a_in_mem1 && b_in_mem1 && (ca == cb);
}

MemGuardTranslation VjMemArenaMmuGuard::translate(uint32_t vaddr, uint32_t access_size) const noexcept {
    MemGuardTranslation t{};
    t.effective_va = vaddr;
    if (access_size == 0u) {
        return t;
    }

    if (vaddr >= kMemGuardCachedBase && vaddr < (kMemGuardCachedBase + kMemGuardMem1Size)) {
        const uint32_t off = vaddr - kMemGuardCachedBase;
        if ((kMemGuardMem1Size - off) < access_size) {
            return t;
        }
        t.valid          = true;
        t.region         = MemGuardRegion::Mem1Cached;
        t.physical_off   = off;
        t.cached_alias   = kMemGuardCachedBase + off;
        t.uncached_alias = kMemGuardUncachedBase + off;
        return t;
    }

    if (vaddr >= kMemGuardUncachedBase && vaddr < (kMemGuardUncachedBase + kMemGuardMem1Size)) {
        const uint32_t off = vaddr - kMemGuardUncachedBase;
        if ((kMemGuardMem1Size - off) < access_size) {
            return t;
        }
        t.valid          = true;
        t.region         = MemGuardRegion::Mem1Uncached;
        t.physical_off   = off;
        t.cached_alias   = kMemGuardCachedBase + off;
        t.uncached_alias = kMemGuardUncachedBase + off;
        return t;
    }

    if (vaddr >= kMemGuardAramBase && vaddr < (kMemGuardAramBase + kMemGuardAramSize)) {
        const uint32_t off = vaddr - kMemGuardAramBase;
        if ((kMemGuardAramSize - off) < access_size) {
            return t;
        }
        t.valid        = true;
        t.region       = MemGuardRegion::Aram;
        t.physical_off = off;
        return t;
    }

    if (vaddr >= kMemGuardLockedL1Base && vaddr < (kMemGuardLockedL1Base + kMemGuardLockedL1Size)) {
        const uint32_t off = vaddr - kMemGuardLockedL1Base;
        if (!locked_l1_enabled_ || (kMemGuardLockedL1Size - off) < access_size) {
            return t;
        }
        t.valid        = true;
        t.region       = MemGuardRegion::LockedL1Cache;
        t.physical_off = off;
        return t;
    }

    return t;
}

bool VjMemArenaMmuGuard::validate_access(
    uint32_t vaddr,
    uint32_t access_size,
    MemGuardAccessKind access_kind,
    uint32_t context_tag
) {
    // Check Locked-L1 disabled specifically for precise telemetry
    if (vaddr >= kMemGuardLockedL1Base && vaddr < (kMemGuardLockedL1Base + kMemGuardLockedL1Size) &&
        !locked_l1_enabled_) {
        record_fault(
            MemGuardFaultKind::LockedL1Disabled,
            access_kind,
            vaddr,
            access_size,
            context_tag,
            "Access to Locked-L1 window while HID2.LCE is disabled"
        );
        return false;
    }

    const MemGuardTranslation t = translate(vaddr, access_size);
    if (!t.valid) {
        record_fault(
            MemGuardFaultKind::OutOfRange,
            access_kind,
            vaddr,
            access_size,
            context_tag,
            "Effective address out of mapped MEM1/ARAM/Locked-L1 range"
        );
        return false;
    }

    // Check against active stack guard zones on writes into MEM1
    if (access_kind == MemGuardAccessKind::Write &&
        (t.region == MemGuardRegion::Mem1Cached || t.region == MemGuardRegion::Mem1Uncached)) {
        const uint32_t write_lo = t.cached_alias;
        const uint32_t write_hi = write_lo + access_size;
        for (auto& sg : stack_guards_) {
            if (!sg.active) {
                continue;
            }
            const uint32_t guard_lo = sg.stack_bottom_va;
            const uint32_t guard_hi = sg.stack_bottom_va + sg.guard_bytes;
            if (write_lo < guard_hi && write_hi > guard_lo) {
                sg.violated = true;
                record_fault(
                    MemGuardFaultKind::StackGuardViolation,
                    access_kind,
                    vaddr,
                    access_size,
                    sg.thread_tag,
                    "Write intersected active thread stack guard page"
                );
                return false;
            }
        }
    }

    ++translations_ok_;
    return true;
}

bool VjMemArenaMmuGuard::dma_locked_l1_cachelines(
    uint32_t mem1_va,
    uint32_t l1_va,
    uint32_t byte_size,
    bool l1_to_mem1
) {
    if (!locked_l1_enabled_) {
        record_fault(
            MemGuardFaultKind::LockedL1Disabled,
            MemGuardAccessKind::Dma,
            l1_va,
            byte_size,
            0u,
            "Locked-L1 DMA attempted while Locked-L1 is disabled"
        );
        return false;
    }

    if (byte_size == 0u ||
        (byte_size % kMemGuardCachelineSize) != 0u ||
        (mem1_va % kMemGuardCachelineSize) != 0u ||
        (l1_va % kMemGuardCachelineSize) != 0u) {
        record_fault(
            MemGuardFaultKind::UnalignedCacheline,
            MemGuardAccessKind::Dma,
            l1_to_mem1 ? mem1_va : l1_va,
            byte_size,
            0u,
            "Locked-L1 DMA requires 32-byte cacheline alignment and size multiple"
        );
        return false;
    }

    const MemGuardTranslation t_mem1 = translate(mem1_va, byte_size);
    const MemGuardTranslation t_l1   = translate(l1_va, byte_size);
    const bool mem1_ok = t_mem1.valid &&
                         (t_mem1.region == MemGuardRegion::Mem1Cached || t_mem1.region == MemGuardRegion::Mem1Uncached);
    const bool l1_ok   = t_l1.valid && (t_l1.region == MemGuardRegion::LockedL1Cache);

    if (!mem1_ok || !l1_ok) {
        record_fault(
            MemGuardFaultKind::OutOfRange,
            MemGuardAccessKind::Dma,
            !mem1_ok ? mem1_va : l1_va,
            byte_size,
            0u,
            "Locked-L1 DMA address span out of MEM1 or Locked-L1 bounds"
        );
        return false;
    }

    ++l1_dma_transfers_;
    l1_dma_bytes_ += static_cast<uint64_t>(byte_size);
    ++translations_ok_;
    return true;
}

bool VjMemArenaMmuGuard::register_stack_guard(
    uint32_t thread_tag,
    uint32_t stack_bottom_va,
    uint32_t stack_top_va,
    uint32_t guard_bytes,
    uint32_t canary_word
) {
    const uint32_t bottom_c = to_cached_va(stack_bottom_va);
    const uint32_t top_c    = to_cached_va(stack_top_va);
    if (thread_tag == 0u || guard_bytes == 0u || bottom_c >= top_c || (top_c - bottom_c) <= guard_bytes) {
        return false;
    }
    if (!translate(bottom_c, top_c - bottom_c).valid) {
        return false;
    }

    unregister_stack_guard(thread_tag);
    MemGuardStackSentinel sg{};
    sg.thread_tag      = thread_tag;
    sg.stack_bottom_va = bottom_c;
    sg.stack_top_va    = top_c;
    sg.guard_bytes     = guard_bytes;
    sg.canary_word     = canary_word;
    sg.active          = true;
    sg.violated        = false;
    stack_guards_.push_back(sg);
    return true;
}

bool VjMemArenaMmuGuard::unregister_stack_guard(uint32_t thread_tag) {
    const size_t before = stack_guards_.size();
    stack_guards_.erase(
        std::remove_if(
            stack_guards_.begin(),
            stack_guards_.end(),
            [thread_tag](const MemGuardStackSentinel& sg) { return sg.thread_tag == thread_tag; }
        ),
        stack_guards_.end()
    );
    return stack_guards_.size() != before;
}

bool VjMemArenaMmuGuard::check_stack_pointer(
    uint32_t thread_tag,
    uint32_t sp_va,
    uint32_t observed_canary_word
) {
    for (auto& sg : stack_guards_) {
        if (sg.thread_tag != thread_tag || !sg.active) {
            continue;
        }
        const uint32_t sp_c     = to_cached_va(sp_va);
        const uint32_t safe_lo  = sg.stack_bottom_va + sg.guard_bytes;
        const bool sp_bad       = (sp_c < safe_lo) || (sp_c > sg.stack_top_va);
        const bool canary_bad   = (observed_canary_word != sg.canary_word);
        if (sp_bad || canary_bad) {
            sg.violated = true;
            record_fault(
                MemGuardFaultKind::StackGuardViolation,
                MemGuardAccessKind::Write,
                sp_va,
                4u,
                thread_tag,
                sp_bad ? "Thread stack pointer entered guard zone or exceeded stack top"
                       : "Thread stack guard canary corruption detected"
            );
            return false;
        }
        return true;
    }
    return false;
}

const MemGuardStackSentinel* VjMemArenaMmuGuard::find_stack_guard(uint32_t thread_tag) const noexcept {
    for (const auto& sg : stack_guards_) {
        if (sg.thread_tag == thread_tag) {
            return &sg;
        }
    }
    return nullptr;
}

MemGuardStats VjMemArenaMmuGuard::stats() const noexcept {
    MemGuardStats st{};
    st.arena_lo            = arena_lo_;
    st.arena_hi            = arena_hi_;
    st.arena_free_bytes    = arena_free_bytes();
    st.locked_l1_enabled   = locked_l1_enabled_;
    st.translations_ok     = translations_ok_;
    st.faults_recorded     = faults_recorded_;
    st.l1_dma_transfers    = l1_dma_transfers_;
    st.l1_dma_bytes        = l1_dma_bytes_;
    st.active_stack_guards = stack_guards_.size();
    return st;
}

void VjMemArenaMmuGuard::record_fault(
    MemGuardFaultKind kind,
    MemGuardAccessKind access,
    uint32_t vaddr,
    uint32_t access_size,
    uint32_t context_tag,
    std::string detail
) {
    ++faults_recorded_;
    MemGuardFaultRecord rec{};
    rec.seq_id      = faults_recorded_;
    rec.fault_kind  = kind;
    rec.access_kind = access;
    rec.vaddr       = vaddr;
    rec.access_size = access_size;
    rec.context_tag = context_tag;
    rec.detail      = std::move(detail);
    fault_log_.push_back(std::move(rec));
}

} // namespace vj::runtime
