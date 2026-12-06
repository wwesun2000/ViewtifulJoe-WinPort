#include "decompiled/vj_lift_sdk_os_threads.hpp"

#include <algorithm>
#include <array>

namespace vj::decompiled {

namespace {

[[nodiscard]] OsThreadsLiftContext* as_ctx(void* user_ctx) noexcept {
    auto* ctx = static_cast<OsThreadsLiftContext*>(user_ctx);
    if (ctx == nullptr || ctx->ppc == nullptr || ctx->mem == nullptr) {
        return nullptr;
    }
    ++ctx->total_dispatches;
    return ctx;
}

[[nodiscard]] int32_t clamp_priority(int32_t prio) noexcept {
    if (prio < os_abi::kThreadPriorityMin) return os_abi::kThreadPriorityMin;
    if (prio > os_abi::kThreadPriorityMax) return os_abi::kThreadPriorityMax;
    return prio;
}

void remove_from_run_queue(OsThreadsLiftContext& ctx, uint32_t thread_va) noexcept {
    for (int32_t p = 0; p < 32; ++p) {
        auto& q = ctx.run_queue[p];
        auto it = std::find(q.begin(), q.end(), thread_va);
        if (it != q.end()) {
            q.erase(it);
        }
        if (q.empty()) {
            ctx.run_queue_bits &= ~(1u << static_cast<uint32_t>(31 - p));
        }
    }
}

void add_to_run_queue(OsThreadsLiftContext& ctx, uint32_t thread_va, int32_t prio) {
    const int32_t p = clamp_priority(prio);
    remove_from_run_queue(ctx, thread_va);
    ctx.run_queue[p].push_back(thread_va);
    ctx.run_queue_bits |= (1u << static_cast<uint32_t>(31 - p));
}

void enqueue_thread_to_queue(vj::runtime::Memory& mem, uint32_t queue_va, uint32_t thread_va) {
    if (queue_va == 0u || thread_va == 0u) return;
    if (!mem.is_valid_range(queue_va, 8u) || !mem.is_valid_range(thread_va, os_abi::kThrTotalSize)) {
        return;
    }
    const uint32_t tail = mem.read_u32(queue_va + os_abi::kTqOffTail);
    mem.write_u32(thread_va + os_abi::kThrOffQueue, queue_va);
    mem.write_u32(thread_va + os_abi::kThrOffLinkNext, 0u);
    mem.write_u32(thread_va + os_abi::kThrOffLinkPrev, tail);
    if (tail == 0u) {
        mem.write_u32(queue_va + os_abi::kTqOffHead, thread_va);
    } else if (mem.is_valid_range(tail, os_abi::kThrTotalSize)) {
        mem.write_u32(tail + os_abi::kThrOffLinkNext, thread_va);
    }
    mem.write_u32(queue_va + os_abi::kTqOffTail, thread_va);
}

void dequeue_all_from_queue(OsThreadsLiftContext& ctx, uint32_t queue_va) {
    auto& mem = *ctx.mem;
    if (queue_va == 0u || !mem.is_valid_range(queue_va, 8u)) return;
    uint32_t cur = mem.read_u32(queue_va + os_abi::kTqOffHead);
    mem.write_u32(queue_va + os_abi::kTqOffHead, 0u);
    mem.write_u32(queue_va + os_abi::kTqOffTail, 0u);

    uint32_t guard = 0u;
    while (cur != 0u && guard < 256u) {
        ++guard;
        if (!mem.is_valid_range(cur, os_abi::kThrTotalSize)) break;
        const uint32_t next = mem.read_u32(cur + os_abi::kThrOffLinkNext);
        mem.write_u32(cur + os_abi::kThrOffQueue, 0u);
        mem.write_u32(cur + os_abi::kThrOffLinkNext, 0u);
        mem.write_u32(cur + os_abi::kThrOffLinkPrev, 0u);
        const int32_t suspend = mem.read_s32(cur + os_abi::kThrOffSuspend);
        const int32_t prio    = mem.read_s32(cur + os_abi::kThrOffPriority);
        mem.write_u16(cur + os_abi::kThrOffState, os_abi::kThreadStateReady);
        if (suspend <= 0) {
            add_to_run_queue(ctx, cur, prio);
        }
        cur = next;
    }
}

void save_fpu_to_mem(const vj::runtime::PPCContext& ppc, vj::runtime::Memory& mem, uint32_t ctx_va) {
    if (ctx_va == 0u || !mem.is_valid_range(ctx_va, os_abi::kCtxTotalSize)) return;
    for (uint32_t i = 0u; i < 32u; ++i) {
        mem.write_f64(ctx_va + os_abi::kCtxOffFprBase + (i * 8u), ppc.f[i]);
        mem.write_f64(ctx_va + os_abi::kCtxOffPsfBase + (i * 8u), static_cast<double>(ppc.ps1[i]));
    }
    mem.write_u32(ctx_va + os_abi::kCtxOffFpscrPad, 0u);
    mem.write_u32(ctx_va + os_abi::kCtxOffFpscr, ppc.fpscr);
    const uint16_t state = static_cast<uint16_t>(
        mem.read_u16(ctx_va + os_abi::kCtxOffState) | os_abi::kCtxStateFpuSaved
    );
    mem.write_u16(ctx_va + os_abi::kCtxOffState, state);
}

void load_fpu_from_mem(vj::runtime::PPCContext& ppc, const vj::runtime::Memory& mem, uint32_t ctx_va) {
    if (ctx_va == 0u || !mem.is_valid_range(ctx_va, os_abi::kCtxTotalSize)) return;
    for (uint32_t i = 0u; i < 32u; ++i) {
        ppc.f[i]   = mem.read_f64(ctx_va + os_abi::kCtxOffFprBase + (i * 8u));
        ppc.ps0[i] = static_cast<float>(ppc.f[i]);
        ppc.ps1[i] = static_cast<float>(mem.read_f64(ctx_va + os_abi::kCtxOffPsfBase + (i * 8u)));
    }
    ppc.fpscr = mem.read_u32(ctx_va + os_abi::kCtxOffFpscr);
}

[[nodiscard]] int32_t compute_effective_priority(const vj::runtime::Memory& mem, uint32_t thread_va) noexcept {
    if (thread_va == 0u || !mem.is_valid_range(thread_va, os_abi::kThrTotalSize)) {
        return os_abi::kThreadPriorityMax;
    }
    int32_t best = clamp_priority(mem.read_s32(thread_va + os_abi::kThrOffBasePriority));
    uint32_t mutex_va = mem.read_u32(thread_va + os_abi::kThrOffMutexHead);
    uint32_t guard = 0u;
    while (mutex_va != 0u && guard < 64u) {
        ++guard;
        if (!mem.is_valid_range(mutex_va, 24u)) break;
        const uint32_t waiter_va = mem.read_u32(mutex_va + os_abi::kMutexOffQueueHead);
        if (waiter_va != 0u && mem.is_valid_range(waiter_va, os_abi::kThrTotalSize)) {
            const int32_t waiter_prio = clamp_priority(mem.read_s32(waiter_va + os_abi::kThrOffPriority));
            if (waiter_prio < best) {
                best = waiter_prio;
            }
        }
        mutex_va = mem.read_u32(mutex_va + os_abi::kMutexOffLinkNext);
    }
    return best;
}

[[nodiscard]] uint32_t select_next_thread_impl(OsThreadsLiftContext& ctx) {
    if (ctx.scheduler_disable_count > 0) {
        return ctx.current_thread_va;
    }
    for (int32_t p = 0; p < 32; ++p) {
        if (!ctx.run_queue[p].empty()) {
            const uint32_t next_va = ctx.run_queue[p].front();
            if (next_va != ctx.current_thread_va) {
                if (ctx.current_thread_va != 0u && ctx.mem->is_valid_range(ctx.current_thread_va, os_abi::kThrTotalSize)) {
                    const uint16_t cur_state = ctx.mem->read_u16(ctx.current_thread_va + os_abi::kThrOffState);
                    if (cur_state == os_abi::kThreadStateRunning) {
                        ctx.mem->write_u16(ctx.current_thread_va + os_abi::kThrOffState, os_abi::kThreadStateReady);
                    }
                }
                ctx.current_thread_va  = next_va;
                ctx.current_context_va = next_va;
                if (ctx.mem->is_valid_range(next_va, os_abi::kThrTotalSize)) {
                    ctx.mem->write_u16(next_va + os_abi::kThrOffState, os_abi::kThreadStateRunning);
                }
            }
            ++ctx.reschedule_count;
            return next_va;
        }
    }
    return ctx.current_thread_va;
}

const std::array<OsThreadsSymbolSpec, os_threads_va::kTotalVerifiedSymbolCount> kSymbolTable = {{
    // OSAlarm.o
    { os_threads_va::kOSInitAlarm,            "OSAlarm.o",   "OSInitAlarm",              &lift_os_init_alarm },
    { os_threads_va::kOSCreateAlarm,          "OSAlarm.o",   "OSCreateAlarm",            &lift_os_create_alarm },
    { os_threads_va::kInsertAlarm,            "OSAlarm.o",   "InsertAlarm",              &lift_os_insert_alarm },
    { os_threads_va::kOSSetAlarm,             "OSAlarm.o",   "OSSetAlarm",               &lift_os_set_alarm },
    { os_threads_va::kOSCancelAlarm,          "OSAlarm.o",   "OSCancelAlarm",            &lift_os_cancel_alarm },
    // OSContext.o
    { os_threads_va::kOSLoadFPUContext,       "OSContext.o", "__OSLoadFPUContext",       &lift_os_load_fpu_context },
    { os_threads_va::kOSSaveFPUContext,       "OSContext.o", "__OSSaveFPUContext",       &lift_os_save_fpu_context },
    { os_threads_va::kOSSetCurrentContext,    "OSContext.o", "OSSetCurrentContext",      &lift_os_set_current_context },
    { os_threads_va::kOSGetCurrentContext,    "OSContext.o", "OSGetCurrentContext",      &lift_os_get_current_context },
    { os_threads_va::kOSSaveContext,          "OSContext.o", "OSSaveContext",            &lift_os_save_context },
    { os_threads_va::kOSLoadContext,          "OSContext.o", "OSLoadContext",            &lift_os_load_context },
    { os_threads_va::kOSGetStackPointer,      "OSContext.o", "OSGetStackPointer",        &lift_os_get_stack_pointer },
    { os_threads_va::kOSClearContext,         "OSContext.o", "OSClearContext",           &lift_os_clear_context },
    { os_threads_va::kOSInitContext,          "OSContext.o", "OSInitContext",            &lift_os_init_context },
    { os_threads_va::kOSContextInit,          "OSContext.o", "__OSContextInit",          &lift_os_context_init },
    // OSMessage.o
    { os_threads_va::kOSInitMessageQueue,     "OSMessage.o", "OSInitMessageQueue",       &lift_os_init_message_queue },
    { os_threads_va::kOSSendMessage,          "OSMessage.o", "OSSendMessage",            &lift_os_send_message },
    { os_threads_va::kOSReceiveMessage,       "OSMessage.o", "OSReceiveMessage",         &lift_os_receive_message },
    // OSThread.o
    { os_threads_va::kOSThreadInit,           "OSThread.o",  "__OSThreadInit",           &lift_os_thread_init },
    { os_threads_va::kOSInitThreadQueue,      "OSThread.o",  "OSInitThreadQueue",        &lift_os_init_thread_queue },
    { os_threads_va::kOSGetCurrentThread,     "OSThread.o",  "OSGetCurrentThread",       &lift_os_get_current_thread },
    { os_threads_va::kOSDisableScheduler,     "OSThread.o",  "OSDisableScheduler",       &lift_os_disable_scheduler },
    { os_threads_va::kOSEnableScheduler,      "OSThread.o",  "OSEnableScheduler",        &lift_os_enable_scheduler },
    { os_threads_va::kUnsetRun,               "OSThread.o",  "UnsetRun",                 &lift_os_unset_run },
    { os_threads_va::kOSGetEffectivePriority, "OSThread.o",  "__OSGetEffectivePriority", &lift_os_get_effective_priority },
    { os_threads_va::kSetEffectivePriority,   "OSThread.o",  "SetEffectivePriority",     &lift_os_set_effective_priority },
    { os_threads_va::kSelectThread,           "OSThread.o",  "SelectThread",             &lift_os_select_thread },
    { os_threads_va::kOSReschedule,           "OSThread.o",  "__OSReschedule",           &lift_os_reschedule },
    { os_threads_va::kOSCreateThread,         "OSThread.o",  "OSCreateThread",           &lift_os_create_thread },
    { os_threads_va::kOSExitThread,           "OSThread.o",  "OSExitThread",             &lift_os_exit_thread },
    { os_threads_va::kOSCancelThread,         "OSThread.o",  "OSCancelThread",           &lift_os_cancel_thread },
    { os_threads_va::kOSResumeThread,         "OSThread.o",  "OSResumeThread",           &lift_os_resume_thread },
    { os_threads_va::kOSSuspendThread,        "OSThread.o",  "OSSuspendThread",          &lift_os_suspend_thread },
    { os_threads_va::kOSSleepThread,          "OSThread.o",  "OSSleepThread",            &lift_os_sleep_thread },
    { os_threads_va::kOSWakeupThread,         "OSThread.o",  "OSWakeupThread",           &lift_os_wakeup_thread },
    { os_threads_va::kOSClearStack,           "OSThread.o",  "OSClearStack",             &lift_os_clear_stack },
    // OSMutex.o
    { os_threads_va::kOSUnlockAllMutex,       "OSMutex.o",   "__OSUnlockAllMutex",       &lift_os_unlock_all_mutex }
}};

size_t register_unit_subset(DecompDispatchRegistry& reg, std::string_view unit_filter) {
    size_t registered = 0u;
    for (const auto& spec : kSymbolTable) {
        if (!unit_filter.empty() && spec.unit_name != unit_filter) {
            continue;
        }
        const auto status = reg.register_handler(spec.ppc_va, spec.symbol_name, spec.handler, true);
        if (status == DispatchRegisterStatus::Ok) {
            ++registered;
        }
    }
    return registered;
}

} // namespace

void OsThreadsLiftContext::reset_state() noexcept {
    current_context_va = 0u;
    current_thread_va = 0u;
    default_thread_va = 0u;
    scheduler_disable_count = 0;
    run_queue_bits = 0u;
    alarms_initialized = false;
    context_initialized = false;
    threads_initialized = false;
    active_threads.clear();
    for (auto& q : run_queue) {
        q.clear();
    }
    alarms.clear();
    total_dispatches = 0ull;
    reschedule_count = 0ull;
    mutex_unlock_count = 0ull;
}

// ============================================================================
// OSAlarm.o Lifted Handlers
// ============================================================================

int32_t lift_os_init_alarm(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->alarms.clear();
    ctx->alarms_initialized = true;
    ctx->ppc->r[3] = 0u;
    return 0;
}

int32_t lift_os_create_alarm(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t alarm_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (alarm_va == 0u || !ctx->mem->is_valid_range(alarm_va, os_abi::kAlarmTotalSize)) {
        return -2;
    }
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffHandler, 0u);
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffTag, 0u);
    ctx->mem->write_u64(alarm_va + os_abi::kAlarmOffFire, 0ull);
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffPrev, 0u);
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffNext, 0u);
    ctx->mem->write_u64(alarm_va + os_abi::kAlarmOffPeriod, 0ull);
    ctx->mem->write_u64(alarm_va + os_abi::kAlarmOffStart, 0ull);
    ctx->alarms[alarm_va] = OsAlarmTracker{ alarm_va, 0u, 0ull, 0ull, false };
    return 0;
}

