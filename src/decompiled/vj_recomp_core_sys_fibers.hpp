#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Wave 7 DOL .text PPC Recompilation Block 1:
// Core OS, Scheduler, Fibers, ARAM/Arena & Boot Main-Loop
// Registers 24 verified GVFJ08 Rev 0 entry points present verbatim in
// re_data/vj_text_symbols.json, re_data/vj_sdk_matches.json, and
// re_data/re_anchors_phase4_gameplay.json inside [0x80003100, 0x801F6760).
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero Win32 headers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "decompiled/vj_decomp_abi_types.hpp"
#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

// All 24 verified GVFJ08 Rev 0 entry-point addresses from vj_text_symbols.json
namespace recomp_core_addrs {

inline constexpr uint32_t kTextStart                = 0x80003100u;
inline constexpr uint32_t kTextEnd                  = 0x801F6760u;

// Dolphin SDK OS / Arena / Thread / Time / DVD / VI / ARAM verified entries
inline constexpr uint32_t kOSInit                   = 0x801BD6B8u;
inline constexpr uint32_t kOSInitAlloc              = 0x801BE7D4u;
inline constexpr uint32_t kOSGetArenaHi             = 0x801BE8B0u;
inline constexpr uint32_t kOSGetArenaLo             = 0x801BE8B8u;
inline constexpr uint32_t kOSSetArenaHi             = 0x801BE8C0u;
inline constexpr uint32_t kOSSetArenaLo             = 0x801BE8C8u;
inline constexpr uint32_t kOSCreateThread           = 0x801C3184u;
inline constexpr uint32_t kOSResumeThread           = 0x801C360Cu;
inline constexpr uint32_t kOSSuspendThread          = 0x801C3894u;
inline constexpr uint32_t kOSGetTime                = 0x801C3CA0u;
inline constexpr uint32_t kOSGetTick                = 0x801C3CB8u;
inline constexpr uint32_t kDVDInit                  = 0x801C9650u;
inline constexpr uint32_t kDVDGetCommandBlockStatus = 0x801CB688u;
inline constexpr uint32_t kVIInit                   = 0x801CD83Cu;
inline constexpr uint32_t kVIWaitForRetrace         = 0x801CDCECu;
inline constexpr uint32_t kARStartDMA               = 0x801D148Cu;
inline constexpr uint32_t kARInit                   = 0x801D157Cu;
inline constexpr uint32_t kARQInit                  = 0x801D3084u;

// GVFJ08 Core Main-Loop, Fiber Scheduler & Soft-Reset verified entries
inline constexpr uint32_t kMainLoopEntry            = 0x800E1D58u;
inline constexpr uint32_t kOsViMemInit              = 0x800E1E0Cu;
inline constexpr uint32_t kRegisterRootFiber        = 0x800E39B4u;
inline constexpr uint32_t kFiberSchedulerTick       = 0x800E389Cu;
inline constexpr uint32_t kDiscAndResetGate         = 0x800E529Cu;
inline constexpr uint32_t kSoftResetCleanup         = 0x800E2414u;

} // namespace recomp_core_addrs

struct RecompCoreSymbolDesc {
    uint32_t    ppc_va;
    const char* symbol_name;
    const char* handler_label;
};

struct RecompCoreRegistrationSummary {
    bool   manifest_loaded     = false;
    size_t symbols_loaded      = 0u;
    size_t handlers_registered = 0u;
    size_t handlers_failed     = 0u;
    uint32_t rejected_non_entry  = 0u;
    uint32_t rejected_out_of_text = 0u;
};

struct RecompThreadRecord {
    uint32_t thread_va   = 0u;
    uint32_t entry_va    = 0u;
    uint32_t stack_va    = 0u;
    int32_t  priority    = 16;
    bool     active      = false;
    bool     suspended   = true;
    uint32_t resume_count = 0u;
};

struct RecompFiberRecord {
    uint32_t fiber_id   = 0u;
    uint32_t entry_va   = 0u;
    uint32_t tick_count = 0u;
    bool     active     = false;
};

struct RecompCoreSysFibersContext {
    vj::runtime::Memory*     mem = nullptr;
    vj::runtime::PPCContext* cpu = nullptr;

    uint32_t arena_lo            = 0x80340000u;
    uint32_t arena_hi            = 0x817C0000u;
    uint32_t aram_stack_top      = 0x00004000u;
    uint32_t g_sys_default_addr  = 0x80340000u;
    uint64_t ticks_per_retrace   = 675000ull;

    bool     os_initialized      = false;
    bool     alloc_initialized   = false;
    bool     dvd_initialized     = false;
    bool     vi_initialized      = false;
    bool     ar_initialized      = false;
    bool     arq_initialized     = false;
    bool     soft_reset_pending  = false;

    uint32_t vi_retrace_count    = 0u;
    uint32_t main_loop_ticks     = 0u;
    uint32_t aram_dma_transfers  = 0u;
    uint32_t aram_dma_bytes      = 0u;
    uint32_t soft_reset_count    = 0u;
    int32_t  dvd_cmd_status      = 0; // 0 = DVD_STATE_END (ready)

    std::vector<RecompThreadRecord> threads{};
    std::vector<RecompFiberRecord>  fibers{};

    void reset_runtime_state() noexcept;
};

// Direct lifted C++20 entry-point handlers (LiftedDispatchFn ABI)
int32_t recomp_os_init(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_init_alloc(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_get_arena_hi(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_get_arena_lo(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_set_arena_hi(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_set_arena_lo(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_create_thread(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_resume_thread(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_suspend_thread(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_get_time(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_get_tick(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_dvd_init(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_dvd_get_cmd_status(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_vi_init(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_vi_wait_for_retrace(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_ar_init(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_ar_start_dma(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_arq_init(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_main_loop_entry(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_os_vi_mem_init(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_register_root_fiber(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_fiber_scheduler_tick(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_disc_and_reset_gate(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;
int32_t recomp_soft_reset_cleanup(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept;

[[nodiscard]] const RecompCoreSymbolDesc* recomp_core_sys_fibers_table(size_t& out_count) noexcept;

// Loads symbols from `symbols_json_path` (with fallback to verified table if path is empty)
// and registers all 24 verified handlers in `reg`.
[[nodiscard]] RecompCoreRegistrationSummary register_recomp_core_sys_fibers(
    DecompDispatchRegistry& reg,
    const std::filesystem::path& symbols_json_path
);

} // namespace vj::decompiled
