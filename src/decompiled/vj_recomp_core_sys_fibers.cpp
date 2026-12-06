#include "vj_recomp_core_sys_fibers.hpp"

#include <algorithm>
#include <array>

namespace vj::decompiled {

namespace {

struct HandlerBinding {
    RecompCoreSymbolDesc desc;
    LiftedDispatchFn     fn;
};

constexpr std::array<HandlerBinding, 24u> kCoreBindings{{
    {{recomp_core_addrs::kOSInit,                   "OSInit",                   "recomp_os_init"},              &recomp_os_init},
    {{recomp_core_addrs::kOSInitAlloc,              "OSInitAlloc",              "recomp_os_init_alloc"},        &recomp_os_init_alloc},
    {{recomp_core_addrs::kOSGetArenaHi,             "OSGetArenaHi",             "recomp_os_get_arena_hi"},      &recomp_os_get_arena_hi},
    {{recomp_core_addrs::kOSGetArenaLo,             "OSGetArenaLo",             "recomp_os_get_arena_lo"},      &recomp_os_get_arena_lo},
    {{recomp_core_addrs::kOSSetArenaHi,             "OSSetArenaHi",             "recomp_os_set_arena_hi"},      &recomp_os_set_arena_hi},
    {{recomp_core_addrs::kOSSetArenaLo,             "OSSetArenaLo",             "recomp_os_set_arena_lo"},      &recomp_os_set_arena_lo},
    {{recomp_core_addrs::kOSCreateThread,           "OSCreateThread",           "recomp_os_create_thread"},     &recomp_os_create_thread},
    {{recomp_core_addrs::kOSResumeThread,           "OSResumeThread",           "recomp_os_resume_thread"},     &recomp_os_resume_thread},
    {{recomp_core_addrs::kOSSuspendThread,          "OSSuspendThread",          "recomp_os_suspend_thread"},    &recomp_os_suspend_thread},
    {{recomp_core_addrs::kOSGetTime,                "OSGetTime",                "recomp_os_get_time"},          &recomp_os_get_time},
    {{recomp_core_addrs::kOSGetTick,                "OSGetTick",                "recomp_os_get_tick"},          &recomp_os_get_tick},
    {{recomp_core_addrs::kDVDInit,                  "DVDInit",                  "recomp_dvd_init"},             &recomp_dvd_init},
    {{recomp_core_addrs::kDVDGetCommandBlockStatus, "DVDGetCommandBlockStatus", "recomp_dvd_get_cmd_status"},   &recomp_dvd_get_cmd_status},
    {{recomp_core_addrs::kVIInit,                   "VIInit",                   "recomp_vi_init"},              &recomp_vi_init},
    {{recomp_core_addrs::kVIWaitForRetrace,         "VIWaitForRetrace",         "recomp_vi_wait_for_retrace"},  &recomp_vi_wait_for_retrace},
    {{recomp_core_addrs::kARInit,                   "ARInit",                   "recomp_ar_init"},              &recomp_ar_init},
    {{recomp_core_addrs::kARStartDMA,               "ARStartDMA",               "recomp_ar_start_dma"},         &recomp_ar_start_dma},
    {{recomp_core_addrs::kARQInit,                  "ARQInit",                  "recomp_arq_init"},             &recomp_arq_init},
    {{recomp_core_addrs::kMainLoopEntry,            "sub_800E1D58",             "recomp_main_loop_entry"},      &recomp_main_loop_entry},
    {{recomp_core_addrs::kOsViMemInit,              "sub_800E1E0C",             "recomp_os_vi_mem_init"},       &recomp_os_vi_mem_init},
    {{recomp_core_addrs::kRegisterRootFiber,        "sub_800E39B4",             "recomp_register_root_fiber"},  &recomp_register_root_fiber},
    {{recomp_core_addrs::kFiberSchedulerTick,       "sub_800E389C",             "recomp_fiber_scheduler_tick"}, &recomp_fiber_scheduler_tick},
    {{recomp_core_addrs::kDiscAndResetGate,         "sub_800E529C",             "recomp_disc_and_reset_gate"},  &recomp_disc_and_reset_gate},
    {{recomp_core_addrs::kSoftResetCleanup,         "sub_800E2414",             "recomp_soft_reset_cleanup"},   &recomp_soft_reset_cleanup}
}};

constexpr std::array<RecompCoreSymbolDesc, 24u> kCoreSymbols{{
    kCoreBindings[0].desc,  kCoreBindings[1].desc,  kCoreBindings[2].desc,  kCoreBindings[3].desc,
    kCoreBindings[4].desc,  kCoreBindings[5].desc,  kCoreBindings[6].desc,  kCoreBindings[7].desc,
    kCoreBindings[8].desc,  kCoreBindings[9].desc,  kCoreBindings[10].desc, kCoreBindings[11].desc,
    kCoreBindings[12].desc, kCoreBindings[13].desc, kCoreBindings[14].desc, kCoreBindings[15].desc,
    kCoreBindings[16].desc, kCoreBindings[17].desc, kCoreBindings[18].desc, kCoreBindings[19].desc,
    kCoreBindings[20].desc, kCoreBindings[21].desc, kCoreBindings[22].desc, kCoreBindings[23].desc
}};

RecompCoreSysFibersContext* as_ctx(void* user_ctx) noexcept {
    return static_cast<RecompCoreSysFibersContext*>(user_ctx);
}

void finish_ppc_call(RecompCoreSysFibersContext* ctx, uint32_t ret_r3) noexcept {
    if (ctx != nullptr && ctx->cpu != nullptr) {
        ctx->cpu->r[3] = ret_r3;
        if (ctx->cpu->lr != 0u) {
            ctx->cpu->pc = ctx->cpu->lr;
        }
    }
}

uint32_t resolve_g_sys(RecompCoreSysFibersContext* ctx) noexcept {
    if (ctx == nullptr || ctx->mem == nullptr) {
        return 0u;
    }
    uint32_t ptr = ctx->mem->read_u32(abi_anchors::kGSysPtrAddr);
    if (ptr < vj::runtime::kGcRamBase || ptr >= (vj::runtime::kGcRamBase + vj::runtime::kGcRamSize - 0x2000u)) {
        ptr = ctx->g_sys_default_addr;
        (void)ctx->mem->write_u32(abi_anchors::kGSysPtrAddr, ptr);
    }
    return ptr;
}

} // namespace

void RecompCoreSysFibersContext::reset_runtime_state() noexcept {
    arena_lo           = 0x80340000u;
    arena_hi           = 0x817C0000u;
    aram_stack_top     = 0x00004000u;
    os_initialized     = false;
    alloc_initialized  = false;
    dvd_initialized    = false;
    vi_initialized     = false;
    ar_initialized     = false;
    arq_initialized    = false;
    soft_reset_pending = false;
    vi_retrace_count   = 0u;
    main_loop_ticks    = 0u;
    aram_dma_transfers = 0u;
    aram_dma_bytes     = 0u;
    soft_reset_count   = 0u;
    dvd_cmd_status     = 0;
    threads.clear();
    fibers.clear();
}

int32_t recomp_os_init(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->os_initialized = true;
    if (ctx->cpu != nullptr) {
        ctx->cpu->r[13] = abi_anchors::kR13Sda1Base;
        ctx->cpu->r[2]  = abi_anchors::kR2Sda2Base;
    }
    if (ctx->mem != nullptr) {
        (void)ctx->mem->write_u32(abi_anchors::kGSysFlagsAddr, 0u);
        (void)ctx->mem->write_u32(abi_anchors::kGTitleCtxPtrAddr, abi_anchors::kGTitleCtxBssAddr);
    }
    finish_ppc_call(ctx, 1u);
    return 1;
}

int32_t recomp_os_init_alloc(void* user_ctx, uint32_t arena_start, uint32_t arena_end) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t lo = (arena_start != 0u) ? arena_start : ctx->arena_lo;
    const uint32_t hi = (arena_end != 0u) ? arena_end : ctx->arena_hi;
    if (lo >= hi) {
        finish_ppc_call(ctx, 0u);
        return -1;
    }
    ctx->arena_lo = (lo + 31u) & ~31u;
    ctx->arena_hi = hi & ~31u;
    ctx->alloc_initialized = true;
    finish_ppc_call(ctx, ctx->arena_lo);
    return static_cast<int32_t>(ctx->arena_lo);
}