int32_t lift_os_insert_alarm(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    // PPC ABI: r3=alarm, r4:r5=fire (u64), r6=handler
    const uint32_t alarm_va   = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint64_t fire_tick  = (static_cast<uint64_t>(ctx->ppc->r[4]) << 32u) |
                                static_cast<uint64_t>(ctx->ppc->r[5]);
    const uint32_t handler_va = ctx->ppc->r[6];
    if (alarm_va == 0u || !ctx->mem->is_valid_range(alarm_va, os_abi::kAlarmTotalSize)) {
        return -2;
    }
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffHandler, handler_va);
    ctx->mem->write_u64(alarm_va + os_abi::kAlarmOffFire, fire_tick);
    auto& rec = ctx->alarms[alarm_va];
    rec.alarm_va   = alarm_va;
    rec.handler_va = handler_va;
    rec.fire_tick  = fire_tick;
    rec.active     = true;
    return 0;
}

int32_t lift_os_set_alarm(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    // PPC ABI: r3=alarm, r5:r6=tick (64-bit aligned pair), r7=handler
    const uint32_t alarm_va   = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint64_t rel_ticks  = (static_cast<uint64_t>(ctx->ppc->r[5]) << 32u) |
                                static_cast<uint64_t>(ctx->ppc->r[6]);
    const uint32_t handler_va = ctx->ppc->r[7];
    if (alarm_va == 0u || !ctx->mem->is_valid_range(alarm_va, os_abi::kAlarmTotalSize)) {
        return -2;
    }
    const uint64_t fire_tick = ctx->ppc->tb_ticks + rel_ticks;
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffHandler, handler_va);
    ctx->mem->write_u64(alarm_va + os_abi::kAlarmOffFire, fire_tick);
    ctx->mem->write_u64(alarm_va + os_abi::kAlarmOffPeriod, 0ull);
    ctx->mem->write_u64(alarm_va + os_abi::kAlarmOffStart, ctx->ppc->tb_ticks);
    ctx->alarms[alarm_va] = OsAlarmTracker{ alarm_va, handler_va, fire_tick, 0ull, true };
    return 0;
}

