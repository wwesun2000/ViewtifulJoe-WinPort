#include "decompiled/vj_lift_game_main_loop_fibers.hpp"

namespace vj::decompiled {

namespace {

inline VjLiftGameMainLoopFibers* unwrap_loop(void* user_ctx) noexcept {
    return static_cast<VjLiftGameMainLoopFibers*>(user_ctx);
}

int32_t d_main_loop_entry(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_main_loop_entry() : -1;
}

int32_t d_os_vi_mem_init(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_os_vi_mem_init() : -1;
}

int32_t d_subsystem_init(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_subsystem_init() : -1;
}

int32_t d_register_root_fiber(void* ctx, uint32_t arg0, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_register_root_fiber(arg0) : -1;
}

int32_t d_gx_frame_begin(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_gx_frame_begin_viewport() : -1;
}

int32_t d_disc_reset_gate(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_disc_and_reset_gate() : -1;
}

int32_t d_fiber_tick(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_fiber_scheduler_tick() : -1;
}

int32_t d_audio_seq_tick(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_audio_seq_tick() : -1;
}

int32_t d_scene_render_commit(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_scene_render_commit() : -1;
}

int32_t d_dvd_aram_poll(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_dvd_aram_worker_poll() : -1;
}

int32_t d_post_render_overlay(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_post_render_overlay_copy() : -1;
}

int32_t d_xfb_swap(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_xfb_swap_and_present() : -1;
}

int32_t d_soft_reset_cleanup(void* ctx, uint32_t, uint32_t) noexcept {
    auto* loop = unwrap_loop(ctx);
    return loop ? loop->on_soft_reset_cleanup() : -1;
}

struct HookBinding {
    uint32_t         ppc_va;
    const char*      symbol_name;
    LiftedDispatchFn fn;
};

constexpr HookBinding kBindings[] = {
    { main_loop_fiber_addrs::kMainLoopEntry,         "sub_800E1D58", &d_main_loop_entry },
    { main_loop_fiber_addrs::kOsViMemInit,           "sub_800E1E0C", &d_os_vi_mem_init },
    { main_loop_fiber_addrs::kSubsystemInit,         "sub_800E53F0", &d_subsystem_init },
    { main_loop_fiber_addrs::kRegisterRootFiber,     "sub_800E39B4", &d_register_root_fiber },
    { main_loop_fiber_addrs::kGxFrameBeginViewport,  "sub_800E272C", &d_gx_frame_begin },
    { main_loop_fiber_addrs::kDiscAndResetGate,      "sub_800E529C", &d_disc_reset_gate },
    { main_loop_fiber_addrs::kFiberSchedulerTick,    "sub_800E389C", &d_fiber_tick },
    { main_loop_fiber_addrs::kSceneRenderCommit,     "sub_800E28E8", &d_scene_render_commit },
    { main_loop_fiber_addrs::kPostRenderOverlayCopy, "sub_800E2960", &d_post_render_overlay },
    { main_loop_fiber_addrs::kXfbSwapAndPresent,     "sub_800E21D4", &d_xfb_swap },
    { main_loop_fiber_addrs::kSoftResetCleanup,      "sub_800E2414", &d_soft_reset_cleanup },
    { main_loop_fiber_addrs::kDvdAramWorkerPoll,     "sub_8000B480", &d_dvd_aram_poll },
    { main_loop_fiber_addrs::kAudioSeqTick,          "sub_80122FC0", &d_audio_seq_tick },
};

constexpr MainLoopFiberVerifiedSymbolEntry kVerifiedTable[] = {
    { main_loop_fiber_addrs::kMainLoopEntry,         "sub_800E1D58" },
    { main_loop_fiber_addrs::kOsViMemInit,           "sub_800E1E0C" },
    { main_loop_fiber_addrs::kSubsystemInit,         "sub_800E53F0" },
    { main_loop_fiber_addrs::kRegisterRootFiber,     "sub_800E39B4" },
    { main_loop_fiber_addrs::kGxFrameBeginViewport,  "sub_800E272C" },
    { main_loop_fiber_addrs::kDiscAndResetGate,      "sub_800E529C" },
    { main_loop_fiber_addrs::kFiberSchedulerTick,    "sub_800E389C" },
    { main_loop_fiber_addrs::kSceneRenderCommit,     "sub_800E28E8" },
    { main_loop_fiber_addrs::kPostRenderOverlayCopy, "sub_800E2960" },
    { main_loop_fiber_addrs::kXfbSwapAndPresent,     "sub_800E21D4" },
    { main_loop_fiber_addrs::kSoftResetCleanup,      "sub_800E2414" },
    { main_loop_fiber_addrs::kDvdAramWorkerPoll,     "sub_8000B480" },
    { main_loop_fiber_addrs::kAudioSeqTick,          "sub_80122FC0" },
};

constexpr uint32_t kDeterministicFramePipeline[] = {
    main_loop_fiber_addrs::kGxFrameBeginViewport,
    main_loop_fiber_addrs::kDiscAndResetGate,
    main_loop_fiber_addrs::kFiberSchedulerTick,
    main_loop_fiber_addrs::kAudioSeqTick,
    main_loop_fiber_addrs::kSceneRenderCommit,
    main_loop_fiber_addrs::kDvdAramWorkerPoll,
    main_loop_fiber_addrs::kPostRenderOverlayCopy,
    main_loop_fiber_addrs::kXfbSwapAndPresent,
};

} // namespace

VjLiftGameMainLoopFibers::VjLiftGameMainLoopFibers(
    vj::runtime::Memory& mem,
    vj::runtime::PPCContext& cpu) noexcept
    : mem_(&mem), cpu_(&cpu) {}

void VjLiftGameMainLoopFibers::reset_state() noexcept {
    stats_ = MainLoopRuntimeStats{};
    fibers_.clear();
    next_fiber_id_ = 1u;
}

MainLoopFiberRegistrationResult VjLiftGameMainLoopFibers::register_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override) {
    MainLoopFiberRegistrationResult res{};
    for (const auto& b : kBindings) {
        ++res.total_attempted;
        const DispatchRegisterStatus st = reg.register_handler(b.ppc_va, b.symbol_name, b.fn, allow_override);
        if (st == DispatchRegisterStatus::Ok) {
            ++res.registered_count;
        } else {
            ++res.failed_count;
        }
    }
    return res;
}

