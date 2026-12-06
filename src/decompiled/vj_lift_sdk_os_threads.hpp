#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Lifted Dolphin SDK OS Threads Subsystem
// Covers verified GVFJ08 Rev 0 units:
//   OSAlarm.o / OSContext.o / OSMessage.o / OSThread.o / OSMutex.o
// All 0x80xxxxxx entry-point addresses are taken verbatim from
// re_data/vj_sdk_matches.json and re_data/vj_text_symbols.json.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "decompiled/vj_decomp_dispatch_registry.hpp"
#include "runtime/vj_ppc_runtime.hpp"

namespace vj::decompiled {

// Verified GVFJ08 Rev 0 entry-point addresses (verbatim from vj_text_symbols.json)
namespace os_threads_va {

// OSAlarm.o (5 symbols)
inline constexpr uint32_t kOSInitAlarm             = 0x801BDEF0u;
inline constexpr uint32_t kOSCreateAlarm           = 0x801BDF3Cu;
inline constexpr uint32_t kInsertAlarm             = 0x801BDF4Cu;
inline constexpr uint32_t kOSSetAlarm              = 0x801BE19Cu;
inline constexpr uint32_t kOSCancelAlarm           = 0x801BE204u;

// OSContext.o (10 symbols)
inline constexpr uint32_t kOSLoadFPUContext        = 0x801BF0CCu;
inline constexpr uint32_t kOSSaveFPUContext        = 0x801BF1F0u;
inline constexpr uint32_t kOSSetCurrentContext     = 0x801BF328u;
inline constexpr uint32_t kOSGetCurrentContext     = 0x801BF384u;
inline constexpr uint32_t kOSSaveContext           = 0x801BF390u;
inline constexpr uint32_t kOSLoadContext           = 0x801BF410u;
inline constexpr uint32_t kOSGetStackPointer       = 0x801BF4E8u;
inline constexpr uint32_t kOSClearContext          = 0x801BF4F0u;
inline constexpr uint32_t kOSInitContext           = 0x801BF514u;
inline constexpr uint32_t kOSContextInit           = 0x801BF8FCu;

// OSMessage.o (3 symbols)
inline constexpr uint32_t kOSInitMessageQueue      = 0x801C12A0u;
inline constexpr uint32_t kOSSendMessage           = 0x801C1300u;
inline constexpr uint32_t kOSReceiveMessage        = 0x801C13C8u;

// OSThread.o (18 symbols)
inline constexpr uint32_t kOSThreadInit            = 0x801C2AD4u;
inline constexpr uint32_t kOSInitThreadQueue       = 0x801C2C2Cu;
inline constexpr uint32_t kOSGetCurrentThread      = 0x801C2C3Cu;
inline constexpr uint32_t kOSDisableScheduler      = 0x801C2C48u;
inline constexpr uint32_t kOSEnableScheduler       = 0x801C2C88u;
inline constexpr uint32_t kUnsetRun                = 0x801C2CC8u;
inline constexpr uint32_t kOSGetEffectivePriority  = 0x801C2D30u;
inline constexpr uint32_t kSetEffectivePriority    = 0x801C2D6Cu;
inline constexpr uint32_t kSelectThread            = 0x801C2F2Cu;
inline constexpr uint32_t kOSReschedule            = 0x801C3154u;
inline constexpr uint32_t kOSCreateThread          = 0x801C3184u;
inline constexpr uint32_t kOSExitThread            = 0x801C336Cu;
inline constexpr uint32_t kOSCancelThread          = 0x801C3450u;
inline constexpr uint32_t kOSResumeThread          = 0x801C360Cu;
inline constexpr uint32_t kOSSuspendThread         = 0x801C3894u;
inline constexpr uint32_t kOSSleepThread           = 0x801C3A04u;
inline constexpr uint32_t kOSWakeupThread          = 0x801C3AF0u;
inline constexpr uint32_t kOSClearStack            = 0x801C3BF4u;

// OSMutex.o (1 symbol)
inline constexpr uint32_t kOSUnlockAllMutex        = 0x801C4418u;

inline constexpr size_t kTotalVerifiedSymbolCount  = 37u;

} // namespace os_threads_va

// Big-Endian Dolphin OS ABI structure offsets
namespace os_abi {

// OSContext (0x2C8 bytes)
inline constexpr uint32_t kCtxOffGprBase       = 0x000u; // 32 x u32
inline constexpr uint32_t kCtxOffCr            = 0x080u;
inline constexpr uint32_t kCtxOffLr            = 0x084u;
inline constexpr uint32_t kCtxOffCtr           = 0x088u;
inline constexpr uint32_t kCtxOffXer           = 0x08Cu;
inline constexpr uint32_t kCtxOffFprBase       = 0x090u; // 32 x f64
inline constexpr uint32_t kCtxOffFpscrPad      = 0x190u;
inline constexpr uint32_t kCtxOffFpscr         = 0x194u;
inline constexpr uint32_t kCtxOffSrr0          = 0x198u;
inline constexpr uint32_t kCtxOffSrr1          = 0x19Cu;
inline constexpr uint32_t kCtxOffMode          = 0x1A0u; // u16
inline constexpr uint32_t kCtxOffState         = 0x1A2u; // u16
inline constexpr uint32_t kCtxOffGqrBase       = 0x1A4u; // 8 x u32
inline constexpr uint32_t kCtxOffPsfBase       = 0x1C8u; // 32 x f64
inline constexpr uint32_t kCtxTotalSize        = 0x2C8u;

inline constexpr uint16_t kCtxStateFpuSaved    = 0x0001u;
inline constexpr uint16_t kCtxStateExc         = 0x0002u;

// OSThread (embeds OSContext at +0x000)
inline constexpr uint32_t kThrOffState         = 0x2C8u; // u16
inline constexpr uint32_t kThrOffAttr          = 0x2CAu; // u16
inline constexpr uint32_t kThrOffSuspend       = 0x2CCu; // s32
inline constexpr uint32_t kThrOffPriority      = 0x2D0u; // s32
inline constexpr uint32_t kThrOffBasePriority  = 0x2D4u; // s32
inline constexpr uint32_t kThrOffExitVal       = 0x2D8u; // u32
inline constexpr uint32_t kThrOffQueue         = 0x2DCu; // u32
inline constexpr uint32_t kThrOffLinkNext      = 0x2E0u; // u32
inline constexpr uint32_t kThrOffLinkPrev      = 0x2E4u; // u32
inline constexpr uint32_t kThrOffJoinHead      = 0x2E8u; // u32
inline constexpr uint32_t kThrOffJoinTail      = 0x2ECu; // u32
inline constexpr uint32_t kThrOffMutex         = 0x2F0u; // u32
inline constexpr uint32_t kThrOffMutexHead     = 0x2F4u; // u32
inline constexpr uint32_t kThrOffMutexTail     = 0x2F8u; // u32
inline constexpr uint32_t kThrOffActiveNext    = 0x2FCu; // u32
inline constexpr uint32_t kThrOffActivePrev    = 0x300u; // u32
inline constexpr uint32_t kThrOffStackBase     = 0x304u; // u32
inline constexpr uint32_t kThrOffStackEnd      = 0x308u; // u32
inline constexpr uint32_t kThrTotalSize        = 0x318u;

inline constexpr uint16_t kThreadStateReady    = 1u;
inline constexpr uint16_t kThreadStateRunning  = 2u;
inline constexpr uint16_t kThreadStateWaiting  = 4u;
inline constexpr uint16_t kThreadStateMoribund = 8u;
inline constexpr uint32_t kThreadStackMagic    = 0xDEADBABEu;
inline constexpr int32_t  kThreadPriorityMin   = 0;
inline constexpr int32_t  kThreadPriorityMax   = 31;

// OSThreadQueue (8 bytes)
inline constexpr uint32_t kTqOffHead           = 0x00u;
inline constexpr uint32_t kTqOffTail           = 0x04u;

// OSMessageQueue (32 bytes)
inline constexpr uint32_t kMqOffSendHead       = 0x00u;
inline constexpr uint32_t kMqOffSendTail       = 0x04u;
inline constexpr uint32_t kMqOffRecvHead       = 0x08u;
inline constexpr uint32_t kMqOffRecvTail       = 0x0Cu;
inline constexpr uint32_t kMqOffMsgArray       = 0x10u;
inline constexpr uint32_t kMqOffMsgCount       = 0x14u;
inline constexpr uint32_t kMqOffFirstIndex     = 0x18u;
inline constexpr uint32_t kMqOffUsedCount      = 0x1Cu;

inline constexpr uint32_t kMsgNoBlock          = 0u;
inline constexpr uint32_t kMsgBlock            = 1u;

// OSAlarm (40 bytes)
inline constexpr uint32_t kAlarmOffHandler     = 0x00u;
inline constexpr uint32_t kAlarmOffTag         = 0x04u;
inline constexpr uint32_t kAlarmOffFire        = 0x08u; // u64
inline constexpr uint32_t kAlarmOffPrev        = 0x10u;
inline constexpr uint32_t kAlarmOffNext        = 0x14u;
inline constexpr uint32_t kAlarmOffPeriod      = 0x18u; // u64
inline constexpr uint32_t kAlarmOffStart       = 0x20u; // u64
inline constexpr uint32_t kAlarmTotalSize      = 0x28u;

// OSMutex (24 bytes)
inline constexpr uint32_t kMutexOffQueueHead   = 0x00u;
inline constexpr uint32_t kMutexOffQueueTail   = 0x04u;
inline constexpr uint32_t kMutexOffThread      = 0x08u;
inline constexpr uint32_t kMutexOffCount       = 0x0Cu;
inline constexpr uint32_t kMutexOffLinkNext    = 0x10u;
inline constexpr uint32_t kMutexOffLinkPrev    = 0x14u;

} // namespace os_abi

struct OsAlarmTracker {
    uint32_t alarm_va   = 0u;
    uint32_t handler_va = 0u;
    uint64_t fire_tick  = 0ull;
    uint64_t period     = 0ull;
    bool     active     = false;
};

struct OsThreadsLiftContext {
    vj::runtime::PPCContext* ppc = nullptr;
    vj::runtime::Memory*     mem = nullptr;