int32_t lift_os_cancel_alarm(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t alarm_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (alarm_va == 0u || !ctx->mem->is_valid_range(alarm_va, os_abi::kAlarmTotalSize)) {
        return -2;
    }
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffHandler, 0u);
    ctx->mem->write_u64(alarm_va + os_abi::kAlarmOffFire, 0ull);
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffPrev, 0u);
    ctx->mem->write_u32(alarm_va + os_abi::kAlarmOffNext, 0u);
    auto it = ctx->alarms.find(alarm_va);
    if (it != ctx->alarms.end()) {
        it->second.active = false;
        it->second.handler_va = 0u;
        it->second.fire_tick = 0ull;
    }
    return 0;
}

// ============================================================================
// OSContext.o Lifted Handlers
// ============================================================================

int32_t lift_os_load_fpu_context(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t ctx_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (ctx_va == 0u || !ctx->mem->is_valid_range(ctx_va, os_abi::kCtxTotalSize)) {
        return -2;
    }
    load_fpu_from_mem(*ctx->ppc, *ctx->mem, ctx_va);
    return 0;
}

int32_t lift_os_save_fpu_context(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t ctx_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (ctx_va == 0u || !ctx->mem->is_valid_range(ctx_va, os_abi::kCtxTotalSize)) {
        return -2;
    }
    save_fpu_to_mem(*ctx->ppc, *ctx->mem, ctx_va);
    return 0;
}