const MainLoopFiberVerifiedSymbolEntry* VjLiftGameMainLoopFibers::verified_symbols(
    size_t& out_count) noexcept {
    out_count = sizeof(kVerifiedTable) / sizeof(kVerifiedTable[0]);
    return kVerifiedTable;
}

void VjLiftGameMainLoopFibers::complete_ppc_return() noexcept {
    if (cpu_) {
        cpu_->pc = cpu_->lr & 0xFFFFFFFCu;
    }
}

int32_t VjLiftGameMainLoopFibers::on_main_loop_entry() noexcept {
    if (!mem_ || !cpu_) return -1;
    if (!stats_.os_vi_initialized) {
        (void)on_os_vi_mem_init();
    }
    if (!stats_.subsystems_initialized) {
        (void)on_subsystem_init();
    }
    if (!stats_.root_fiber_registered) {
        (void)on_register_root_fiber(main_loop_fiber_addrs::kMainLoopEntry);
    }
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_os_vi_mem_init() noexcept {
    if (!mem_ || !cpu_) return -1;
    GSysView gsys = GSysView::resolve_from_globals(*mem_);
    if (gsys.is_valid()) {
        gsys.set_viewport(0u, 0u, 640u, 480u);
        gsys.set_main_loop_frame_counter(0u);
        gsys.set_last_vi_retrace_count(0u);
    }
    stats_.os_vi_initialized = true;
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_subsystem_init() noexcept {
    if (!mem_ || !cpu_) return -1;
    stats_.subsystems_initialized = true;
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_register_root_fiber(uint32_t entry_va) noexcept {
    if (!mem_ || !cpu_) return -1;
    const uint32_t resolved_entry = (entry_va != 0u) ? entry_va : cpu_->r[3];
    LiftedFiberSlot slot{};
    slot.fiber_id = next_fiber_id_++;
    slot.entry_va = resolved_entry;
    slot.tick_count = 0u;
    slot.active = true;
    fibers_.push_back(slot);
    stats_.root_fiber_registered = true;
    cpu_->r[3] = slot.fiber_id;
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_gx_frame_begin_viewport() noexcept {
    if (!mem_ || !cpu_) return -1;
    GSysView gsys = GSysView::resolve_from_globals(*mem_);
    if (gsys.is_valid() && gsys.viewport_w() == 0u) {
        gsys.set_viewport(0u, 0u, 640u, 480u);
    }
    stats_.last_frame_tick_order.push_back(main_loop_fiber_addrs::kGxFrameBeginViewport);
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_disc_and_reset_gate() noexcept {
    if (!mem_ || !cpu_) return -1;
    const uint32_t flags = GSysView::read_global_flags(*mem_);
    stats_.soft_reset_pending = GSysView::is_soft_reset_requested(flags);
    stats_.last_frame_tick_order.push_back(main_loop_fiber_addrs::kDiscAndResetGate);
    cpu_->r[3] = stats_.soft_reset_pending ? 1u : 0u;
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_fiber_scheduler_tick() noexcept {
    if (!mem_ || !cpu_) return -1;
    for (auto& f : fibers_) {
        if (f.active) {
            ++f.tick_count;
        }
    }
    stats_.last_frame_tick_order.push_back(main_loop_fiber_addrs::kFiberSchedulerTick);
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_audio_seq_tick() noexcept {
    if (!mem_ || !cpu_) return -1;
    ++stats_.audio_ticks;
    stats_.last_frame_tick_order.push_back(main_loop_fiber_addrs::kAudioSeqTick);
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_scene_render_commit() noexcept {
    if (!mem_ || !cpu_) return -1;
    stats_.last_frame_tick_order.push_back(main_loop_fiber_addrs::kSceneRenderCommit);
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_dvd_aram_worker_poll() noexcept {
    if (!mem_ || !cpu_) return -1;
    ++stats_.dvd_aram_polls;
    stats_.last_frame_tick_order.push_back(main_loop_fiber_addrs::kDvdAramWorkerPoll);
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_post_render_overlay_copy() noexcept {
    if (!mem_ || !cpu_) return -1;
    stats_.last_frame_tick_order.push_back(main_loop_fiber_addrs::kPostRenderOverlayCopy);
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_xfb_swap_and_present() noexcept {
    if (!mem_ || !cpu_) return -1;
    GSysView gsys = GSysView::resolve_from_globals(*mem_);
    if (gsys.is_valid()) {
        const uint32_t front = gsys.xfb_front_ptr();
        const uint32_t back  = gsys.xfb_back_ptr();
        if (front != 0u && back != 0u) {
            gsys.set_xfb_front_ptr(back);
            gsys.set_xfb_back_ptr(front);
            gsys.set_xfb_active_draw_ptr(front);
        }
        gsys.set_last_vi_retrace_count(gsys.last_vi_retrace_count() + 1u);
    }
    ++stats_.xfb_swaps;
    stats_.last_frame_tick_order.push_back(main_loop_fiber_addrs::kXfbSwapAndPresent);
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::on_soft_reset_cleanup() noexcept {
    if (!mem_ || !cpu_) return -1;
    // Clear active fibers, reset display fade, and clear soft-reset flag bits.
    fibers_.clear();
    stats_.root_fiber_registered = false;
    stats_.soft_reset_pending = false;
    ++stats_.soft_reset_count;

    GSysView gsys = GSysView::resolve_from_globals(*mem_);
    if (gsys.is_valid()) {
        gsys.set_display_fade_or_clear_state(0u);
        gsys.set_vfx_active_bitmask(0u);
    }
    const uint32_t flags = GSysView::read_global_flags(*mem_);
    (void)GSysView::write_global_flags(*mem_, flags & ~abi_anchors::kGSysSoftResetMask);
    complete_ppc_return();
    return 0;
}

int32_t VjLiftGameMainLoopFibers::step_single_frame(DecompDispatchRegistry& reg) noexcept {
    if (!mem_ || !cpu_) return -1;
    stats_.last_frame_tick_order.clear();

    int32_t rc = 0;
    for (uint32_t stage_va : kDeterministicFramePipeline) {
        if (!reg.dispatch(stage_va, this, 0u, 0u, rc) || rc != 0) {
            return -2;
        }
    }

    // Increment g_sys+0xB4 main_loop_frame_counter deterministically once per frame
    GSysView gsys = GSysView::resolve_from_globals(*mem_);
    if (gsys.is_valid()) {
        gsys.set_main_loop_frame_counter(gsys.main_loop_frame_counter() + 1u);
    }
    ++stats_.frames_stepped;

    // Check kGSysSoftResetMask -> trigger verified cleanup hook 0x800E2414
    if (stats_.soft_reset_pending) {
        if (!reg.dispatch(main_loop_fiber_addrs::kSoftResetCleanup, this, 0u, 0u, rc) || rc != 0) {
            return -3;
        }
        return 1; // Signifies soft-reset cleanup performed
    }
    return 0;
}

MainLoopFiberRegistrationResult register_main_loop_fiber_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override) {
    return VjLiftGameMainLoopFibers::register_hooks(reg, allow_override);
}

} // namespace vj::decompiled
