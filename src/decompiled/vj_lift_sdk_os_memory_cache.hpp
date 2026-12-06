#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK:
//   OSAlloc.o / OSArena.o / OSMemory.o / OSCache.o / OSInterrupt.o / OSTime.o
// Every 0x80xxxxxx entry-point address is verified verbatim against
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json (GVFJ08 Rev 0).
// Standalone C++20, zero fabricated addresses, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

namespace sdk_os_mem_anchors {

// OSAlloc.o (5 verified symbols)
inline constexpr uint32_t kDLInsert                = 0x801BE5A0u;
inline constexpr uint32_t kOSAllocFromHeap         = 0x801BE64Cu;
inline constexpr uint32_t kOSFreeToHeap            = 0x801BE748u;
inline constexpr uint32_t kOSInitAlloc             = 0x801BE7D4u;
inline constexpr uint32_t kOSCreateHeap            = 0x801BE844u;

// OSArena.o (4 verified symbols)
inline constexpr uint32_t kOSGetArenaHi            = 0x801BE8B0u;
inline constexpr uint32_t kOSGetArenaLo            = 0x801BE8B8u;
inline constexpr uint32_t kOSSetArenaHi            = 0x801BE8C0u;
inline constexpr uint32_t kOSSetArenaLo            = 0x801BE8C8u;

// OSMemory.o (3 verified symbols)
inline constexpr uint32_t kOSMemoryOnReset         = 0x801C14A4u;
inline constexpr uint32_t kOSMemoryRealMode        = 0x801C164Cu;
inline constexpr uint32_t kOSInitMemoryProtection  = 0x801C1664u;

// OSCache.o (15 verified symbols)
inline constexpr uint32_t kDCEnable                = 0x801BEB64u;
inline constexpr uint32_t kDCInvalidateRange       = 0x801BEB78u;
inline constexpr uint32_t kDCFlushRange            = 0x801BEBA4u;
inline constexpr uint32_t kDCStoreRange            = 0x801BEBD4u;
inline constexpr uint32_t kDCFlushRangeNoSync      = 0x801BEC04u;
inline constexpr uint32_t kDCStoreRangeNoSync      = 0x801BEC30u;
inline constexpr uint32_t kICInvalidateRange       = 0x801BEC5Cu;
inline constexpr uint32_t kICFlashInvalidate       = 0x801BEC90u;
inline constexpr uint32_t kICEnable                = 0x801BECA0u;
inline constexpr uint32_t kPrivateLCEnable         = 0x801BECB4u;
inline constexpr uint32_t kLCEnable                = 0x801BED80u;
inline constexpr uint32_t kLCDisable               = 0x801BEDB8u;
inline constexpr uint32_t kL2GlobalInvalidate      = 0x801BEDE0u;
inline constexpr uint32_t kDMAErrorHandler         = 0x801BEE78u;
inline constexpr uint32_t kOSCacheInit             = 0x801BEFD8u;

// OSInterrupt.o (8 verified symbols)
inline constexpr uint32_t kOSEnableInterrupts      = 0x801C0A30u;
inline constexpr uint32_t kOSRestoreInterrupts     = 0x801C0A44u;
inline constexpr uint32_t kOSSetInterruptHandler   = 0x801C0A68u;
inline constexpr uint32_t kOSGetInterruptHandler   = 0x801C0A84u;
inline constexpr uint32_t kOSInterruptInit         = 0x801C0A98u;
inline constexpr uint32_t kSetInterruptMask        = 0x801C0B0Cu;
inline constexpr uint32_t kOSMaskInterrupts        = 0x801C0DE4u;
inline constexpr uint32_t kOSUnmaskInterrupts      = 0x801C0E6Cu;

// OSTime.o (6 verified symbols)
inline constexpr uint32_t kOSGetTime               = 0x801C3CA0u;
inline constexpr uint32_t kOSGetTick               = 0x801C3CB8u;
inline constexpr uint32_t kOSGetSystemTime         = 0x801C3CC0u;
inline constexpr uint32_t kGetDates                = 0x801C3D24u;
inline constexpr uint32_t kOSTicksToCalendarTime   = 0x801C3EC0u;
inline constexpr uint32_t kOSCalendarTimeToTicks   = 0x801C40C4u;

inline constexpr size_t kTotalVerifiedSymbols      = 41u;

} // namespace sdk_os_mem_anchors