int32_t lift_os_set_current_context(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t ctx_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    ctx->current_context_va = ctx_va;
    return 0;
}

int32_t lift_os_get_current_context(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->ppc->r[3] = ctx->current_context_va;
    return static_cast<int32_t>(ctx->current_context_va);
}

int32_t lift_os_save_context(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t ctx_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (ctx_va == 0u || !ctx->mem->is_valid_range(ctx_va, os_abi::kCtxTotalSize)) {
        return -2;
    }
    auto& ppc = *ctx->ppc;
    auto& mem = *ctx->mem;
    for (uint32_t i = 0u; i < 32u; ++i) {
        mem.write_u32(ctx_va + os_abi::kCtxOffGprBase + (i * 4u), ppc.r[i]);
    }
    mem.write_u32(ctx_va + os_abi::kCtxOffCr, ppc.pack_cr());
    mem.write_u32(ctx_va + os_abi::kCtxOffLr, ppc.lr);
    mem.write_u32(ctx_va + os_abi::kCtxOffCtr, ppc.ctr);
    mem.write_u32(ctx_va + os_abi::kCtxOffXer, ppc.xer);
    mem.write_u32(ctx_va + os_abi::kCtxOffSrr0, ppc.lr);
    mem.write_u32(ctx_va + os_abi::kCtxOffSrr1, ppc.msr);
    for (uint32_t i = 0u; i < 8u; ++i) {
        mem.write_u32(ctx_va + os_abi::kCtxOffGqrBase + (i * 4u), ppc.gqr[i]);
    }
    // Dolphin ABI: OSSaveContext returns 0 when saving, 1 when resumed via OSLoadContext
    mem.write_u32(ctx_va + os_abi::kCtxOffGprBase + (3u * 4u), 1u);
    ppc.r[3] = 0u;
    return 0;
}

int32_t lift_os_load_context(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t ctx_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (ctx_va == 0u || !ctx->mem->is_valid_range(ctx_va, os_abi::kCtxTotalSize)) {
        return -2;
    }
    auto& ppc = *ctx->ppc;
    const auto& mem = *ctx->mem;
    for (uint32_t i = 0u; i < 32u; ++i) {
        ppc.r[i] = mem.read_u32(ctx_va + os_abi::kCtxOffGprBase + (i * 4u));
    }
    ppc.unpack_cr(0xFFu, mem.read_u32(ctx_va + os_abi::kCtxOffCr));
    ppc.lr   = mem.read_u32(ctx_va + os_abi::kCtxOffLr);
    ppc.ctr  = mem.read_u32(ctx_va + os_abi::kCtxOffCtr);
    ppc.xer  = mem.read_u32(ctx_va + os_abi::kCtxOffXer);
    ppc.srr0 = mem.read_u32(ctx_va + os_abi::kCtxOffSrr0);
    ppc.srr1 = mem.read_u32(ctx_va + os_abi::kCtxOffSrr1);
    ppc.pc   = ppc.srr0;
    for (uint32_t i = 0u; i < 8u; ++i) {
        ppc.gqr[i] = mem.read_u32(ctx_va + os_abi::kCtxOffGqrBase + (i * 4u));
    }
    const uint16_t state = mem.read_u16(ctx_va + os_abi::kCtxOffState);
    if ((state & os_abi::kCtxStateFpuSaved) != 0u) {
        load_fpu_from_mem(ppc, mem, ctx_va);
    }
    ctx->current_context_va = ctx_va;
    return static_cast<int32_t>(ppc.r[3]);
}

int32_t lift_os_get_stack_pointer(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->ppc->r[3] = ctx->ppc->r[1];
    return static_cast<int32_t>(ctx->ppc->r[1]);
}

