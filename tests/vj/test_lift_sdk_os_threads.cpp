#include "decompiled/vj_lift_sdk_os_threads.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    // 1. Verify symbol table and strict entry-point dispatch registration
    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    size_t sym_count = 0u;
    const auto* table = os_threads_symbol_table(sym_count);
    CHECK(table != nullptr);
    CHECK(sym_count == os_threads_va::kTotalVerifiedSymbolCount);
    CHECK(sym_count == 37u);

    // Non-entry hook must be rejected before known entry points are loaded
    CHECK(reg.register_handler(os_threads_va::kOSInitAlarm, "OSInitAlarm", &lift_os_init_alarm)
          == DispatchRegisterStatus::NonEntryHookRejected);

    // Load all 37 verified entry points
    for (size_t i = 0u; i < sym_count; ++i) {
        CHECK(reg.register_known_entry_point(table[i].ppc_va, table[i].symbol_name));
    }
    // Non-entry offset (+4 inside OSInitAlarm) must still be rejected
    CHECK(reg.register_handler(os_threads_va::kOSInitAlarm + 4u, "BadOffset", &lift_os_init_alarm)
          == DispatchRegisterStatus::NonEntryHookRejected);
    // Unaligned address must be rejected
    CHECK(reg.register_handler(os_threads_va::kOSInitAlarm + 1u, "Unaligned", &lift_os_init_alarm)
          == DispatchRegisterStatus::UnalignedAddress);

    // Register all 37 verified hooks
    CHECK(register_os_threads_hooks(reg) == 37u);
    const auto report = reg.audit_report();
    CHECK(report.registered_handler_count == 37u);
    CHECK(report.rejected_non_entry >= 2u);
    CHECK(report.rejected_unaligned >= 1u);

    // Prepare PPC + Big-Endian MEM1 runtime state
    Memory mem;
    PPCContext ppc;
    ppc.reset(0x80003100u, 0x817FF000u, 0x80340440u, 0x80350440u);
    ppc.tb_ticks = 100000ull;

    OsThreadsLiftContext lift_ctx{};
    lift_ctx.ppc = &ppc;
    lift_ctx.mem = &mem;
    int32_t rc = 0;

    // 2. Test OSAlarm.o lifecycle (OSInitAlarm -> OSCreateAlarm -> OSSetAlarm -> OSCancelAlarm)
    constexpr uint32_t kAlarmVa   = 0x80400100u;
    constexpr uint32_t kHandlerVa = 0x80012340u;
    CHECK(reg.dispatch(os_threads_va::kOSInitAlarm, &lift_ctx, 0u, 0u, rc));
    CHECK(lift_ctx.alarms_initialized);

    CHECK(reg.dispatch(os_threads_va::kOSCreateAlarm, &lift_ctx, kAlarmVa, 0u, rc));
    CHECK(rc == 0);
    CHECK(mem.read_u32(kAlarmVa + os_abi::kAlarmOffHandler) == 0u);

    ppc.r[3] = kAlarmVa;
    ppc.r[5] = 0u;
    ppc.r[6] = 5000u;
    ppc.r[7] = kHandlerVa;
    CHECK(reg.dispatch(os_threads_va::kOSSetAlarm, &lift_ctx, 0u, 0u, rc));
    CHECK(mem.read_u32(kAlarmVa + os_abi::kAlarmOffHandler) == kHandlerVa);
    CHECK(mem.read_u64(kAlarmVa + os_abi::kAlarmOffFire) == 105000ull);
    CHECK(lift_ctx.alarms[kAlarmVa].active);

    ppc.r[3] = kAlarmVa;
    ppc.r[4] = 0u;
    ppc.r[5] = 200000u;
    ppc.r[6] = kHandlerVa;
    CHECK(reg.dispatch(os_threads_va::kInsertAlarm, &lift_ctx, 0u, 0u, rc));
    CHECK(mem.read_u64(kAlarmVa + os_abi::kAlarmOffFire) == 200000ull);

    CHECK(reg.dispatch(os_threads_va::kOSCancelAlarm, &lift_ctx, kAlarmVa, 0u, rc));
    CHECK(mem.read_u32(kAlarmVa + os_abi::kAlarmOffHandler) == 0u);
    CHECK(!lift_ctx.alarms[kAlarmVa].active);

    // 3. Test OSContext.o lifecycle (Init, Set/GetCurrent, Save/Load, FPU Save/Load, Clear, GetSP)
    constexpr uint32_t kCtxVa = 0x80401000u;
    CHECK(reg.dispatch(os_threads_va::kOSContextInit, &lift_ctx, 0u, 0u, rc));
    CHECK(lift_ctx.context_initialized);

    ppc.r[5] = 0x80500000u;
    CHECK(reg.dispatch(os_threads_va::kOSInitContext, &lift_ctx, kCtxVa, 0x80005000u, rc));
    CHECK(mem.read_u32(kCtxVa + os_abi::kCtxOffSrr0) == 0x80005000u);
    CHECK(mem.read_u32(kCtxVa + os_abi::kCtxOffGprBase + 4u) == 0x80500000u);

    CHECK(reg.dispatch(os_threads_va::kOSSetCurrentContext, &lift_ctx, kCtxVa, 0u, rc));
    CHECK(reg.dispatch(os_threads_va::kOSGetCurrentContext, &lift_ctx, 0u, 0u, rc));
    CHECK(ppc.r[3] == kCtxVa);

    ppc.r[1] = 0x80501230u;
    CHECK(reg.dispatch(os_threads_va::kOSGetStackPointer, &lift_ctx, 0u, 0u, rc));
    CHECK(ppc.r[3] == 0x80501230u);

    ppc.r[14] = 0xCAFEBABEu;
    ppc.lr = 0x80006788u;
    ppc.f[3] = 3.25;
    ppc.ps1[3] = -1.5f;
    ppc.fpscr = 0x80000004u;
    CHECK(reg.dispatch(os_threads_va::kOSSaveContext, &lift_ctx, kCtxVa, 0u, rc));
    CHECK(ppc.r[3] == 0u);
    CHECK(reg.dispatch(os_threads_va::kOSSaveFPUContext, &lift_ctx, kCtxVa, 0u, rc));
    CHECK((mem.read_u16(kCtxVa + os_abi::kCtxOffState) & os_abi::kCtxStateFpuSaved) != 0u);

    ppc.r[14] = 0u;
    ppc.f[3] = 0.0;
    ppc.ps1[3] = 0.0f;
    ppc.fpscr = 0u;
    CHECK(reg.dispatch(os_threads_va::kOSLoadContext, &lift_ctx, kCtxVa, 0u, rc));
    CHECK(ppc.r[3] == 1u);
    CHECK(ppc.r[14] == 0xCAFEBABEu);
    CHECK(std::fabs(ppc.f[3] - 3.25) < 1e-6);
    CHECK(std::fabs(ppc.ps1[3] - (-1.5f)) < 1e-6f);
    CHECK(ppc.fpscr == 0x80000004u);

    CHECK(reg.dispatch(os_threads_va::kOSClearContext, &lift_ctx, kCtxVa, 0u, rc));
    CHECK(mem.read_u16(kCtxVa + os_abi::kCtxOffState) == 0u);

    // 4. Test OSMessage.o FIFO ring buffer (Init, Send, Full rejection, Receive, Empty rejection)
    constexpr uint32_t kMqVa     = 0x80402000u;
    constexpr uint32_t kMqArrVa  = 0x80402100u;
    constexpr uint32_t kMsgOutVa = 0x80402200u;
    ppc.r[5] = 2u; // capacity = 2
    CHECK(reg.dispatch(os_threads_va::kOSInitMessageQueue, &lift_ctx, kMqVa, kMqArrVa, rc));
    CHECK(mem.read_s32(kMqVa + os_abi::kMqOffMsgCount) == 2);

    ppc.r[5] = os_abi::kMsgNoBlock;
    CHECK(reg.dispatch(os_threads_va::kOSSendMessage, &lift_ctx, kMqVa, 0x11112222u, rc));
    CHECK(rc == 1);
    CHECK(reg.dispatch(os_threads_va::kOSSendMessage, &lift_ctx, kMqVa, 0x33334444u, rc));
    CHECK(rc == 1);
    // Queue full -> returns 0
    CHECK(reg.dispatch(os_threads_va::kOSSendMessage, &lift_ctx, kMqVa, 0x55556666u, rc));
    CHECK(rc == 0);

    CHECK(reg.dispatch(os_threads_va::kOSReceiveMessage, &lift_ctx, kMqVa, kMsgOutVa, rc));
    CHECK(rc == 1);
    CHECK(mem.read_u32(kMsgOutVa) == 0x11112222u);
    CHECK(reg.dispatch(os_threads_va::kOSReceiveMessage, &lift_ctx, kMqVa, kMsgOutVa, rc));
    CHECK(rc == 1);
    CHECK(mem.read_u32(kMsgOutVa) == 0x33334444u);
    // Empty -> returns 0
    CHECK(reg.dispatch(os_threads_va::kOSReceiveMessage, &lift_ctx, kMqVa, kMsgOutVa, rc));
    CHECK(rc == 0);

    // 5. Test OSThread.o & OSMutex.o lifecycle
    constexpr uint32_t kMainThrVa   = 0x80410000u;
    constexpr uint32_t kWorkerThrVa = 0x80411000u;
    constexpr uint32_t kWorkerStk   = 0x80420000u;
    constexpr uint32_t kWaitQueueVa = 0x80412000u;
    constexpr uint32_t kMutexVa     = 0x80413000u;

    CHECK(reg.dispatch(os_threads_va::kOSThreadInit, &lift_ctx, kMainThrVa, 0u, rc));
    CHECK(lift_ctx.current_thread_va == kMainThrVa);
    CHECK(reg.dispatch(os_threads_va::kOSGetCurrentThread, &lift_ctx, 0u, 0u, rc));
    CHECK(ppc.r[3] == kMainThrVa);

    CHECK(reg.dispatch(os_threads_va::kOSInitThreadQueue, &lift_ctx, kWaitQueueVa, 0u, rc));
    CHECK(mem.read_u32(kWaitQueueVa + os_abi::kTqOffHead) == 0u);

    // Create higher-priority worker thread (prio 8 < main prio 16)
    ppc.r[5] = 0xABCDEF01u; // param
    ppc.r[6] = kWorkerStk;  // stackTop
    ppc.r[7] = 0x2000u;     // stackSize
    ppc.r[8] = 8u;          // priority
    ppc.r[9] = 1u;          // detached
    CHECK(reg.dispatch(os_threads_va::kOSCreateThread, &lift_ctx, kWorkerThrVa, 0x80009000u, rc));
    CHECK(rc == 1);
    CHECK(mem.read_u32(kWorkerStk - 0x2000u) == os_abi::kThreadStackMagic);
    CHECK(mem.read_s32(kWorkerThrVa + os_abi::kThrOffSuspend) == 1);

    // Disable scheduler -> Resume worker should not switch yet
    CHECK(reg.dispatch(os_threads_va::kOSDisableScheduler, &lift_ctx, 0u, 0u, rc));
    CHECK(rc == 0);
    CHECK(reg.dispatch(os_threads_va::kOSResumeThread, &lift_ctx, kWorkerThrVa, 0u, rc));
    CHECK(rc == 1);
    CHECK(lift_ctx.current_thread_va == kMainThrVa);

    // Re-enable scheduler & reschedule -> switches to higher-priority worker
    CHECK(reg.dispatch(os_threads_va::kOSEnableScheduler, &lift_ctx, 0u, 0u, rc));
    CHECK(rc == 1);
    CHECK(reg.dispatch(os_threads_va::kOSReschedule, &lift_ctx, 0u, 0u, rc));
    CHECK(lift_ctx.current_thread_va == kWorkerThrVa);

    // OSClearStack preserves stack magic at stackEnd while filling above it
    ppc.r[1] = kWorkerStk - 0x100u;
    CHECK(reg.dispatch(os_threads_va::kOSClearStack, &lift_ctx, 0x5Au, 0u, rc));
    CHECK(rc > 0);
    CHECK(mem.read_u32(kWorkerStk - 0x2000u) == os_abi::kThreadStackMagic);
    CHECK(mem.read_u8(kWorkerStk - 0x2000u + 4u) == 0x5Au);

    // Sleep worker on wait queue -> switches back to main
    CHECK(reg.dispatch(os_threads_va::kOSSleepThread, &lift_ctx, kWaitQueueVa, 0u, rc));
    CHECK(mem.read_u16(kWorkerThrVa + os_abi::kThrOffState) == os_abi::kThreadStateWaiting);
    CHECK(lift_ctx.current_thread_va == kMainThrVa);

    // Wakeup wait queue -> worker runs again
    CHECK(reg.dispatch(os_threads_va::kOSWakeupThread, &lift_ctx, kWaitQueueVa, 0u, rc));
    CHECK(lift_ctx.current_thread_va == kWorkerThrVa);

    // Priority inheritance check & __OSUnlockAllMutex
    mem.write_u32(kMainThrVa + os_abi::kThrOffMutexHead, kMutexVa);
    mem.write_u32(kMutexVa + os_abi::kMutexOffThread, kMainThrVa);
    mem.write_u32(kMutexVa + os_abi::kMutexOffCount, 2u);
    mem.write_u32(kMutexVa + os_abi::kMutexOffQueueHead, kWorkerThrVa);
    CHECK(reg.dispatch(os_threads_va::kOSGetEffectivePriority, &lift_ctx, kMainThrVa, 0u, rc));
    CHECK(rc == 8); // inherited from waiting worker

    CHECK(reg.dispatch(os_threads_va::kSetEffectivePriority, &lift_ctx, kMainThrVa, 6u, rc));
    CHECK(rc == 6);
    CHECK(mem.read_s32(kMainThrVa + os_abi::kThrOffPriority) == 6);

    CHECK(reg.dispatch(os_threads_va::kOSUnlockAllMutex, &lift_ctx, kMainThrVa, 0u, rc));
    CHECK(rc == 1);
    CHECK(mem.read_u32(kMutexVa + os_abi::kMutexOffThread) == 0u);
    CHECK(mem.read_s32(kMainThrVa + os_abi::kThrOffPriority) == 16);

    // Suspend & cancel worker
    CHECK(reg.dispatch(os_threads_va::kOSSuspendThread, &lift_ctx, kWorkerThrVa, 0u, rc));
    CHECK(rc == 0);
    CHECK(reg.dispatch(os_threads_va::kOSCancelThread, &lift_ctx, kWorkerThrVa, 0u, rc));
    CHECK(mem.read_u16(kWorkerThrVa + os_abi::kThrOffState) == os_abi::kThreadStateMoribund);

    std::cout << "test_lift_sdk_os_threads: PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    return (g_fail == 0) ? 0 : 1;
}
