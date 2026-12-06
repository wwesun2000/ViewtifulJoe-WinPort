#include "decompiled/vj_lift_sdk_gx_core.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(cond) check((cond), #cond, __LINE__)

int32_t dummy_handler(void*, uint32_t, uint32_t) { return 0; }

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::decompiled::gx_core_anchors;

    constexpr uint32_t kTextStart = 0x80003100u;
    constexpr uint32_t kTextEnd   = 0x801F6760u;

    DecompDispatchRegistry reg(kTextStart, kTextEnd);
    CHECK(register_gx_core_known_entries(reg) == 54u);

    CHECK(reg.register_handler(kGxInitVa + 4u, "non_entry", &dummy_handler) == DispatchRegisterStatus::NonEntryHookRejected);
    CHECK(reg.register_handler(kGxDrawDoneVa + 2u, "unaligned", &dummy_handler) == DispatchRegisterStatus::UnalignedAddress);
    CHECK(reg.register_handler(kGxCopyDispVa, "null_fn", nullptr) == DispatchRegisterStatus::NullHandler);

    CHECK(register_gx_core_hooks(reg) == 54u);
    CHECK(reg.audit_report().registered_handler_count == 54u);

    vj::runtime::Memory mem;
    vj::runtime::PPCContext ppc;
    ppc.reset(kGxInitVa);
    GxCoreLiftContext ctx{&ppc, &mem, {}};

    auto call = [&](uint32_t va) {
        ppc.lr = kGxInitVa;
        int32_t rc = -99;
        CHECK(reg.dispatch(va, &ctx, 0u, 0u, rc));
        CHECK(rc == 0);
        CHECK(ppc.pc == kGxInitVa);
    };

    const uint32_t fifo_buf = vj::runtime::kGcRamBase + 0x00600000u;
    const uint32_t custom_fifo = vj::runtime::kGcRamBase + 0x00680000u;
    const uint32_t xfb_va = vj::runtime::kGcRamBase + 0x00700000u;
    const uint32_t tex_va = vj::runtime::kGcRamBase + 0x00780000u;

    // 1. GXInit.o
    ppc.r[3] = fifo_buf;
    ppc.r[4] = 0x40000u;
    call(kGxInitVa);
    const uint32_t default_fifo = ppc.r[3];
    CHECK(ctx.state.gx_initialized);
    CHECK(mem.read_u32(default_fifo + GxFifoObjLayout::kOffBase) == fifo_buf);
    CHECK(mem.read_u32(default_fifo + GxFifoObjLayout::kOffSize) == 0x40000u);
    call(kGxInitGxVa);

    // 2. GXFifo.o
    ppc.r[3] = custom_fifo; ppc.r[4] = fifo_buf; ppc.r[5] = 0x20000u;
    call(kGxInitFifoBaseVa);
    CHECK(mem.read_u32(custom_fifo + GxFifoObjLayout::kOffSize) == 0x20000u);

    ppc.r[3] = custom_fifo; ppc.r[4] = fifo_buf; ppc.r[5] = fifo_buf + 0x100u;
    call(kGxInitFifoPtrsVa);
    CHECK(mem.read_u32(custom_fifo + GxFifoObjLayout::kOffCount) == 0x100u);

    ppc.r[3] = custom_fifo; ppc.r[4] = 0x1C000u; ppc.r[5] = 0x10000u;
    call(kGxInitFifoLimitsVa);
    CHECK(mem.read_u32(custom_fifo + GxFifoObjLayout::kOffHiWater) == 0x1C000u);

    ppc.r[3] = custom_fifo; call(kGxSetCpuFifoVa);
    ppc.r[3] = custom_fifo; call(kGxSetGpFifoVa);
    CHECK(ctx.state.fifo_linked);
    call(kGxGetCpuFifoVa); CHECK(ppc.r[3] == custom_fifo);
    call(kGxGetGpFifoVa);  CHECK(ppc.r[3] == custom_fifo);

    call(kGxCleanGpFifoVa);
    CHECK(mem.read_u32(custom_fifo + GxFifoObjLayout::kOffCount) == 0u);

    ppc.r[3] = kGxCpInterruptHandlerVa; call(kGxSetBreakPtCallbackVa);
    call(kGxFifoInitVa);
    call(kGxFifoReadDisableVa); CHECK(!ctx.state.fifo_read_enabled);
    call(kGxFifoReadEnableVa);  CHECK(ctx.state.fifo_read_enabled);
    ppc.r[3] = 0u; call(kGxFifoLinkVa); CHECK(!ctx.state.fifo_linked);
    ppc.r[3] = 1u; ppc.r[4] = 1u; call(kGxWriteFifoIntEnableVa);
    CHECK(ctx.state.fifo_hi_int_enabled && ctx.state.fifo_lo_int_enabled);
    ppc.r[3] = 1u; ppc.r[4] = 0u; call(kGxWriteFifoIntResetVa);
    CHECK(!ctx.state.fifo_hi_int_enabled && ctx.state.fifo_lo_int_enabled);
    ppc.r[3] = vj::runtime::kGcRamBase + 0x00800000u; call(kGxSetCurrentGxThreadVa);
    call(kGxCpInterruptHandlerVa); CHECK(ppc.r[3] == 1u);

    // 3. GXMisc.o
    ppc.r[3] = 1u; ppc.r[4] = 42u; call(kGxSetMiscVa);
    CHECK(ctx.state.misc_value == 42u);
    call(kGxFlushVa);
    call(kGxAbortVa);
    call(kGxAbortFrameVa);
    call(kGxDrawDoneVa);
    call(kGxPixModeSyncVa);
    CHECK(ctx.state.draw_done_count == 1u);
    CHECK(ctx.state.abort_count == 2u);

    ppc.r[3] = 4u; ppc.r[4] = 0x80u; call(kGxPokeAlphaModeVa);
    ppc.r[3] = 2u; call(kGxPokeAlphaReadVa);
    ppc.r[3] = 1u; call(kGxPokeAlphaUpdateVa);
    ppc.r[3] = 1u; ppc.r[4] = 4u; ppc.r[5] = 5u; ppc.r[6] = 3u; call(kGxPokeBlendModeVa);
    ppc.r[3] = 1u; call(kGxPokeColorUpdateVa);
    ppc.r[3] = 1u; ppc.r[4] = 0xFFu; call(kGxPokeDstAlphaVa);
    ppc.r[3] = 1u; call(kGxPokeDitherVa);
    ppc.r[3] = 1u; ppc.r[4] = 3u; ppc.r[5] = 1u; call(kGxPokeZModeVa);
    CHECK(ctx.state.poke_alpha_ref == 0x80u);
    CHECK(ctx.state.poke_z_update);

    ppc.r[3] = kGxTokenInterruptHandlerVa; call(kGxSetDrawSyncCallbackVa);
    ppc.r[3] = kGxFinishInterruptHandlerVa; call(kGxSetDrawDoneCallbackVa);
    call(kGxTokenInterruptHandlerVa);
    call(kGxFinishInterruptHandlerVa);
    call(kGxPeInitVa);

    // 4. GXPerf.o / GXStubs.o
    call(kGxClearGpMetricVa);
    CHECK(ppc.r[3] == 1u);
    ppc.f[1] = 0.0; ppc.f[2] = 1.0; call(kGxSetRangeVa);

    // 5. GXFrameBuf.o
    ppc.r[3] = 0u; ppc.r[4] = 0u; ppc.r[5] = 640u; ppc.r[6] = 448u; call(kGxSetDispCopySrcVa);
    ppc.r[3] = 640u; ppc.r[4] = 448u; call(kGxSetDispCopyDstVa);
    ppc.r[3] = 0u; call(kGxSetDispCopyFrame2FieldVa);
    ppc.r[3] = 3u; call(kGxSetCopyClampVa);
    ppc.f[1] = 1.0; call(kGxSetDispCopyYScaleVa);
    CHECK(ppc.r[3] == 448u);

    ppc.r[3] = 0x112233FFu; ppc.r[4] = 0x00FFFFFFu; call(kGxSetCopyClearVa);
    ppc.r[3] = 0u; ppc.r[4] = 0u; ppc.r[5] = 1u; ppc.r[6] = 0u; call(kGxSetCopyFilterVa);
    ppc.r[3] = 1u; call(kGxSetDispCopyGammaVa);
    ppc.r[3] = xfb_va; ppc.r[4] = 1u; call(kGxCopyDispVa);
    CHECK(mem.read_u32(xfb_va) == 0x112233FFu);

    ppc.r[3] = 0u; ppc.r[4] = 0u; ppc.r[5] = 256u; ppc.r[6] = 128u; call(kGxSetTexCopySrcVa);
    ppc.r[3] = 256u; ppc.r[4] = 128u; ppc.r[5] = 6u; ppc.r[6] = 0u; call(kGxSetTexCopyDstVa);
    ppc.r[3] = tex_va; ppc.r[4] = 0u; call(kGxCopyTexVa);
    CHECK(mem.read_u32(tex_va) == ((256u << 16u) | 128u));

    call(kGxClearBoundingBoxVa);
    CHECK(ppc.r[3] == 1u);

    call(kGxShutdownVa);
    CHECK(!ctx.state.gx_initialized);

    std::printf("test_lift_sdk_gx_core PASSED (%d assertions)\n", g_assertions);
    return 0;
}