int32_t recomp_os_get_arena_hi(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    finish_ppc_call(ctx, ctx->arena_hi);
    return static_cast<int32_t>(ctx->arena_hi);
}

int32_t recomp_os_get_arena_lo(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    finish_ppc_call(ctx, ctx->arena_lo);
    return static_cast<int32_t>(ctx->arena_lo);
}

int32_t recomp_os_set_arena_hi(void* user_ctx, uint32_t new_hi, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    if (new_hi > ctx->arena_lo && new_hi <= (vj::runtime::kGcRamBase + vj::runtime::kGcRamSize)) {
        ctx->arena_hi = new_hi & ~31u;
    }
    finish_ppc_call(ctx, ctx->arena_hi);
    return static_cast<int32_t>(ctx->arena_hi);
}

int32_t recomp_os_set_arena_lo(void* user_ctx, uint32_t new_lo, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    if (new_lo >= vj::runtime::kGcRamBase && new_lo < ctx->arena_hi) {
        ctx->arena_lo = (new_lo + 31u) & ~31u;
    }
    finish_ppc_call(ctx, ctx->arena_lo);
    return static_cast<int32_t>(ctx->arena_lo);
}

int32_t recomp_os_create_thread(void* user_ctx, uint32_t thread_va, uint32_t entry_va) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr || thread_va == 0u) return -1;
    RecompThreadRecord rec{};
    rec.thread_va = thread_va;
    rec.entry_va  = entry_va;
    rec.stack_va  = (ctx->cpu != nullptr) ? ctx->cpu->r[6] : 0u;
    rec.priority  = (ctx->cpu != nullptr && ctx->cpu->r[8] != 0u) ? static_cast<int32_t>(ctx->cpu->r[8]) : 16;
    rec.active    = true;
    rec.suspended = true;
    ctx->threads.push_back(rec);
    finish_ppc_call(ctx, 1u);
    return 1;
}