int32_t lift_os_clear_context(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t ctx_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (ctx_va == 0u || !ctx->mem->is_valid_range(ctx_va, os_abi::kCtxTotalSize)) {
        return -2;
    }
    ctx->mem->write_u16(ctx_va + os_abi::kCtxOffMode, 0u);
    ctx->mem->write_u16(ctx_va + os_abi::kCtxOffState, 0u);
    return 0;
}

int32_t lift_os_init_context(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    // PPC ABI: r3=context, r4=srr0, r5=sp
    const uint32_t ctx_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint32_t srr0   = (arg1 != 0u) ? arg1 : ctx->ppc->r[4];
    const uint32_t sp     = ctx->ppc->r[5];
    if (ctx_va == 0u || !ctx->mem->is_valid_range(ctx_va, os_abi::kCtxTotalSize)) {
        return -2;
    }
    ctx->mem->zero_range(ctx_va, os_abi::kCtxTotalSize);
    ctx->mem->write_u32(ctx_va + os_abi::kCtxOffSrr0, srr0);
    ctx->mem->write_u32(ctx_va + os_abi::kCtxOffSrr1, 0x0000B032u);
    ctx->mem->write_u32(ctx_va + os_abi::kCtxOffGprBase + (1u * 4u), sp);
    ctx->mem->write_u32(ctx_va + os_abi::kCtxOffGprBase + (2u * 4u), ctx->ppc->r[2]);
    ctx->mem->write_u32(ctx_va + os_abi::kCtxOffGprBase + (13u * 4u), ctx->ppc->r[13]);
    return 0;
}

int32_t lift_os_context_init(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->current_context_va = 0u;
    ctx->context_initialized = true;
    return 0;
}

// ============================================================================
// OSMessage.o Lifted Handlers
// ============================================================================

int32_t lift_os_init_message_queue(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    // PPC ABI: r3=mq, r4=msgArray, r5=msgCount
    const uint32_t mq_va     = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint32_t array_va  = (arg1 != 0u) ? arg1 : ctx->ppc->r[4];
    const int32_t  msg_count = static_cast<int32_t>(ctx->ppc->r[5]);
    if (mq_va == 0u || !ctx->mem->is_valid_range(mq_va, 32u) || msg_count <= 0) {
        return -2;
    }
    ctx->mem->write_u32(mq_va + os_abi::kMqOffSendHead, 0u);
    ctx->mem->write_u32(mq_va + os_abi::kMqOffSendTail, 0u);
    ctx->mem->write_u32(mq_va + os_abi::kMqOffRecvHead, 0u);
    ctx->mem->write_u32(mq_va + os_abi::kMqOffRecvTail, 0u);
    ctx->mem->write_u32(mq_va + os_abi::kMqOffMsgArray, array_va);
    ctx->mem->write_u32(mq_va + os_abi::kMqOffMsgCount, static_cast<uint32_t>(msg_count));
    ctx->mem->write_u32(mq_va + os_abi::kMqOffFirstIndex, 0u);
    ctx->mem->write_u32(mq_va + os_abi::kMqOffUsedCount, 0u);
    return 0;
}

