#include "decompiled/vj_lift_game_main_loop_fibers.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(x) check((x), #x, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    size_t sym_count = 0u;
    const auto* syms = VjLiftGameMainLoopFibers::verified_symbols(sym_count);
    CHECK(sym_count == 13u);

    for (size_t i = 0u; i < sym_count; ++i) {
        CHECK(reg.register_known_entry_point(syms[i].ppc_va, syms[i].symbol_name));
    }

    // Reject non-entry offset (+4 inside main loop)
    CHECK(reg.register_handler(
              main_loop_fiber_addrs::kMainLoopEntry + 4u,
              "invalid_mid_loop",
              [](void*, uint32_t, uint32_t) -> int32_t { return 0; }) ==
          DispatchRegisterStatus::NonEntryHookRejected);

    const auto reg_res = register_main_loop_fiber_hooks(reg);
    CHECK(reg_res.total_attempted == 13u);
    CHECK(reg_res.registered_count == 13u);
    CHECK(reg_res.failed_count == 0u);

    Memory mem;
    PPCContext cpu{};
    cpu.reset(0x80003100u);
    cpu.lr = 0x80003400u;

    const uint32_t gsys_va = 0x80400000u;
    CHECK(mem.write_u32(abi_anchors::kGSysPtrAddr, gsys_va));
    GSysView gsys = GSysView::resolve_from_globals(mem);
    CHECK(gsys.is_valid());
    CHECK(gsys.set_xfb_front_ptr(0x80700000u));
    CHECK(gsys.set_xfb_back_ptr(0x807A0000u));
    CHECK(gsys.set_xfb_active_draw_ptr(0x807A0000u));

    VjLiftGameMainLoopFibers loop(mem, cpu);
    int32_t rc = -999;

    // Initialize main loop via 0x800E1D58
    CHECK(reg.dispatch(main_loop_fiber_addrs::kMainLoopEntry, &loop, 0u, 0u, rc) && rc == 0);
    CHECK(loop.stats().os_vi_initialized);
    CHECK(loop.stats().subsystems_initialized);
    CHECK(loop.stats().root_fiber_registered);
    CHECK(loop.fibers().size() == 1u);
    CHECK(gsys.viewport_w() == 640u && gsys.viewport_h() == 480u);

    // Step 3 normal frames and check deterministic tick order, frame counter, and XFB ping-pong
    for (uint32_t f = 1u; f <= 3u; ++f) {
        CHECK(loop.step_single_frame(reg) == 0);
        CHECK(gsys.main_loop_frame_counter() == f);
        CHECK(gsys.last_vi_retrace_count() == f);
        CHECK(loop.fibers()[0].tick_count == f);
    }

    const auto& order = loop.stats().last_frame_tick_order;
    CHECK(order.size() == 8u);
    CHECK(order[0] == main_loop_fiber_addrs::kGxFrameBeginViewport);
    CHECK(order[1] == main_loop_fiber_addrs::kDiscAndResetGate);
    CHECK(order[2] == main_loop_fiber_addrs::kFiberSchedulerTick);
    CHECK(order[3] == main_loop_fiber_addrs::kAudioSeqTick);
    CHECK(order[4] == main_loop_fiber_addrs::kSceneRenderCommit);
    CHECK(order[5] == main_loop_fiber_addrs::kDvdAramWorkerPoll);
    CHECK(order[6] == main_loop_fiber_addrs::kPostRenderOverlayCopy);
    CHECK(order[7] == main_loop_fiber_addrs::kXfbSwapAndPresent);
    // After 3 swaps, front & back have swapped an odd number of times
    CHECK(gsys.xfb_front_ptr() == 0x807A0000u);
    CHECK(gsys.xfb_back_ptr() == 0x80700000u);
    CHECK(loop.stats().audio_ticks == 3u && loop.stats().dvd_aram_polls == 3u);

    // Trigger soft-reset via kGSysSoftResetTarget (0x08000000) in g_sys_flags
    CHECK(gsys.set_vfx_active_bitmask(0x00000005u));
    CHECK(gsys.set_display_fade_or_clear_state(2u));
    CHECK(GSysView::write_global_flags(mem, abi_anchors::kGSysSoftResetTarget));
    CHECK(loop.step_single_frame(reg) == 1);
    CHECK(gsys.main_loop_frame_counter() == 4u);
    CHECK(loop.stats().soft_reset_count == 1u);
    CHECK(!loop.stats().soft_reset_pending);
    CHECK(!loop.stats().root_fiber_registered);
    CHECK(loop.fibers().empty());
    CHECK(gsys.vfx_active_bitmask() == 0u);
    CHECK(gsys.display_fade_or_clear_state() == 0u);
    CHECK(!GSysView::is_soft_reset_requested(GSysView::read_global_flags(mem)));

    std::printf("test_lift_game_main_loop_fibers PASSED (%d assertions, %u frames, %u resets)\n",
                g_assertions,
                loop.stats().frames_stepped,
                loop.stats().soft_reset_count);
    return 0;
}
