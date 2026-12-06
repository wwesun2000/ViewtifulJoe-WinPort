#include "decompiled/vj_lift_sdk_ax_audio.hpp"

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
    using namespace vj::decompiled::ax_audio_anchors;

    constexpr uint32_t kTextStart = 0x80003100u;
    constexpr uint32_t kTextEnd   = 0x801F6760u;

    DecompDispatchRegistry reg(kTextStart, kTextEnd);
    const size_t known = register_ax_audio_known_entries(reg);
    CHECK(known == 73u);

    // Reject non-entry offset (+4 inside AXInit) and unaligned offset (+2)
    CHECK(reg.register_handler(kAxInitVa + 4u, "non_entry", &dummy_handler) == DispatchRegisterStatus::NonEntryHookRejected);
    CHECK(reg.register_handler(kAxInitVa + 2u, "unaligned", &dummy_handler) == DispatchRegisterStatus::UnalignedAddress);
    CHECK(reg.register_handler(kAxInitVa, "null_fn", nullptr) == DispatchRegisterStatus::NullHandler);

    const size_t registered = register_ax_audio_hooks(reg);
    CHECK(registered == 73u);
    CHECK(reg.audit_report().registered_handler_count == 73u);
    CHECK(reg.audit_report().rejected_non_entry == 1u);

    vj::runtime::Memory mem;
    vj::runtime::PPCContext ppc;
    ppc.reset(kAxInitVa);
    AxAudioLiftContext ctx{&ppc, &mem, {}};

    auto call = [&](uint32_t va) {
        ppc.lr = kAxInitVa;
        int32_t rc = -99;
        const bool ok = reg.dispatch(va, &ctx, 0u, 0u, rc);
        CHECK(ok);
        CHECK(rc == 0);
        CHECK(ppc.pc == kAxInitVa);
    };

    // 1. AXInit
    call(kAxInitVa);
    CHECK(ctx.state.ax_initialized);
    CHECK(ctx.state.alloc_initialized);
    CHECK(ctx.state.aux_initialized);
    CHECK(ctx.state.cl_initialized);
    CHECK(ctx.state.out_initialized);
    CHECK(ctx.state.spb_initialized);
    CHECK(ctx.state.vpb_initialized);

    // 2. AXAlloc: acquire, priority change, callback stack, free
    ppc.r[3] = 16u;
    ppc.r[4] = kAxOutNewFrameVa;
    ppc.r[5] = 0x12345678u;
    call(kAxAcquireVoiceVa);
    const uint32_t vpb0 = ppc.r[3];
    CHECK(vpb0 != 0u);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffPriority) == 16u);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffCallback) == kAxOutNewFrameVa);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffUserContext) == 0x12345678u);

    ppc.r[3] = 16u;
    call(kAxGetStackHeadVa);
    CHECK(ppc.r[3] == vpb0);

    ppc.r[3] = vpb0;
    ppc.r[4] = 24u;
    call(kAxSetVoicePriorityVa);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffPriority) == 24u);
    ppc.r[3] = 24u;
    call(kAxGetStackHeadVa);
    CHECK(ppc.r[3] == vpb0);

    // Push/Pop/Service callback stack
    ppc.r[3] = vpb0;
    call(kAxPushCallbackStackVa);
    call(kAxPopCallbackStackVa);
    CHECK(ppc.r[3] == vpb0);
    ppc.r[3] = vpb0;
    call(kAxPushCallbackStackVa);
    call(kAxServiceCallbackStackVa);
    CHECK(ppc.r[3] == 1u);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffCallback) == 0u);

    // 3. AXVPB: voice state, type, src, itd, addr, adpcm, loop, sync
    ppc.r[3] = vpb0;
    ppc.r[4] = 1u;
    call(kAxSetVoiceStateVa);
    call(kAxGetNumVoicesVa);
    CHECK(ppc.r[3] == 1u);

    ppc.r[3] = vpb0;
    ppc.r[4] = 2u;
    call(kAxSetVoiceSrcTypeVa);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffSrcType) == 2u);

    ppc.r[3] = vpb0;
    ppc.r[4] = 1u;
    call(kAxSetVoiceTypeVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffVoiceType) == 1u);

    ppc.r[3] = vpb0;
    call(kAxSetVoiceItdOnVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffItdFlag) == 1u);

    ppc.r[3] = vpb0;
    ppc.r[4] = 0x0010u;
    ppc.r[5] = 0x0020u;
    call(kAxSetVoiceItdTargetVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffItdTargetL) == 0x0010u);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffItdTargetR) == 0x0020u);

    const uint32_t scratch_va = vj::runtime::kGcRamBase + 0x00500000u;
    mem.write_u16(scratch_va + 0x00u, 1u);
    mem.write_u16(scratch_va + 0x02u, 0x000Au);
    mem.write_u32(scratch_va + 0x04u, 0x00001000u);
    mem.write_u32(scratch_va + 0x08u, 0x00004000u);
    mem.write_u32(scratch_va + 0x0Cu, 0x00001020u);
    ppc.r[3] = vpb0;
    ppc.r[4] = scratch_va;
    call(kAxSetVoiceAddrVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffLoopFlag) == 1u);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffLoopAddr) == 0x00001000u);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffEndAddr) == 0x00004000u);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffCurrentAddr) == 0x00001020u);

    ppc.r[3] = vpb0;
    ppc.r[4] = 0u;
    call(kAxSetVoiceLoopVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffLoopFlag) == 0u);

    ppc.r[3] = vpb0;
    ppc.r[4] = 0x00002000u;
    call(kAxSetVoiceLoopAddrVa);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffLoopAddr) == 0x00002000u);

    ppc.r[3] = vpb0;
    ppc.r[4] = 0x00008000u;
    call(kAxSetVoiceEndAddrVa);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffEndAddr) == 0x00008000u);

    mem.write_u16(scratch_va + 0x40u, 0x1234u);
    ppc.r[3] = vpb0;
    ppc.r[4] = scratch_va + 0x40u;
    call(kAxSetVoiceAdpcmVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffAdpcm) == 0x1234u);

    mem.write_u16(scratch_va + 0x80u, 0x0002u);
    mem.write_u16(scratch_va + 0x82u, 0x8000u);
    ppc.r[3] = vpb0;
    ppc.r[4] = scratch_va + 0x80u;
    call(kAxSetVoiceSrcVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffSrcRatioHi) == 2u);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffSrcRatioLo) == 0x8000u);

    ppc.r[3] = vpb0;
    ppc.f[1] = 1.5;
    call(kAxSetVoiceSrcRatioVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffSrcRatioHi) == 1u);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffSrcRatioLo) == 0x8000u);

    mem.write_u16(scratch_va + 0x90u, 0x55AAu);
    ppc.r[3] = vpb0;
    ppc.r[4] = scratch_va + 0x90u;
    call(kAxSetVoiceAdpcmLoopVa);
    CHECK(mem.read_u16(vpb0 + AxVpbLayout::kOffAdpcmLoop) == 0x55AAu);

    ppc.r[3] = vpb0;
    call(kAxServiceVpbVa);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffSync) == 0u);
    call(kAxGetPbsVa);
    CHECK(ppc.r[3] == vj::runtime::kGcRamBase + kAxPbPoolOff);

    ppc.r[3] = vpb0;
    call(kAxSetPbDefaultVa);
    call(kAxSyncPbsVa);
    CHECK(ppc.r[3] >= 1u);

    // 4. AXAux: buffer getters + ring advance
    call(kAxGetAuxAInputVa);
    const uint32_t aux_a_0 = ppc.r[3];
    call(kAxGetAuxAInputDpl2Va);
    CHECK(ppc.r[3] != aux_a_0);
    call(kAxGetAuxAOutputVa);
    CHECK(ppc.r[3] != 0u);
    call(kAxGetAuxAOutputDpl2RVa);
    CHECK(ppc.r[3] != 0u);
    call(kAxGetAuxAOutputDpl2LsVa);
    CHECK(ppc.r[3] != 0u);
    call(kAxGetAuxAOutputDpl2RsVa);
    CHECK(ppc.r[3] != 0u);
    call(kAxGetAuxBInputVa);
    CHECK(ppc.r[3] != 0u);
    call(kAxGetAuxBOutputVa);
    CHECK(ppc.r[3] != 0u);
    call(kAxGetAuxBForDpl2Va);
    CHECK(ppc.r[3] != 0u);
    call(kAxGetAuxBOutputDpl2Va);
    CHECK(ppc.r[3] != 0u);
    call(kAxProcessAuxVa);
    CHECK(ppc.r[3] == 1u);
    call(kAxGetAuxAInputVa);
    CHECK(ppc.r[3] != aux_a_0);

    // 5. AXCL, AXOut, AXSPB
    ppc.r[3] = 2u;
    call(kAxSetModeVa);
    ppc.r[3] = scratch_va + 0x100u;
    ppc.r[4] = scratch_va + 0x200u;
    call(kAxNextFrameVa);
    const uint32_t cl_va = ppc.r[3];
    CHECK(mem.read_u16(cl_va + 0x02u) == 2u);
    CHECK(mem.read_u16(cl_va + 0x12u) == 0x000Fu);
    call(kAxGetCommandListCyclesVa);
    CHECK(ppc.r[3] == 1280u + 512u);
    call(kAxGetCommandListAddressVa);
    CHECK(ppc.r[3] != cl_va);

    call(kAxOutNewFrameVa);
    CHECK(ppc.r[3] == 1u);
    call(kAxDspResumeCallbackVa);
    CHECK(ppc.r[3] == 1u);

    call(kAxGetStudioVa);
    const uint32_t spb_va = ppc.r[3];
    CHECK(spb_va == vj::runtime::kGcRamBase + kAxStudioOff);
    mem.write_u16(scratch_va + 0x308u, static_cast<uint16_t>(100));
    mem.write_u16(scratch_va + 0x30Au, static_cast<uint16_t>(-50));
    ppc.r[3] = scratch_va + 0x300u;
    call(kAxDepopVoiceVa);
    CHECK(mem.read_s16(spb_va + 0x00u) == 100);
    CHECK(mem.read_s16(spb_va + 0x02u) == -50);
    call(kAxPrintStudioVa);
    CHECK(ppc.r[3] == 1u);

    // 6. AI (ai.o)
    call(kAiInitVa);
    CHECK(ctx.state.ai_initialized);
    ppc.r[3] = kAxOutNewFrameVa;
    call(kAiRegisterDmaCallbackVa);
    CHECK(ppc.r[3] == 0u);
    ppc.r[3] = scratch_va + 0x400u;
    ppc.r[4] = 0x280u;
    call(kAiInitDmaVa);
    call(kAiStartDmaVa);
    CHECK(ctx.state.ai_dma_started);

    ppc.r[3] = 1u;
    call(kAiSetStreamPlayStateVa);
    call(kAiGetStreamPlayStateVa);
    CHECK(ppc.r[3] == 1u);

    ppc.r[3] = 0u;
    call(kAiSetDspSampleRateVa);
    call(kAiGetDspSampleRateVa);
    CHECK(ppc.r[3] == 0u);

    ppc.r[3] = 0u;
    call(kAiSetStreamSampleRateVa);
    call(kAiGetStreamSampleRateVa);
    CHECK(ppc.r[3] == 0u);

    ppc.r[3] = 0x80u;
    call(kAiSetStreamVolLeftVa);
    call(kAiGetStreamVolLeftVa);
    CHECK(ppc.r[3] == 0x80u);

    ppc.r[3] = 0xC0u;
    call(kAiSetStreamVolRightVa);
    call(kAiGetStreamVolRightVa);
    CHECK(ppc.r[3] == 0xC0u);

    call(kAiAisHandlerVa);
    call(kAiAidHandlerVa);
    call(kAiCallbackStackSwitchVa);
    call(kAiSrcInitVa);
    CHECK(ctx.state.ai_src_initialized);

    // Free voice
    ppc.r[3] = vpb0;
    call(kAxFreeVoiceVa);
    CHECK(mem.read_u32(vpb0 + AxVpbLayout::kOffDepop) == 1u);

    std::printf("test_lift_sdk_ax_audio PASSED (%d assertions)\n", g_assertions);
    return 0;
}