int32_t recomp_os_resume_thread(void* user_ctx, uint32_t thread_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    for (auto& t : ctx->threads) {
        if (t.thread_va == thread_va) {
            t.suspended = false;
            ++t.resume_count;
            if (ctx->cpu != nullptr) {
                ctx->cpu->thread_yield_requested = true;
            }
            finish_ppc_call(ctx, t.resume_count);
            return static_cast<int32_t>(t.resume_count);
        }
    }
    finish_ppc_call(ctx, 0u);
    return 0;
}

int32_t recomp_os_suspend_thread(void* user_ctx, uint32_t thread_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    for (auto& t : ctx->threads) {
        if (t.thread_va == thread_va) {
            t.suspended = true;
            finish_ppc_call(ctx, 1u);
            return 1;
        }
    }
    finish_ppc_call(ctx, 0u);
    return 0;
}

int32_t recomp_os_get_time(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint64_t ticks = (ctx->cpu != nullptr) ? ctx->cpu->tb_ticks : (ctx->vi_retrace_count * ctx->ticks_per_retrace);
    if (ctx->cpu != nullptr) {
        ctx->cpu->r[3] = static_cast<uint32_t>((ticks >> 32u) & 0xFFFFFFFFull);
        ctx->cpu->r[4] = static_cast<uint32_t>(ticks & 0xFFFFFFFFull);
        if (ctx->cpu->lr != 0u) {
            ctx->cpu->pc = ctx->cpu->lr;
        }
    }
    return static_cast<int32_t>(ticks & 0x7FFFFFFFull);
}

int32_t recomp_os_get_tick(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t low_tick = (ctx->cpu != nullptr)
        ? static_cast<uint32_t>(ctx->cpu->tb_ticks & 0xFFFFFFFFull)
        : static_cast<uint32_t>((ctx->vi_retrace_count * ctx->ticks_per_retrace) & 0xFFFFFFFFull);
    finish_ppc_call(ctx, low_tick);
    return static_cast<int32_t>(low_tick);
}

int32_t recomp_dvd_init(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->dvd_initialized = true;
    ctx->dvd_cmd_status  = 0;
    finish_ppc_call(ctx, 1u);
    return 1;
}