    uint32_t current_context_va = 0u;
    uint32_t current_thread_va  = 0u;
    uint32_t default_thread_va  = 0u;
    int32_t  scheduler_disable_count = 0;
    uint32_t run_queue_bits     = 0u;
    bool     alarms_initialized = false;
    bool     context_initialized = false;
    bool     threads_initialized = false;

    std::vector<uint32_t> active_threads{};
    std::vector<uint32_t> run_queue[32]{};
    std::unordered_map<uint32_t, OsAlarmTracker> alarms{};

    uint64_t total_dispatches   = 0ull;
    uint64_t reschedule_count   = 0ull;
    uint64_t mutex_unlock_count = 0ull;

    void reset_state() noexcept;
};

struct OsThreadsSymbolSpec {
    uint32_t         ppc_va;
    std::string_view unit_name;
    std::string_view symbol_name;
    LiftedDispatchFn handler;
};

// Direct lifted handlers (callable via DecompDispatchRegistry or unit tests)
int32_t lift_os_init_alarm(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_create_alarm(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_insert_alarm(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_set_alarm(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_cancel_alarm(void* user_ctx, uint32_t arg0, uint32_t arg1);

int32_t lift_os_load_fpu_context(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_save_fpu_context(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_set_current_context(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_get_current_context(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_save_context(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_load_context(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_get_stack_pointer(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_clear_context(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_init_context(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_context_init(void* user_ctx, uint32_t arg0, uint32_t arg1);

int32_t lift_os_init_message_queue(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_send_message(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_receive_message(void* user_ctx, uint32_t arg0, uint32_t arg1);

int32_t lift_os_thread_init(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_init_thread_queue(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_get_current_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_disable_scheduler(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_enable_scheduler(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_unset_run(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_get_effective_priority(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_set_effective_priority(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_select_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_reschedule(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_create_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_exit_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_cancel_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_resume_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_suspend_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_sleep_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_wakeup_thread(void* user_ctx, uint32_t arg0, uint32_t arg1);
int32_t lift_os_clear_stack(void* user_ctx, uint32_t arg0, uint32_t arg1);

int32_t lift_os_unlock_all_mutex(void* user_ctx, uint32_t arg0, uint32_t arg1);

// Returns static table of all 37 verified symbol specs
[[nodiscard]] const OsThreadsSymbolSpec* os_threads_symbol_table(size_t& out_count) noexcept;

// Registers all 37 verified entry points into reg (requires entry points loaded in reg)
[[nodiscard]] size_t register_os_threads_hooks(DecompDispatchRegistry& reg);

// Per-unit hook registration helpers
[[nodiscard]] size_t register_os_alarm_hooks(DecompDispatchRegistry& reg);
[[nodiscard]] size_t register_os_context_hooks(DecompDispatchRegistry& reg);
[[nodiscard]] size_t register_os_message_hooks(DecompDispatchRegistry& reg);
[[nodiscard]] size_t register_os_thread_hooks(DecompDispatchRegistry& reg);
[[nodiscard]] size_t register_os_mutex_hooks(DecompDispatchRegistry& reg);

} // namespace vj::decompiled