struct OsHeapDescriptor {
    int32_t  size_bytes      = -1; // -1 means unused heap slot
    uint32_t free_list_va    = 0u;
    uint32_t alloc_list_va   = 0u;
    uint32_t start_va        = 0u;
    uint32_t end_va          = 0u;
    uint32_t active_allocs   = 0u;
};

struct OsMemoryCacheState {
    static constexpr size_t   kMaxHeaps            = 32u;
    static constexpr size_t   kMaxInterruptSlots   = 32u;
    static constexpr uint32_t kCacheLineBytes      = 32u;
    static constexpr uint64_t kBusClockHz          = 162000000ull;
    static constexpr uint64_t kTimerClockHz        = kBusClockHz / 4ull; // 40.5 MHz

    // OSArena state
    uint32_t arena_lo = vj::runtime::kGcRamBase + 0x00400000u;
    uint32_t arena_hi = vj::runtime::kGcRamBase + 0x017C0000u;

    // OSAlloc state
    bool     alloc_initialized   = false;
    uint32_t heap_table_va       = 0u;
    uint32_t max_heaps           = 0u;
    std::array<OsHeapDescriptor, kMaxHeaps> heaps{};

    // OSMemory state
    bool     mem_protection_init = false;
    uint32_t mem_prot_mask       = 0u;
    uint32_t real_mode_calls     = 0u;
    uint32_t last_real_mode_fn   = 0u;
    uint32_t mem_reset_calls     = 0u;

    // OSCache state
    bool     cache_initialized   = false;
    bool     dc_enabled          = false;
    bool     ic_enabled          = false;
    bool     lc_enabled          = false;
    uint64_t dc_invalidate_lines = 0ull;
    uint64_t dc_flush_lines      = 0ull;
    uint64_t dc_store_lines      = 0ull;
    uint64_t dc_sync_count       = 0ull;
    uint64_t ic_invalidate_lines = 0ull;
    uint32_t ic_flash_count      = 0u;
    uint32_t l2_invalidate_count = 0u;
    uint32_t dma_error_count     = 0u;
    uint32_t last_dma_error_code = 0u;

    // OSInterrupt state
    bool     interrupts_initialized = false;
    uint32_t global_irq_mask        = 0xFFFFFFFFu;
    uint32_t current_irq_mask       = 0u;
    std::array<uint32_t, kMaxInterruptSlots> irq_handlers{};

    // OSTime state
    uint64_t system_time_bias       = 0ull;
    uint64_t time_query_count       = 0ull;

    void reset() noexcept;
};

struct OsMemoryCacheExecContext {
    OsMemoryCacheState*      state = nullptr;
    vj::runtime::PPCContext* ctx   = nullptr;
    vj::runtime::Memory*     mem   = nullptr;
};

// Registers all 41 verified entry points as known symbols in DecompDispatchRegistry.
[[nodiscard]] size_t register_os_memory_cache_known_entries(DecompDispatchRegistry& reg);

// Registers all 41 lifted SDK handlers (enforcing Zero Non-Entry Hook Rule via reg).
[[nodiscard]] size_t register_os_memory_cache_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override = false);

// Direct C++ entry points for unit/subsystem invocation
int32_t lift_os_init_alloc(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_create_heap(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_dl_insert(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_alloc_from_heap(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_free_to_heap(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_ticks_to_calendar_time(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);
int32_t lift_os_calendar_time_to_ticks(OsMemoryCacheState& st, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem);

} // namespace vj::decompiled