int32_t lift_os_send_message(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    // PPC ABI: r3=mq, r4=msg, r5=flags
    const uint32_t mq_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint32_t msg   = (arg1 != 0u) ? arg1 : ctx->ppc->r[4];
    const uint32_t flags = ctx->ppc->r[5];
    if (mq_va == 0u || !ctx->mem->is_valid_range(mq_va, 32u)) {
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    const uint32_t array_va    = ctx->mem->read_u32(mq_va + os_abi::kMqOffMsgArray);
    const int32_t  msg_count   = ctx->mem->read_s32(mq_va + os_abi::kMqOffMsgCount);
    const int32_t  first_index = ctx->mem->read_s32(mq_va + os_abi::kMqOffFirstIndex);
    const int32_t  used_count  = ctx->mem->read_s32(mq_va + os_abi::kMqOffUsedCount);

    if (msg_count <= 0 || used_count >= msg_count) {
        if ((flags & os_abi::kMsgBlock) != 0u) {
            ctx->ppc->thread_yield_requested = true;
        }
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    const int32_t last_index = (first_index + used_count) % msg_count;
    const uint32_t slot_va = array_va + static_cast<uint32_t>(last_index) * 4u;
    if (!ctx->mem->is_valid_range(slot_va, 4u)) {
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    ctx->mem->write_u32(slot_va, msg);
    ctx->mem->write_u32(mq_va + os_abi::kMqOffUsedCount, static_cast<uint32_t>(used_count + 1));
    dequeue_all_from_queue(*ctx, mq_va + os_abi::kMqOffRecvHead);
    ctx->ppc->r[3] = 1u;
    return 1;
}

int32_t lift_os_receive_message(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    // PPC ABI: r3=mq, r4=msg_out_ptr, r5=flags
    const uint32_t mq_va      = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint32_t msg_out_va = (arg1 != 0u) ? arg1 : ctx->ppc->r[4];
    const uint32_t flags      = ctx->ppc->r[5];
    if (mq_va == 0u || !ctx->mem->is_valid_range(mq_va, 32u)) {
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    const uint32_t array_va    = ctx->mem->read_u32(mq_va + os_abi::kMqOffMsgArray);
    const int32_t  msg_count   = ctx->mem->read_s32(mq_va + os_abi::kMqOffMsgCount);
    const int32_t  first_index = ctx->mem->read_s32(mq_va + os_abi::kMqOffFirstIndex);
    const int32_t  used_count  = ctx->mem->read_s32(mq_va + os_abi::kMqOffUsedCount);

    if (msg_count <= 0 || used_count <= 0) {
        if ((flags & os_abi::kMsgBlock) != 0u) {
            ctx->ppc->thread_yield_requested = true;
        }
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    const uint32_t slot_va = array_va + static_cast<uint32_t>(first_index) * 4u;
    const uint32_t msg_val = ctx->mem->is_valid_range(slot_va, 4u) ? ctx->mem->read_u32(slot_va) : 0u;
    if (msg_out_va != 0u && ctx->mem->is_valid_range(msg_out_va, 4u)) {
        ctx->mem->write_u32(msg_out_va, msg_val);
    }
    const int32_t next_first = (first_index + 1) % msg_count;
    ctx->mem->write_u32(mq_va + os_abi::kMqOffFirstIndex, static_cast<uint32_t>(next_first));
    ctx->mem->write_u32(mq_va + os_abi::kMqOffUsedCount, static_cast<uint32_t>(used_count - 1));
    dequeue_all_from_queue(*ctx, mq_va + os_abi::kMqOffSendHead);
    ctx->ppc->r[3] = 1u;
    return 1;
}

// ============================================================================
// OSThread.o Lifted Handlers
// ============================================================================

int32_t lift_os_thread_init(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->scheduler_disable_count = 0;
    ctx->run_queue_bits = 0u;
    for (auto& q : ctx->run_queue) {
        q.clear();
    }
    ctx->active_threads.clear();
    const uint32_t default_thr = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (default_thr != 0u && ctx->mem->is_valid_range(default_thr, os_abi::kThrTotalSize)) {
        ctx->mem->write_u16(default_thr + os_abi::kThrOffState, os_abi::kThreadStateRunning);
        ctx->mem->write_u16(default_thr + os_abi::kThrOffAttr, 1u);
        ctx->mem->write_u32(default_thr + os_abi::kThrOffSuspend, 0u);
        ctx->mem->write_u32(default_thr + os_abi::kThrOffPriority, 16u);
        ctx->mem->write_u32(default_thr + os_abi::kThrOffBasePriority, 16u);
        ctx->default_thread_va  = default_thr;
        ctx->current_thread_va  = default_thr;
        ctx->current_context_va = default_thr;
        ctx->active_threads.push_back(default_thr);
        add_to_run_queue(*ctx, default_thr, 16);
    }
    ctx->threads_initialized = true;
    return 0;
}

int32_t lift_os_init_thread_queue(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t queue_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (queue_va == 0u || !ctx->mem->is_valid_range(queue_va, 8u)) {
        return -2;
    }
    ctx->mem->write_u32(queue_va + os_abi::kTqOffHead, 0u);
    ctx->mem->write_u32(queue_va + os_abi::kTqOffTail, 0u);
    return 0;
}

int32_t lift_os_get_current_thread(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->ppc->r[3] = ctx->current_thread_va;
    return static_cast<int32_t>(ctx->current_thread_va);
}

int32_t lift_os_disable_scheduler(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const int32_t prev = ctx->scheduler_disable_count;
    ++ctx->scheduler_disable_count;
    ctx->ppc->r[3] = static_cast<uint32_t>(prev);
    return prev;
}

int32_t lift_os_enable_scheduler(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const int32_t prev = ctx->scheduler_disable_count;
    if (ctx->scheduler_disable_count > 0) {
        --ctx->scheduler_disable_count;
    }
    ctx->ppc->r[3] = static_cast<uint32_t>(prev);
    return prev;
}

int32_t lift_os_unset_run(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t thread_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (thread_va == 0u) return -2;
    remove_from_run_queue(*ctx, thread_va);
    return 0;
}

int32_t lift_os_get_effective_priority(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t thread_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const int32_t eff = compute_effective_priority(*ctx->mem, thread_va);
    ctx->ppc->r[3] = static_cast<uint32_t>(eff);
    return eff;
}

int32_t lift_os_set_effective_priority(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t thread_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const int32_t  new_prio  = clamp_priority(static_cast<int32_t>((arg1 != 0u) ? arg1 : ctx->ppc->r[4]));
    if (thread_va == 0u || !ctx->mem->is_valid_range(thread_va, os_abi::kThrTotalSize)) {
        return -2;
    }
    ctx->mem->write_u32(thread_va + os_abi::kThrOffPriority, static_cast<uint32_t>(new_prio));
    const uint16_t state = ctx->mem->read_u16(thread_va + os_abi::kThrOffState);
    const int32_t suspend = ctx->mem->read_s32(thread_va + os_abi::kThrOffSuspend);
    if ((state == os_abi::kThreadStateReady || state == os_abi::kThreadStateRunning) && suspend <= 0) {
        add_to_run_queue(*ctx, thread_va, new_prio);
    }
    ctx->ppc->r[3] = static_cast<uint32_t>(new_prio);
    return new_prio;
}

int32_t lift_os_select_thread(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t selected = select_next_thread_impl(*ctx);
    ctx->ppc->r[3] = selected;
    return static_cast<int32_t>(selected);
}

int32_t lift_os_reschedule(void* user_ctx, uint32_t /*arg0*/, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t selected = select_next_thread_impl(*ctx);
    ctx->ppc->r[3] = selected;
    return static_cast<int32_t>(selected);
}

int32_t lift_os_create_thread(void* user_ctx, uint32_t arg0, uint32_t arg1) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    // PPC ABI: r3=thread, r4=func, r5=param, r6=stackTop, r7=stackSize, r8=priority, r9=attr
    const uint32_t thread_va  = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint32_t func_va    = (arg1 != 0u) ? arg1 : ctx->ppc->r[4];
    const uint32_t param      = ctx->ppc->r[5];
    const uint32_t stack_top  = ctx->ppc->r[6];
    const uint32_t stack_size = ctx->ppc->r[7];
    const int32_t  priority   = static_cast<int32_t>(ctx->ppc->r[8]);
    const uint16_t attr       = static_cast<uint16_t>(ctx->ppc->r[9] & 0xFFFFu);

    if (thread_va == 0u || !ctx->mem->is_valid_range(thread_va, os_abi::kThrTotalSize)) {
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    if (priority < os_abi::kThreadPriorityMin || priority > os_abi::kThreadPriorityMax) {
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    const uint32_t aligned_sp = (stack_top & ~0x7u) - 8u;
    const uint32_t stack_end  = (stack_top >= stack_size) ? (stack_top - stack_size) : 0u;

    ctx->mem->zero_range(thread_va, os_abi::kThrTotalSize);
    ctx->mem->write_u32(thread_va + os_abi::kCtxOffSrr0, func_va);
    ctx->mem->write_u32(thread_va + os_abi::kCtxOffSrr1, 0x0000B032u);
    ctx->mem->write_u32(thread_va + os_abi::kCtxOffLr, os_threads_va::kOSExitThread);
    ctx->mem->write_u32(thread_va + os_abi::kCtxOffGprBase + (1u * 4u), aligned_sp);
    ctx->mem->write_u32(thread_va + os_abi::kCtxOffGprBase + (2u * 4u), ctx->ppc->r[2]);
    ctx->mem->write_u32(thread_va + os_abi::kCtxOffGprBase + (3u * 4u), param);
    ctx->mem->write_u32(thread_va + os_abi::kCtxOffGprBase + (13u * 4u), ctx->ppc->r[13]);

    ctx->mem->write_u16(thread_va + os_abi::kThrOffState, os_abi::kThreadStateReady);
    ctx->mem->write_u16(thread_va + os_abi::kThrOffAttr, attr);
    ctx->mem->write_u32(thread_va + os_abi::kThrOffSuspend, 1u);
    ctx->mem->write_u32(thread_va + os_abi::kThrOffPriority, static_cast<uint32_t>(priority));
    ctx->mem->write_u32(thread_va + os_abi::kThrOffBasePriority, static_cast<uint32_t>(priority));
    ctx->mem->write_u32(thread_va + os_abi::kThrOffStackBase, stack_top);
    ctx->mem->write_u32(thread_va + os_abi::kThrOffStackEnd, stack_end);
    if (stack_end != 0u && ctx->mem->is_valid_range(stack_end, 4u)) {
        ctx->mem->write_u32(stack_end, os_abi::kThreadStackMagic);
    }

    if (std::find(ctx->active_threads.begin(), ctx->active_threads.end(), thread_va) == ctx->active_threads.end()) {
        ctx->active_threads.push_back(thread_va);
    }
    ctx->ppc->r[3] = 1u;
    return 1;
}

int32_t lift_os_exit_thread(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t exit_val = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint32_t thr_va   = ctx->current_thread_va;
    if (thr_va != 0u && ctx->mem->is_valid_range(thr_va, os_abi::kThrTotalSize)) {
        ctx->mem->write_u32(thr_va + os_abi::kThrOffExitVal, exit_val);
        ctx->mem->write_u16(thr_va + os_abi::kThrOffState, os_abi::kThreadStateMoribund);
        remove_from_run_queue(*ctx, thr_va);
        dequeue_all_from_queue(*ctx, thr_va + os_abi::kThrOffJoinHead);
        // Unlock any held mutexes
        ctx->ppc->r[3] = thr_va;
        (void)lift_os_unlock_all_mutex(user_ctx, thr_va, 0u);
    }
    (void)select_next_thread_impl(*ctx);
    return 0;
}

int32_t lift_os_cancel_thread(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t thr_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (thr_va == 0u || !ctx->mem->is_valid_range(thr_va, os_abi::kThrTotalSize)) {
        return -2;
    }
    ctx->mem->write_u16(thr_va + os_abi::kThrOffState, os_abi::kThreadStateMoribund);
    remove_from_run_queue(*ctx, thr_va);
    dequeue_all_from_queue(*ctx, thr_va + os_abi::kThrOffJoinHead);
    (void)lift_os_unlock_all_mutex(user_ctx, thr_va, 0u);
    auto it = std::find(ctx->active_threads.begin(), ctx->active_threads.end(), thr_va);
    if (it != ctx->active_threads.end()) {
        ctx->active_threads.erase(it);
    }
    if (ctx->current_thread_va == thr_va) {
        (void)select_next_thread_impl(*ctx);
    }
    return 0;
}

int32_t lift_os_resume_thread(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t thr_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (thr_va == 0u || !ctx->mem->is_valid_range(thr_va, os_abi::kThrTotalSize)) {
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    const int32_t prev_suspend = ctx->mem->read_s32(thr_va + os_abi::kThrOffSuspend);
    const int32_t next_suspend = (prev_suspend > 0) ? (prev_suspend - 1) : 0;
    ctx->mem->write_u32(thr_va + os_abi::kThrOffSuspend, static_cast<uint32_t>(next_suspend));
    if (next_suspend == 0) {
        const uint16_t state = ctx->mem->read_u16(thr_va + os_abi::kThrOffState);
        if (state == os_abi::kThreadStateReady) {
            const int32_t prio = ctx->mem->read_s32(thr_va + os_abi::kThrOffPriority);
            add_to_run_queue(*ctx, thr_va, prio);
            (void)select_next_thread_impl(*ctx);
        }
    }
    ctx->ppc->r[3] = static_cast<uint32_t>(prev_suspend);
    return prev_suspend;
}

int32_t lift_os_suspend_thread(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t thr_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (thr_va == 0u || !ctx->mem->is_valid_range(thr_va, os_abi::kThrTotalSize)) {
        ctx->ppc->r[3] = 0u;
        return 0;
    }
    const int32_t prev_suspend = ctx->mem->read_s32(thr_va + os_abi::kThrOffSuspend);
    const int32_t next_suspend = prev_suspend + 1;
    ctx->mem->write_u32(thr_va + os_abi::kThrOffSuspend, static_cast<uint32_t>(next_suspend));
    if (prev_suspend == 0) {
        remove_from_run_queue(*ctx, thr_va);
        const uint16_t state = ctx->mem->read_u16(thr_va + os_abi::kThrOffState);
        if (state == os_abi::kThreadStateRunning) {
            ctx->mem->write_u16(thr_va + os_abi::kThrOffState, os_abi::kThreadStateReady);
            (void)select_next_thread_impl(*ctx);
        }
    }
    ctx->ppc->r[3] = static_cast<uint32_t>(prev_suspend);
    return prev_suspend;
}

int32_t lift_os_sleep_thread(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t queue_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    const uint32_t thr_va   = ctx->current_thread_va;
    if (thr_va != 0u && ctx->mem->is_valid_range(thr_va, os_abi::kThrTotalSize)) {
        ctx->mem->write_u16(thr_va + os_abi::kThrOffState, os_abi::kThreadStateWaiting);
        remove_from_run_queue(*ctx, thr_va);
        if (queue_va != 0u) {
            enqueue_thread_to_queue(*ctx->mem, queue_va, thr_va);
        }
        ctx->ppc->thread_yield_requested = true;
        (void)select_next_thread_impl(*ctx);
    }
    return 0;
}

int32_t lift_os_wakeup_thread(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t queue_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (queue_va == 0u || !ctx->mem->is_valid_range(queue_va, 8u)) {
        return -2;
    }
    dequeue_all_from_queue(*ctx, queue_va);
    (void)select_next_thread_impl(*ctx);
    return 0;
}

int32_t lift_os_clear_stack(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint8_t  fill_val = static_cast<uint8_t>(((arg0 != 0u) ? arg0 : ctx->ppc->r[3]) & 0xFFu);
    const uint32_t thr_va   = ctx->current_thread_va;
    if (thr_va == 0u || !ctx->mem->is_valid_range(thr_va, os_abi::kThrTotalSize)) {
        return 0;
    }
    const uint32_t stack_end = ctx->mem->read_u32(thr_va + os_abi::kThrOffStackEnd);
    const uint32_t cur_sp    = ctx->ppc->r[1];
    if (stack_end == 0u || cur_sp <= stack_end + 4u) {
        return 0;
    }
    const uint32_t fill_start = stack_end + 4u; // preserve kThreadStackMagic
    const uint32_t fill_len   = cur_sp - fill_start;
    if (!ctx->mem->is_valid_range(fill_start, fill_len)) {
        return -2;
    }
    std::vector<uint8_t> pattern(fill_len, fill_val);
    (void)ctx->mem->write_bytes(fill_start, pattern.data(), pattern.size());
    return static_cast<int32_t>(fill_len);
}

// ============================================================================
// OSMutex.o Lifted Handler
// ============================================================================

int32_t lift_os_unlock_all_mutex(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t thr_va = (arg0 != 0u) ? arg0 : ctx->ppc->r[3];
    if (thr_va == 0u || !ctx->mem->is_valid_range(thr_va, os_abi::kThrTotalSize)) {
        return -2;
    }
    uint32_t mutex_va = ctx->mem->read_u32(thr_va + os_abi::kThrOffMutexHead);
    ctx->mem->write_u32(thr_va + os_abi::kThrOffMutexHead, 0u);
    ctx->mem->write_u32(thr_va + os_abi::kThrOffMutexTail, 0u);

    int32_t unlocked = 0;
    uint32_t guard = 0u;
    while (mutex_va != 0u && guard < 64u) {
        ++guard;
        if (!ctx->mem->is_valid_range(mutex_va, 24u)) break;
        const uint32_t next_mutex = ctx->mem->read_u32(mutex_va + os_abi::kMutexOffLinkNext);
        ctx->mem->write_u32(mutex_va + os_abi::kMutexOffThread, 0u);
        ctx->mem->write_u32(mutex_va + os_abi::kMutexOffCount, 0u);
        ctx->mem->write_u32(mutex_va + os_abi::kMutexOffLinkNext, 0u);
        ctx->mem->write_u32(mutex_va + os_abi::kMutexOffLinkPrev, 0u);
        dequeue_all_from_queue(*ctx, mutex_va + os_abi::kMutexOffQueueHead);
        ++unlocked;
        ++ctx->mutex_unlock_count;
        mutex_va = next_mutex;
    }
    const int32_t base_prio = clamp_priority(ctx->mem->read_s32(thr_va + os_abi::kThrOffBasePriority));
    ctx->mem->write_u32(thr_va + os_abi::kThrOffPriority, static_cast<uint32_t>(base_prio));
    return unlocked;
}

// ============================================================================
// Registration API
// ============================================================================

const OsThreadsSymbolSpec* os_threads_symbol_table(size_t& out_count) noexcept {
    out_count = kSymbolTable.size();
    return kSymbolTable.data();
}

size_t register_os_threads_hooks(DecompDispatchRegistry& reg) {
    return register_unit_subset(reg, std::string_view{});
}

size_t register_os_alarm_hooks(DecompDispatchRegistry& reg) {
    return register_unit_subset(reg, "OSAlarm.o");
}

size_t register_os_context_hooks(DecompDispatchRegistry& reg) {
    return register_unit_subset(reg, "OSContext.o");
}

size_t register_os_message_hooks(DecompDispatchRegistry& reg) {
    return register_unit_subset(reg, "OSMessage.o");
}

size_t register_os_thread_hooks(DecompDispatchRegistry& reg) {
    return register_unit_subset(reg, "OSThread.o");
}

size_t register_os_mutex_hooks(DecompDispatchRegistry& reg) {
    return register_unit_subset(reg, "OSMutex.o");
}

} // namespace vj::decompiled
