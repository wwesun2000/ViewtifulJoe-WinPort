#include "decompiled/vj_lift_sdk_os_memory_cache.hpp"

#include <algorithm>
#include <array>

namespace vj::decompiled {

namespace {

constexpr uint32_t kCellHeaderBytes = 32u;
constexpr uint32_t kCellOffPrev     = 0u;
constexpr uint32_t kCellOffNext     = 4u;
constexpr uint32_t kCellOffSize     = 8u;

constexpr uint32_t kMsrEeBit        = 0x00008000u;
constexpr uint32_t kHid0IceBit      = 0x00008000u;
constexpr uint32_t kHid0DceBit      = 0x00004000u;
constexpr uint32_t kHid0IcfiBit     = 0x00000800u;
constexpr uint32_t kHid2LceBit      = 0x10000000u;
constexpr uint32_t kL2crL2iBit      = 0x00200000u;

constexpr uint32_t align_up_32(uint32_t v) noexcept {
    return (v + 31u) & ~31u;
}

constexpr uint32_t align_down_32(uint32_t v) noexcept {
    return v & ~31u;
}

inline void finish_return(vj::runtime::PPCContext& ctx) noexcept {
    ctx.pc = ctx.lr & 0xFFFFFFFCu;
}

inline uint64_t count_cache_lines(uint32_t addr, uint32_t nbytes) noexcept {
    if (nbytes == 0u) return 0ull;
    const uint32_t start = align_down_32(addr);
    const uint32_t end = align_up_32(addr + nbytes);
    if (end <= start) return 1ull;
    return static_cast<uint64_t>((end - start) / OsMemoryCacheState::kCacheLineBytes);
}

inline bool is_leap_year(int32_t year) noexcept {
    return ((year % 4) == 0 && (year % 100) != 0) || ((year % 400) == 0);
}

inline int32_t days_in_month(int32_t year, int32_t mon_zero_based) noexcept {
    static constexpr std::array<int32_t, 12> kMonthDays = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };
    if (mon_zero_based < 0 || mon_zero_based >= 12) return 30;
    int32_t d = kMonthDays[static_cast<size_t>(mon_zero_based)];
    if (mon_zero_based == 1 && is_leap_year(year)) d = 29;
    return d;
}

inline void days_since_2000_to_ymd(int32_t total_days, int32_t& out_year, int32_t& out_mon, int32_t& out_mday, int32_t& out_yday) noexcept {
    int32_t year = 2000;
    int32_t rem = total_days;
    if (rem >= 0) {
        while (true) {
            const int32_t ydays = is_leap_year(year) ? 366 : 365;
            if (rem < ydays) break;
            rem -= ydays;
            ++year;
        }
    } else {
        while (rem < 0) {
            --year;
            rem += is_leap_year(year) ? 366 : 365;
        }
    }
    out_yday = rem;
    int32_t mon = 0;
    while (mon < 11) {
        const int32_t md = days_in_month(year, mon);
        if (rem < md) break;
        rem -= md;
        ++mon;
    }
    out_year = year;
    out_mon  = mon;
    out_mday = rem + 1;
}

inline int32_t ymd_to_days_since_2000(int32_t year, int32_t mon_zero_based, int32_t mday) noexcept {
    int32_t days = 0;
    if (year >= 2000) {
        for (int32_t y = 2000; y < year; ++y) {
            days += is_leap_year(y) ? 366 : 365;
        }
    } else {
        for (int32_t y = year; y < 2000; ++y) {
            days -= is_leap_year(y) ? 366 : 365;
        }
    }
    for (int32_t m = 0; m < mon_zero_based && m < 12; ++m) {
        days += days_in_month(year, m);
    }
    days += (mday - 1);
    return days;
}

inline uint32_t dl_extract(vj::runtime::Memory& mem, uint32_t list_va, uint32_t cell_va) {
    const uint32_t prev = mem.read_u32(cell_va + kCellOffPrev);
    const uint32_t next = mem.read_u32(cell_va + kCellOffNext);
    if (next != 0u && mem.is_valid_range(next, kCellHeaderBytes)) {
        mem.write_u32(next + kCellOffPrev, prev);
    }
    if (prev == 0u) {
        return next;
    }
    if (mem.is_valid_range(prev, kCellHeaderBytes)) {
        mem.write_u32(prev + kCellOffNext, next);
    }
    return list_va;
}

inline uint32_t dl_add_front(vj::runtime::Memory& mem, uint32_t list_va, uint32_t cell_va) {
    mem.write_u32(cell_va + kCellOffPrev, 0u);
    mem.write_u32(cell_va + kCellOffNext, list_va);
    if (list_va != 0u && mem.is_valid_range(list_va, kCellHeaderBytes)) {
        mem.write_u32(list_va + kCellOffPrev, cell_va);
    }
    return cell_va;
}

inline uint32_t dl_insert_coalesce(vj::runtime::Memory& mem, uint32_t list_va, uint32_t cell_va) {
    if (cell_va == 0u || !mem.is_valid_range(cell_va, kCellHeaderBytes)) {
        return list_va;
    }
    uint32_t before = 0u;
    uint32_t after  = list_va;
    while (after != 0u && after < cell_va && mem.is_valid_range(after, kCellHeaderBytes)) {
        before = after;
        after  = mem.read_u32(after + kCellOffNext);
    }

    mem.write_u32(cell_va + kCellOffPrev, before);
    mem.write_u32(cell_va + kCellOffNext, after);
    if (after != 0u && mem.is_valid_range(after, kCellHeaderBytes)) {
        mem.write_u32(after + kCellOffPrev, cell_va);
        const uint32_t cell_sz = mem.read_u32(cell_va + kCellOffSize);
        if (cell_va + cell_sz == after) {
            const uint32_t after_sz   = mem.read_u32(after + kCellOffSize);
            const uint32_t after_next = mem.read_u32(after + kCellOffNext);
            mem.write_u32(cell_va + kCellOffSize, cell_sz + after_sz);
            mem.write_u32(cell_va + kCellOffNext, after_next);
            if (after_next != 0u && mem.is_valid_range(after_next, kCellHeaderBytes)) {
                mem.write_u32(after_next + kCellOffPrev, cell_va);
            }
            after = after_next;
        }
    }

    if (before == 0u) {
        return cell_va;
    }
    mem.write_u32(before + kCellOffNext, cell_va);
    const uint32_t before_sz = mem.read_u32(before + kCellOffSize);
    if (before + before_sz == cell_va) {
        const uint32_t cell_sz   = mem.read_u32(cell_va + kCellOffSize);
        const uint32_t cell_next = mem.read_u32(cell_va + kCellOffNext);
        mem.write_u32(before + kCellOffSize, before_sz + cell_sz);
        mem.write_u32(before + kCellOffNext, cell_next);
        if (cell_next != 0u && mem.is_valid_range(cell_next, kCellHeaderBytes)) {
            mem.write_u32(cell_next + kCellOffPrev, before);
        }
    }
    return list_va;
}

inline OsMemoryCacheExecContext* extract_exec(void* user_ctx) noexcept {
    if (!user_ctx) return nullptr;
    auto* exec = static_cast<OsMemoryCacheExecContext*>(user_ctx);
    if (!exec->state || !exec->ctx || !exec->mem) return nullptr;
    return exec;
}

struct VerifiedEntrySpec {
    uint32_t         va;
    const char*      symbol;
    const char*      label;
    LiftedDispatchFn handler;
};

// --- Dispatch trampoline handlers ---

int32_t h_dl_insert(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_dl_insert(*e->state, *e->ctx, *e->mem) : -1;
}
int32_t h_os_alloc_from_heap(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_alloc_from_heap(*e->state, *e->ctx, *e->mem) : -1;
}
int32_t h_os_free_to_heap(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_free_to_heap(*e->state, *e->ctx, *e->mem) : -1;
}
int32_t h_os_init_alloc(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_init_alloc(*e->state, *e->ctx, *e->mem) : -1;
}
int32_t h_os_create_heap(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_create_heap(*e->state, *e->ctx, *e->mem) : -1;
}

int32_t h_os_get_arena_hi(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->arena_hi;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_get_arena_lo(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->ctx->r[3] = e->state->arena_lo;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_set_arena_hi(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->arena_hi = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_set_arena_lo(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->arena_lo = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_memory_on_reset(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->mem_reset_calls;
    e->state->mem_prot_mask = 0u;
    e->ctx->r[3] = 1u; // TRUE
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_memory_real_mode(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->real_mode_calls;
    e->state->last_real_mode_fn = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_init_mem_prot(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->mem_protection_init = true;
    e->state->mem_prot_mask = 0x000000FFu;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_dc_enable(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->dc_enabled = true;
    e->ctx->hid0 |= kHid0DceBit;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_dc_invalidate_range(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->dc_invalidate_lines += count_cache_lines(e->ctx->r[3], e->ctx->r[4]);
    finish_return(*e->ctx);
    return 0;
}
int32_t h_dc_flush_range(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->dc_flush_lines += count_cache_lines(e->ctx->r[3], e->ctx->r[4]);
    ++e->state->dc_sync_count;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_dc_store_range(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->dc_store_lines += count_cache_lines(e->ctx->r[3], e->ctx->r[4]);
    ++e->state->dc_sync_count;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_dc_flush_range_nosync(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->dc_flush_lines += count_cache_lines(e->ctx->r[3], e->ctx->r[4]);
    finish_return(*e->ctx);
    return 0;
}
int32_t h_dc_store_range_nosync(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->dc_store_lines += count_cache_lines(e->ctx->r[3], e->ctx->r[4]);
    finish_return(*e->ctx);
    return 0;
}
int32_t h_ic_invalidate_range(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->ic_invalidate_lines += count_cache_lines(e->ctx->r[3], e->ctx->r[4]);
    finish_return(*e->ctx);
    return 0;
}
int32_t h_ic_flash_invalidate(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->ic_flash_count;
    e->ctx->hid0 |= kHid0IcfiBit;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_ic_enable(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->ic_enabled = true;
    e->ctx->hid0 |= kHid0IceBit;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_lc_enable(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->lc_enabled = true;
    e->ctx->hid2 |= kHid2LceBit;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_lc_disable(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->lc_enabled = false;
    e->ctx->hid2 &= ~kHid2LceBit;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_l2_global_invalidate(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->l2_invalidate_count;
    e->ctx->l2cr &= ~kL2crL2iBit;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_dma_error_handler(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->dma_error_count;
    e->state->last_dma_error_code = e->ctx->r[3];
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_cache_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->cache_initialized = true;
    e->state->dc_enabled = true;
    e->state->ic_enabled = true;
    e->ctx->hid0 |= (kHid0DceBit | kHid0IceBit);
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_enable_interrupts(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t prev = ((e->ctx->msr & kMsrEeBit) != 0u) ? 1u : 0u;
    e->ctx->msr |= kMsrEeBit;
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_restore_interrupts(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t prev = ((e->ctx->msr & kMsrEeBit) != 0u) ? 1u : 0u;
    if (e->ctx->r[3] != 0u) e->ctx->msr |= kMsrEeBit;
    else                    e->ctx->msr &= ~kMsrEeBit;
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_set_irq_handler(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t irq = e->ctx->r[3];
    const uint32_t fn  = e->ctx->r[4];
    uint32_t prev = 0u;
    if (irq < OsMemoryCacheState::kMaxInterruptSlots) {
        prev = e->state->irq_handlers[irq];
        e->state->irq_handlers[irq] = fn;
    }
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_get_irq_handler(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t irq = e->ctx->r[3];
    e->ctx->r[3] = (irq < OsMemoryCacheState::kMaxInterruptSlots)
        ? e->state->irq_handlers[irq]
        : 0u;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_irq_init(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->interrupts_initialized = true;
    e->state->irq_handlers.fill(0u);
    e->state->global_irq_mask  = 0xFFFFFFFFu;
    e->state->current_irq_mask = 0u;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_set_irq_mask(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    e->state->global_irq_mask  = e->ctx->r[3];
    e->state->current_irq_mask = e->ctx->r[4];
    e->ctx->r[3] = e->state->global_irq_mask | e->state->current_irq_mask;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_mask_irqs(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t prev = e->state->global_irq_mask;
    e->state->global_irq_mask |= e->ctx->r[3];
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_unmask_irqs(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const uint32_t prev = e->state->global_irq_mask;
    e->state->global_irq_mask &= ~e->ctx->r[3];
    e->ctx->r[3] = prev;
    finish_return(*e->ctx);
    return 0;
}

int32_t h_os_get_time(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->time_query_count;
    const uint64_t t = e->ctx->tb_ticks;
    e->ctx->r[3] = static_cast<uint32_t>(t >> 32u);
    e->ctx->r[4] = static_cast<uint32_t>(t & 0xFFFFFFFFull);
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_get_tick(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->time_query_count;
    e->ctx->r[3] = static_cast<uint32_t>(e->ctx->tb_ticks & 0xFFFFFFFFull);
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_get_system_time(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    ++e->state->time_query_count;
    const uint64_t t = e->ctx->tb_ticks + e->state->system_time_bias;
    e->ctx->r[3] = static_cast<uint32_t>(t >> 32u);
    e->ctx->r[4] = static_cast<uint32_t>(t & 0xFFFFFFFFull);
    finish_return(*e->ctx);
    return 0;
}
int32_t h_get_dates(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    if (!e) return -1;
    const int32_t days = static_cast<int32_t>(e->ctx->r[3]);
    int32_t year = 0;
    int32_t mon = 0;
    int32_t mday = 0;
    int32_t yday = 0;
    days_since_2000_to_ymd(days, year, mon, mday, yday);
    if (e->ctx->r[4] != 0u) e->mem->write_u32(e->ctx->r[4], static_cast<uint32_t>(year));
    if (e->ctx->r[5] != 0u) e->mem->write_u32(e->ctx->r[5], static_cast<uint32_t>(mon));
    if (e->ctx->r[6] != 0u) e->mem->write_u32(e->ctx->r[6], static_cast<uint32_t>(mday));
    e->ctx->r[3] = static_cast<uint32_t>(yday);
    finish_return(*e->ctx);
    return 0;
}
int32_t h_os_ticks_to_cal(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_ticks_to_calendar_time(*e->state, *e->ctx, *e->mem) : -1;
}
int32_t h_os_cal_to_ticks(void* u, uint32_t, uint32_t) {
    auto* e = extract_exec(u);
    return e ? lift_os_calendar_time_to_ticks(*e->state, *e->ctx, *e->mem) : -1;
}

constexpr std::array<VerifiedEntrySpec, sdk_os_mem_anchors::kTotalVerifiedSymbols> kVerifiedEntries = {{
    // OSAlloc.o
    { sdk_os_mem_anchors::kDLInsert,               "DLInsert",                 "OSAlloc::DLInsert",                 &h_dl_insert },
    { sdk_os_mem_anchors::kOSAllocFromHeap,        "OSAllocFromHeap",          "OSAlloc::OSAllocFromHeap",          &h_os_alloc_from_heap },
    { sdk_os_mem_anchors::kOSFreeToHeap,           "OSFreeToHeap",             "OSAlloc::OSFreeToHeap",             &h_os_free_to_heap },
    { sdk_os_mem_anchors::kOSInitAlloc,            "OSInitAlloc",              "OSAlloc::OSInitAlloc",              &h_os_init_alloc },
    { sdk_os_mem_anchors::kOSCreateHeap,           "OSCreateHeap",             "OSAlloc::OSCreateHeap",             &h_os_create_heap },
    // OSArena.o
    { sdk_os_mem_anchors::kOSGetArenaHi,           "OSGetArenaHi",             "OSArena::OSGetArenaHi",             &h_os_get_arena_hi },
    { sdk_os_mem_anchors::kOSGetArenaLo,           "OSGetArenaLo",             "OSArena::OSGetArenaLo",             &h_os_get_arena_lo },
    { sdk_os_mem_anchors::kOSSetArenaHi,           "OSSetArenaHi",             "OSArena::OSSetArenaHi",             &h_os_set_arena_hi },
    { sdk_os_mem_anchors::kOSSetArenaLo,           "OSSetArenaLo",             "OSArena::OSSetArenaLo",             &h_os_set_arena_lo },
    // OSMemory.o
    { sdk_os_mem_anchors::kOSMemoryOnReset,        "OnReset",                  "OSMemory::OnReset",                 &h_os_memory_on_reset },
    { sdk_os_mem_anchors::kOSMemoryRealMode,       "RealMode",                 "OSMemory::RealMode",                &h_os_memory_real_mode },
    { sdk_os_mem_anchors::kOSInitMemoryProtection, "__OSInitMemoryProtection", "OSMemory::__OSInitMemoryProtection",&h_os_init_mem_prot },
    // OSCache.o
    { sdk_os_mem_anchors::kDCEnable,               "DCEnable",                 "OSCache::DCEnable",                 &h_dc_enable },
    { sdk_os_mem_anchors::kDCInvalidateRange,      "DCInvalidateRange",        "OSCache::DCInvalidateRange",        &h_dc_invalidate_range },
    { sdk_os_mem_anchors::kDCFlushRange,           "DCFlushRange",             "OSCache::DCFlushRange",             &h_dc_flush_range },
    { sdk_os_mem_anchors::kDCStoreRange,           "DCStoreRange",             "OSCache::DCStoreRange",             &h_dc_store_range },
    { sdk_os_mem_anchors::kDCFlushRangeNoSync,     "DCFlushRangeNoSync",       "OSCache::DCFlushRangeNoSync",       &h_dc_flush_range_nosync },
    { sdk_os_mem_anchors::kDCStoreRangeNoSync,     "DCStoreRangeNoSync",       "OSCache::DCStoreRangeNoSync",       &h_dc_store_range_nosync },
    { sdk_os_mem_anchors::kICInvalidateRange,      "ICInvalidateRange",        "OSCache::ICInvalidateRange",        &h_ic_invalidate_range },
    { sdk_os_mem_anchors::kICFlashInvalidate,      "ICFlashInvalidate",        "OSCache::ICFlashInvalidate",        &h_ic_flash_invalidate },
    { sdk_os_mem_anchors::kICEnable,               "ICEnable",                 "OSCache::ICEnable",                 &h_ic_enable },
    { sdk_os_mem_anchors::kPrivateLCEnable,        "__LCEnable",               "OSCache::__LCEnable",               &h_lc_enable },
    { sdk_os_mem_anchors::kLCEnable,               "LCEnable",                 "OSCache::LCEnable",                 &h_lc_enable },
    { sdk_os_mem_anchors::kLCDisable,              "LCDisable",                "OSCache::LCDisable",                &h_lc_disable },
    { sdk_os_mem_anchors::kL2GlobalInvalidate,     "L2GlobalInvalidate",       "OSCache::L2GlobalInvalidate",       &h_l2_global_invalidate },
    { sdk_os_mem_anchors::kDMAErrorHandler,        "DMAErrorHandler",          "OSCache::DMAErrorHandler",          &h_dma_error_handler },
    { sdk_os_mem_anchors::kOSCacheInit,            "__OSCacheInit",            "OSCache::__OSCacheInit",            &h_os_cache_init },
    // OSInterrupt.o
    { sdk_os_mem_anchors::kOSEnableInterrupts,     "OSEnableInterrupts",       "OSInterrupt::OSEnableInterrupts",   &h_os_enable_interrupts },
    { sdk_os_mem_anchors::kOSRestoreInterrupts,    "OSRestoreInterrupts",      "OSInterrupt::OSRestoreInterrupts",  &h_os_restore_interrupts },
    { sdk_os_mem_anchors::kOSSetInterruptHandler,  "__OSSetInterruptHandler",  "OSInterrupt::__OSSetInterruptHandler", &h_os_set_irq_handler },
    { sdk_os_mem_anchors::kOSGetInterruptHandler,  "__OSGetInterruptHandler",  "OSInterrupt::__OSGetInterruptHandler", &h_os_get_irq_handler },
    { sdk_os_mem_anchors::kOSInterruptInit,        "__OSInterruptInit",        "OSInterrupt::__OSInterruptInit",    &h_os_irq_init },
    { sdk_os_mem_anchors::kSetInterruptMask,       "SetInterruptMask",         "OSInterrupt::SetInterruptMask",     &h_set_irq_mask },
    { sdk_os_mem_anchors::kOSMaskInterrupts,       "__OSMaskInterrupts",       "OSInterrupt::__OSMaskInterrupts",   &h_os_mask_irqs },
    { sdk_os_mem_anchors::kOSUnmaskInterrupts,     "__OSUnmaskInterrupts",     "OSInterrupt::__OSUnmaskInterrupts", &h_os_unmask_irqs },
    // OSTime.o
    { sdk_os_mem_anchors::kOSGetTime,              "OSGetTime",                "OSTime::OSGetTime",                 &h_os_get_time },
    { sdk_os_mem_anchors::kOSGetTick,              "OSGetTick",                "OSTime::OSGetTick",                 &h_os_get_tick },
    { sdk_os_mem_anchors::kOSGetSystemTime,        "__OSGetSystemTime",        "OSTime::__OSGetSystemTime",         &h_os_get_system_time },
    { sdk_os_mem_anchors::kGetDates,               "GetDates",                 "OSTime::GetDates",                  &h_get_dates },
    { sdk_os_mem_anchors::kOSTicksToCalendarTime,  "OSTicksToCalendarTime",    "OSTime::OSTicksToCalendarTime",     &h_os_ticks_to_cal },
    { sdk_os_mem_anchors::kOSCalendarTimeToTicks,  "OSCalendarTimeToTicks",    "OSTime::OSCalendarTimeToTicks",     &h_os_cal_to_ticks }
}};

} // namespace

void OsMemoryCacheState::reset() noexcept {
    *this = OsMemoryCacheState{};
}

int32_t lift_os_init_alloc(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t arena_start = align_up_32(ctx.r[3]);
    const uint32_t arena_end   = align_down_32(ctx.r[4]);
    const uint32_t requested   = ctx.r[5];
    const uint32_t clamped_max = (requested > OsMemoryCacheState::kMaxHeaps)
        ? static_cast<uint32_t>(OsMemoryCacheState::kMaxHeaps)
        : requested;
    const uint32_t table_bytes = align_up_32(clamped_max * 12u);

    if (arena_start + table_bytes > arena_end || !mem.is_valid_range(arena_start, table_bytes)) {
        ctx.r[3] = arena_start;
        finish_return(ctx);
        return -1;
    }

    st.alloc_initialized = true;
    st.heap_table_va     = arena_start;
    st.max_heaps         = clamped_max;
    for (size_t i = 0u; i < OsMemoryCacheState::kMaxHeaps; ++i) {
        st.heaps[i] = OsHeapDescriptor{};
    }
    for (uint32_t i = 0u; i < clamped_max; ++i) {
        const uint32_t entry_va = arena_start + i * 12u;
        mem.write_u32(entry_va + 0u, 0xFFFFFFFFu); // size = -1
        mem.write_u32(entry_va + 4u, 0u);          // free_list = NULL
        mem.write_u32(entry_va + 8u, 0u);          // alloc_list = NULL
    }

    ctx.r[3] = arena_start + table_bytes;
    finish_return(ctx);
    return 0;
}

int32_t lift_os_create_heap(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t start = align_up_32(ctx.r[3]);
    const uint32_t end   = align_down_32(ctx.r[4]);
    if (!st.alloc_initialized || end <= start || (end - start) < kCellHeaderBytes ||
        !mem.is_valid_range(start, end - start)) {
        ctx.r[3] = 0xFFFFFFFFu;
        finish_return(ctx);
        return -1;
    }

    for (uint32_t i = 0u; i < st.max_heaps; ++i) {
        auto& h = st.heaps[i];
        if (h.size_bytes < 0) {
            const uint32_t total = end - start;
            h.size_bytes    = static_cast<int32_t>(total);
            h.free_list_va  = start;
            h.alloc_list_va = 0u;
            h.start_va      = start;
            h.end_va        = end;
            h.active_allocs = 0u;

            mem.write_u32(start + kCellOffPrev, 0u);
            mem.write_u32(start + kCellOffNext, 0u);
            mem.write_u32(start + kCellOffSize, total);

            const uint32_t desc_va = st.heap_table_va + i * 12u;
            mem.write_u32(desc_va + 0u, total);
            mem.write_u32(desc_va + 4u, start);
            mem.write_u32(desc_va + 8u, 0u);

            ctx.r[3] = i;
            finish_return(ctx);
            return 0;
        }
    }

    ctx.r[3] = 0xFFFFFFFFu;
    finish_return(ctx);
    return -1;
}

int32_t lift_os_dl_insert(OsMemoryCacheState&, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t head = dl_insert_coalesce(mem, ctx.r[3], ctx.r[4]);
    ctx.r[3] = head;
    finish_return(ctx);
    return 0;
}

int32_t lift_os_alloc_from_heap(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const int32_t heap_id = static_cast<int32_t>(ctx.r[3]);
    const uint32_t req    = ctx.r[4];
    if (!st.alloc_initialized || heap_id < 0 || static_cast<uint32_t>(heap_id) >= st.max_heaps || req == 0u) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return -1;
    }

    auto& h = st.heaps[static_cast<size_t>(heap_id)];
    if (h.size_bytes < 0) {
        ctx.r[3] = 0u;
        finish_return(ctx);
        return -1;
    }

    const uint32_t need = align_up_32(req) + kCellHeaderBytes;
    uint32_t cell = h.free_list_va;
    while (cell != 0u && mem.is_valid_range(cell, kCellHeaderBytes)) {
        const uint32_t cell_sz = mem.read_u32(cell + kCellOffSize);
        if (cell_sz >= need) {
            const uint32_t rem = cell_sz - need;
            if (rem < kCellHeaderBytes * 2u) {
                h.free_list_va = dl_extract(mem, h.free_list_va, cell);
            } else {
                const uint32_t split_va = cell + need;
                const uint32_t prev = mem.read_u32(cell + kCellOffPrev);
                const uint32_t next = mem.read_u32(cell + kCellOffNext);
                mem.write_u32(split_va + kCellOffPrev, prev);
                mem.write_u32(split_va + kCellOffNext, next);
                mem.write_u32(split_va + kCellOffSize, rem);
                if (next != 0u && mem.is_valid_range(next, kCellHeaderBytes)) {
                    mem.write_u32(next + kCellOffPrev, split_va);
                }
                if (prev != 0u && mem.is_valid_range(prev, kCellHeaderBytes)) {
                    mem.write_u32(prev + kCellOffNext, split_va);
                } else {
                    h.free_list_va = split_va;
                }
                mem.write_u32(cell + kCellOffSize, need);
            }

            h.alloc_list_va = dl_add_front(mem, h.alloc_list_va, cell);
            ++h.active_allocs;

            const uint32_t desc_va = st.heap_table_va + static_cast<uint32_t>(heap_id) * 12u;
            mem.write_u32(desc_va + 4u, h.free_list_va);
            mem.write_u32(desc_va + 8u, h.alloc_list_va);

            ctx.r[3] = cell + kCellHeaderBytes;
            finish_return(ctx);
            return 0;
        }
        cell = mem.read_u32(cell + kCellOffNext);
    }

    ctx.r[3] = 0u;
    finish_return(ctx);
    return -1;
}

int32_t lift_os_free_to_heap(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const int32_t heap_id = static_cast<int32_t>(ctx.r[3]);
    const uint32_t ptr    = ctx.r[4];
    if (!st.alloc_initialized || heap_id < 0 || static_cast<uint32_t>(heap_id) >= st.max_heaps || ptr < kCellHeaderBytes) {
        finish_return(ctx);
        return -1;
    }

    auto& h = st.heaps[static_cast<size_t>(heap_id)];
    const uint32_t cell = ptr - kCellHeaderBytes;
    if (h.size_bytes < 0 || cell < h.start_va || cell >= h.end_va || !mem.is_valid_range(cell, kCellHeaderBytes)) {
        finish_return(ctx);
        return -1;
    }

    h.alloc_list_va = dl_extract(mem, h.alloc_list_va, cell);
    h.free_list_va  = dl_insert_coalesce(mem, h.free_list_va, cell);
    if (h.active_allocs > 0u) --h.active_allocs;

    const uint32_t desc_va = st.heap_table_va + static_cast<uint32_t>(heap_id) * 12u;
    mem.write_u32(desc_va + 4u, h.free_list_va);
    mem.write_u32(desc_va + 8u, h.alloc_list_va);

    finish_return(ctx);
    return 0;
}

int32_t lift_os_ticks_to_calendar_time(OsMemoryCacheState&, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint64_t ticks = (static_cast<uint64_t>(ctx.r[3]) << 32u) | static_cast<uint64_t>(ctx.r[4]);
    const uint32_t td_va = ctx.r[5];
    if (td_va == 0u || !mem.is_valid_range(td_va, 40u)) {
        finish_return(ctx);
        return -1;
    }

    const uint64_t total_secs = ticks / OsMemoryCacheState::kTimerClockHz;
    const uint64_t rem_ticks  = ticks % OsMemoryCacheState::kTimerClockHz;
    const uint64_t total_usec = (rem_ticks * 1000000ull) / OsMemoryCacheState::kTimerClockHz;
    const int32_t  msec       = static_cast<int32_t>(total_usec / 1000ull);
    const int32_t  usec       = static_cast<int32_t>(total_usec % 1000ull);

    const int32_t  sec        = static_cast<int32_t>(total_secs % 60ull);
    const uint64_t total_mins = total_secs / 60ull;
    const int32_t  minute_val = static_cast<int32_t>(total_mins % 60ull);
    const uint64_t total_hrs  = total_mins / 60ull;
    const int32_t  hour       = static_cast<int32_t>(total_hrs % 24ull);
    const int32_t  days       = static_cast<int32_t>(total_hrs / 24ull);

    int32_t year = 2000;
    int32_t mon  = 0;
    int32_t mday = 1;
    int32_t yday = 0;
    days_since_2000_to_ymd(days, year, mon, mday, yday);
    // 2000-01-01 was Saturday (wday = 6, where 0=Sun..6=Sat)
    const int32_t wday = (days + 6) % 7;

    mem.write_u32(td_va +  0u, static_cast<uint32_t>(sec));
    mem.write_u32(td_va +  4u, static_cast<uint32_t>(minute_val));
    mem.write_u32(td_va +  8u, static_cast<uint32_t>(hour));
    mem.write_u32(td_va + 12u, static_cast<uint32_t>(mday));
    mem.write_u32(td_va + 16u, static_cast<uint32_t>(mon));
    mem.write_u32(td_va + 20u, static_cast<uint32_t>(year));
    mem.write_u32(td_va + 24u, static_cast<uint32_t>(wday));
    mem.write_u32(td_va + 28u, static_cast<uint32_t>(yday));
    mem.write_u32(td_va + 32u, static_cast<uint32_t>(msec));
    mem.write_u32(td_va + 36u, static_cast<uint32_t>(usec));

    finish_return(ctx);
    return 0;
}

int32_t lift_os_calendar_time_to_ticks(OsMemoryCacheState&, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem) {
    const uint32_t td_va = ctx.r[3];
    if (td_va == 0u || !mem.is_valid_range(td_va, 40u)) {
        ctx.r[3] = 0u;
        ctx.r[4] = 0u;
        finish_return(ctx);
        return -1;
    }

    const int32_t sec        = mem.read_s32(td_va +  0u);
    const int32_t minute_val = mem.read_s32(td_va +  4u);
    const int32_t hour       = mem.read_s32(td_va +  8u);
    const int32_t mday       = mem.read_s32(td_va + 12u);
    const int32_t mon        = mem.read_s32(td_va + 16u);
    const int32_t year       = mem.read_s32(td_va + 20u);
    const int32_t msec       = mem.read_s32(td_va + 32u);
    const int32_t usec       = mem.read_s32(td_va + 36u);

    const int64_t days = static_cast<int64_t>(ymd_to_days_since_2000(year, mon, mday));
    const int64_t total_secs = ((days * 24ll + hour) * 60ll + minute_val) * 60ll + sec;
    const int64_t sub_usec   = static_cast<int64_t>(msec) * 1000ll + static_cast<int64_t>(usec);
    const uint64_t ticks     = (total_secs >= 0)
        ? (static_cast<uint64_t>(total_secs) * OsMemoryCacheState::kTimerClockHz +
           (static_cast<uint64_t>(sub_usec >= 0 ? sub_usec : 0ll) * OsMemoryCacheState::kTimerClockHz) / 1000000ull)
        : 0ull;

    ctx.r[3] = static_cast<uint32_t>(ticks >> 32u);
    ctx.r[4] = static_cast<uint32_t>(ticks & 0xFFFFFFFFull);
    finish_return(ctx);
    return 0;
}

size_t register_os_memory_cache_known_entries(DecompDispatchRegistry& reg) {
    size_t count = 0u;
    for (const auto& spec : kVerifiedEntries) {
        if (reg.register_known_entry_point(spec.va, spec.symbol)) {
            ++count;
        }
    }
    return count;
}

size_t register_os_memory_cache_hooks(DecompDispatchRegistry& reg, bool allow_override) {
    size_t count = 0u;
    for (const auto& spec : kVerifiedEntries) {
        if (reg.register_handler(spec.va, spec.label, spec.handler, allow_override) ==
            DispatchRegisterStatus::Ok) {
            ++count;
        }
    }
    return count;
}

} // namespace vj::decompiled