int32_t recomp_dvd_get_cmd_status(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    finish_ppc_call(ctx, static_cast<uint32_t>(ctx->dvd_cmd_status));
    return ctx->dvd_cmd_status;
}

int32_t recomp_vi_init(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->vi_initialized = true;
    if (ctx->mem != nullptr) {
        const uint32_t g_sys = resolve_g_sys(ctx);
        (void)ctx->mem->write_u32(g_sys + GSysView::kOffViewportX, 0u);
        (void)ctx->mem->write_u32(g_sys + GSysView::kOffViewportY, 0u);
        (void)ctx->mem->write_u32(g_sys + GSysView::kOffViewportW, 640u);
        (void)ctx->mem->write_u32(g_sys + GSysView::kOffViewportH, 480u);
    }
    finish_ppc_call(ctx, 1u);
    return 1;
}

int32_t recomp_vi_wait_for_retrace(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->vi_retrace_count;
    if (ctx->cpu != nullptr) {
        ctx->cpu->tb_ticks += ctx->ticks_per_retrace;
        ctx->cpu->frame_yield_requested = true;
    }
    if (ctx->mem != nullptr) {
        const uint32_t g_sys = resolve_g_sys(ctx);
        (void)ctx->mem->write_u32(g_sys + GSysView::kOffLastViRetraceCount, ctx->vi_retrace_count);
    }
    finish_ppc_call(ctx, ctx->vi_retrace_count);
    return static_cast<int32_t>(ctx->vi_retrace_count);
}

int32_t recomp_ar_init(void* user_ctx, uint32_t stack_index_addr, uint32_t num_entries) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->ar_initialized = true;
    ctx->aram_stack_top = 0x00004000u + (num_entries * 0x100u);
    if (ctx->mem != nullptr && stack_index_addr >= vj::runtime::kGcRamBase &&
        ctx->mem->is_valid_range(stack_index_addr, 4u)) {
        (void)ctx->mem->write_u32(stack_index_addr, ctx->aram_stack_top);
    }
    finish_ppc_call(ctx, ctx->aram_stack_top);
    return static_cast<int32_t>(ctx->aram_stack_top);
}

int32_t recomp_ar_start_dma(void* user_ctx, uint32_t direction, uint32_t length_bytes) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t len = (length_bytes + 31u) & ~31u;
    if (ctx->mem != nullptr && ctx->cpu != nullptr && len > 0u) {
        const uint32_t main_addr = ctx->cpu->r[4];
        const uint32_t aram_off  = ctx->cpu->r[5];
        const uint32_t aram_va   = vj::runtime::kGcAramBase | (aram_off & (vj::runtime::kGcAramSize - 1u));
        if (ctx->mem->is_valid_range(main_addr, len) && ctx->mem->is_valid_range(aram_va, len)) {
            std::vector<uint8_t> tmp(len, 0u);
            if (direction == 0u) { // MRAM -> ARAM
                (void)ctx->mem->read_bytes(main_addr, tmp.data(), len);
                (void)ctx->mem->write_bytes(aram_va, tmp.data(), len);
            } else { // ARAM -> MRAM
                (void)ctx->mem->read_bytes(aram_va, tmp.data(), len);
                (void)ctx->mem->write_bytes(main_addr, tmp.data(), len);
            }
        }
    }
    ++ctx->aram_dma_transfers;
    ctx->aram_dma_bytes += len;
    finish_ppc_call(ctx, len);
    return static_cast<int32_t>(len);
}

int32_t recomp_arq_init(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ctx->arq_initialized = true;
    finish_ppc_call(ctx, 1u);
    return 1;
}

int32_t recomp_main_loop_entry(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->main_loop_ticks;
    if (ctx->mem != nullptr) {
        const uint32_t g_sys = resolve_g_sys(ctx);
        (void)ctx->mem->write_u32(g_sys + GSysView::kOffMainLoopFrameCounter, ctx->main_loop_ticks);
    }
    finish_ppc_call(ctx, ctx->main_loop_ticks);
    return static_cast<int32_t>(ctx->main_loop_ticks);
}

int32_t recomp_os_vi_mem_init(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    (void)recomp_os_init(user_ctx, 0u, 0u);
    (void)recomp_vi_init(user_ctx, 0u, 0u);
    (void)recomp_os_init_alloc(user_ctx, ctx->arena_lo, ctx->arena_hi);
    finish_ppc_call(ctx, 1u);
    return 1;
}

int32_t recomp_register_root_fiber(void* user_ctx, uint32_t entry_va, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    const uint32_t target_entry = (entry_va != 0u) ? entry_va : 0x800E20A8u;
    RecompFiberRecord fib{};
    fib.fiber_id   = static_cast<uint32_t>(ctx->fibers.size() + 1u);
    fib.entry_va   = target_entry;
    fib.tick_count = 0u;
    fib.active     = true;
    ctx->fibers.push_back(fib);
    finish_ppc_call(ctx, fib.fiber_id);
    return static_cast<int32_t>(fib.fiber_id);
}

int32_t recomp_fiber_scheduler_tick(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    uint32_t ticked = 0u;
    for (auto& fib : ctx->fibers) {
        if (fib.active) {
            ++fib.tick_count;
            ++ticked;
        }
    }
    finish_ppc_call(ctx, ticked);
    return static_cast<int32_t>(ticked);
}

int32_t recomp_disc_and_reset_gate(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    bool reset_req = false;
    if (ctx->mem != nullptr) {
        const uint32_t flags = ctx->mem->read_u32(abi_anchors::kGSysFlagsAddr);
        reset_req = ((flags & abi_anchors::kGSysSoftResetMask) == abi_anchors::kGSysSoftResetTarget);
    }
    ctx->soft_reset_pending = reset_req;
    finish_ppc_call(ctx, reset_req ? 1u : 0u);
    return reset_req ? 1 : 0;
}

int32_t recomp_soft_reset_cleanup(void* user_ctx, uint32_t, uint32_t) noexcept {
    auto* ctx = as_ctx(user_ctx);
    if (ctx == nullptr) return -1;
    ++ctx->soft_reset_count;
    ctx->soft_reset_pending = false;
    ctx->fibers.clear();
    if (ctx->mem != nullptr) {
        const uint32_t flags = ctx->mem->read_u32(abi_anchors::kGSysFlagsAddr);
        (void)ctx->mem->write_u32(abi_anchors::kGSysFlagsAddr, flags & ~abi_anchors::kGSysSoftResetMask);
        // Reset title FSM major/sub state bytes at verified g_title_ctx_bss_addr (0x8030C9A0)
        (void)ctx->mem->write_u32(abi_anchors::kGTitleCtxBssAddr, 0u);
    }
    finish_ppc_call(ctx, ctx->soft_reset_count);
    return static_cast<int32_t>(ctx->soft_reset_count);
}

const RecompCoreSymbolDesc* recomp_core_sys_fibers_table(size_t& out_count) noexcept {
    out_count = kCoreSymbols.size();
    return kCoreSymbols.data();
}

RecompCoreRegistrationSummary register_recomp_core_sys_fibers(
    DecompDispatchRegistry& reg,
    const std::filesystem::path& symbols_json_path
) {
    RecompCoreRegistrationSummary summary{};
    reg.configure_text_bounds(recomp_core_addrs::kTextStart, recomp_core_addrs::kTextEnd);

    if (!symbols_json_path.empty()) {
        size_t loaded = 0u;
        if (reg.load_symbol_manifest_file(symbols_json_path, loaded)) {
            summary.manifest_loaded = true;
            summary.symbols_loaded  = loaded;
        }
    }

    if (!summary.manifest_loaded) {
        for (const auto& entry : kCoreBindings) {
            if (reg.register_known_entry_point(entry.desc.ppc_va, entry.desc.symbol_name)) {
                ++summary.symbols_loaded;
            }
        }
    }

    for (const auto& entry : kCoreBindings) {
        const auto st = reg.register_handler(entry.desc.ppc_va, entry.desc.handler_label, entry.fn, true);
        if (st == DispatchRegisterStatus::Ok) {
            ++summary.handlers_registered;
        } else {
            ++summary.handlers_failed;
        }
    }

    const auto audit = reg.audit_report();
    summary.rejected_non_entry   = audit.rejected_non_entry;
    summary.rejected_out_of_text = audit.rejected_out_of_text;
    return summary;
}

} // namespace vj::decompiled
