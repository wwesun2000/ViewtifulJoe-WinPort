#include "decompiled/vj_lift_sdk_dsp_mix_reverb.hpp"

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
    using namespace vj::decompiled::dsp_mix_reverb_anchors;

    constexpr uint32_t kTextStart = 0x80003100u;
    constexpr uint32_t kTextEnd   = 0x801F6760u;

    DecompDispatchRegistry reg(kTextStart, kTextEnd);
    CHECK(register_dsp_mix_reverb_known_entries(reg) == 53u);

    // Reject non-entry and unaligned hooks
    CHECK(reg.register_handler(kArInitVa + 4u, "bad_offset", &dummy_handler) == DispatchRegisterStatus::NonEntryHookRejected);
    CHECK(reg.register_handler(kDspInitVa + 2u, "unaligned", &dummy_handler) == DispatchRegisterStatus::UnalignedAddress);
    CHECK(reg.register_handler(kMixInitVa, "null_fn", nullptr) == DispatchRegisterStatus::NullHandler);

    CHECK(register_dsp_mix_reverb_hooks(reg) == 53u);
    CHECK(reg.audit_report().registered_handler_count == 53u);

    vj::runtime::Memory mem;
    vj::runtime::PPCContext ppc;
    ppc.reset(kArInitVa);
    DspMixReverbLiftContext ctx{&ppc, &mem, {}};

    auto call = [&](uint32_t va) {
        ppc.lr = kArInitVa;
        int32_t rc = -99;
        CHECK(reg.dispatch(va, &ctx, 0u, 0u, rc));
        CHECK(rc == 0);
        CHECK(ppc.pc == kArInitVa);
    };

    const uint32_t mram_src = vj::runtime::kGcRamBase + 0x00500000u;
    const uint32_t mram_dst = vj::runtime::kGcRamBase + 0x00501000u;
    const uint32_t aram_off = 0x00010000u;

    // 1. AR (ar.o): ARInit, ARChecksize, ARRegisterDMACallback, ARStartDMA MRAM->ARAM & ARAM->MRAM, __ARHandler
    call(kArInitVa);
    CHECK(ctx.state.ar_initialized);
    CHECK(ppc.r[3] == 0x00004000u);

    call(kArChecksizeVa);
    CHECK(ppc.r[3] == vj::runtime::kGcAramSize);

    ppc.r[3] = kArHandlerVa;
    call(kArRegisterDmaCallbackVa);
    CHECK(ppc.r[3] == 0u);

    mem.write_u32(mram_src + 0x00u, 0xCAFEBABEu);
    mem.write_u32(mram_src + 0x1Cu, 0x11223344u);
    ppc.r[3] = 0u; // MRAM -> ARAM
    ppc.r[4] = mram_src;
    ppc.r[5] = aram_off;
    ppc.r[6] = 0x20u;
    call(kArStartDmaVa);
    CHECK(ppc.r[3] == 0u);
    CHECK(mem.read_u32(vj::runtime::kGcAramBase + aram_off) == 0xCAFEBABEu);

    ppc.r[3] = 1u; // ARAM -> MRAM
    ppc.r[4] = mram_dst;
    ppc.r[5] = aram_off;
    ppc.r[6] = 0x20u;
    call(kArStartDmaVa);
    CHECK(mem.read_u32(mram_dst) == 0xCAFEBABEu);
    CHECK(mem.read_u32(mram_dst + 0x1Cu) == 0x11223344u);

    call(kArHandlerVa);
    CHECK(ppc.r[3] == 1u);

    // 2. ARQ (arq.o): ARQInit, ARQPostRequest (high & low prio), ISR, FlushQueue
    call(kArqInitVa);
    CHECK(ctx.state.arq_initialized);

    const uint32_t req_va = vj::runtime::kGcRamBase + 0x00502000u;
    mem.write_u32(mram_src + 0x40u, 0xDEADBEEFu);
    ppc.r[3] = req_va;
    ppc.r[4] = 0x42u;
    ppc.r[5] = 0u; // MRAM -> ARAM
    ppc.r[6] = 1u; // HIGH prio (immediate)
    ppc.r[7] = mram_src + 0x40u;
    ppc.r[8] = aram_off + 0x40u;
    ppc.r[9] = 0x20u;
    ppc.r[10] = kArqIsrVa;
    call(kArqPostRequestVa);
    CHECK(mem.read_u32(req_va + 0x04u) == 0x42u);
    CHECK(mem.read_u32(vj::runtime::kGcAramBase + aram_off + 0x40u) == 0xDEADBEEFu);

    ppc.r[6] = 0u; // LOW prio (queued)
    call(kArqPostRequestVa);
    CHECK(ctx.state.arq_queue.size() == 1u);
    call(kArqIsrVa);
    CHECK(ctx.state.arq_queue.empty());
    ppc.r[6] = 0u;
    call(kArqPostRequestVa);
    call(kArqFlushQueueVa);
    CHECK(ppc.r[3] == 1u);

    // 3. DSP & DSP Task (dsp.o / dsp_task.o)
    call(kDspInitVa);
    call(kDspCheckInitVa);
    CHECK(ppc.r[3] == 1u);
    call(kDspCheckMailToDspVa);
    CHECK(ppc.r[3] == 0u);
    ppc.r[3] = 0x0000ABCDu;
    call(kDspSendMailToDspVa);
    call(kDspCheckMailFromDspVa);
    CHECK(ppc.r[3] == 1u);
    call(kDspReadMailFromDspVa);
    CHECK(ppc.r[3] == 0xDCD1ABCDu);

    const uint32_t task_a = vj::runtime::kGcRamBase + 0x00503000u;
    const uint32_t task_b = vj::runtime::kGcRamBase + 0x00503100u;
    ppc.r[3] = task_a;
    call(kDspAddTaskVa);
    CHECK(mem.read_u32(task_a) == 1u);
    ppc.r[3] = task_b;
    call(kDspInsertTaskVa);
    ppc.r[3] = task_a;
    ppc.r[4] = task_b;
    call(kDspExecTaskVa);
    CHECK(mem.read_u32(task_a) == 2u);
    CHECK(mem.read_u32(task_b) == 1u);
    ppc.r[3] = task_a;
    call(kDspAssertTaskVa);
    CHECK(ctx.state.dsp_active_task_va == task_a);
    ppc.r[3] = task_b;
    call(kDspBootTaskVa);
    CHECK(ctx.state.dsp_boot_count == 1u);
    call(kDspHandlerVa);
    CHECK(ppc.r[3] == 1u);

    // 4. MIX (mix.o)
    call(kMixInitVa);
    call(kMixGetSoundModeVa);
    CHECK(ppc.r[3] == 0u);
    const uint32_t vpb_va = vj::runtime::kGcRamBase + 0x00504000u;
    ppc.r[3] = vpb_va;
    ppc.r[4] = 0u;
    ppc.r[5] = 0u;
    ppc.r[6] = static_cast<uint32_t>(-100);
    ppc.r[7] = static_cast<uint32_t>(-200);
    ppc.r[8] = 64u;
    ppc.r[9] = 127u;
    ppc.r[10] = 0u;
    call(kMixInitChannelVa);
    ppc.r[3] = vpb_va; ppc.r[4] = 100u; call(kMixSetPanVa);
    ppc.r[3] = vpb_va; ppc.r[4] = 80u;  call(kMixSetSPanVa);
    ppc.r[3] = vpb_va; ppc.r[4] = static_cast<uint32_t>(-10); call(kMixSetInputVa);
    ppc.r[3] = vpb_va; ppc.r[4] = static_cast<uint32_t>(-20); call(kMixSetAuxAVa);
    ppc.r[3] = vpb_va; ppc.r[4] = static_cast<uint32_t>(-30); call(kMixSetAuxBVa);
    ppc.r[3] = vpb_va; ppc.r[4] = static_cast<uint32_t>(-5);  call(kMixSetFaderVa);
    call(kMixUpdateSettingsVa);
    CHECK(ppc.r[3] == 1u);
    CHECK(mem.read_u16(vpb_va + 0x82u) > mem.read_u16(vpb_va + 0x80u));
    ppc.r[3] = vpb_va;
    call(kMixReleaseChannelVa);
    CHECK(ctx.state.mix_channels.empty());

    // 5. Chorus, Delay, ReverbSTD, ReverbHI
    const uint32_t fx_obj = vj::runtime::kGcRamBase + 0x00505000u;
    const uint32_t fx_buf = vj::runtime::kGcRamBase + 0x00505200u;
    mem.write_u32(fx_buf + 0x00u, 1000u);
    mem.write_u32(fx_buf + 0x04u, 2000u);

    ppc.r[3] = fx_obj; call(kAxfxChorusInitVa);     CHECK(mem.read_u32(fx_obj + 0x20u) == 1u);
    ppc.r[3] = fx_obj; call(kAxfxChorusSettingsVa); CHECK(ppc.r[3] == 1u);
    ppc.r[3] = fx_buf; ppc.r[4] = fx_obj; call(kAxfxChorusCallbackVa);
    CHECK(mem.read_u32(fx_buf + 0x00u) == 750u);
    ppc.r[3] = fx_obj; call(kAxfxChorusShutdownVa); CHECK(mem.read_u32(fx_obj + 0x20u) == 0u);

    ppc.r[3] = fx_obj; call(kAxfxDelayInitVa);      CHECK(mem.read_u32(fx_obj + 0x20u) == 1u);
    ppc.r[3] = fx_obj; call(kAxfxDelaySettingsVa);
    ppc.r[3] = fx_buf; ppc.r[4] = fx_obj; call(kAxfxDelayCallbackVa);
    ppc.r[3] = fx_obj; call(kAxfxDelayShutdownVa);

    ppc.r[3] = fx_obj; call(kReverbStdCreateVa);
    ppc.r[3] = fx_obj; call(kReverbStdModifyVa);
    ppc.r[3] = fx_obj; call(kAxfxReverbStdInitVa);
    ppc.r[3] = fx_obj; call(kAxfxReverbStdSettingsVa);
    ppc.r[3] = fx_buf; ppc.r[4] = fx_obj; call(kAxfxReverbStdCallbackVa);
    ppc.r[3] = fx_obj; call(kReverbStdFreeVa);

    ppc.r[3] = fx_obj; call(kReverbHiCreateVa);
    ppc.r[3] = fx_obj; call(kReverbHiModifyVa);
    ppc.r[3] = fx_obj; call(kAxfxReverbHiInitVa);
    ppc.r[3] = fx_obj; call(kAxfxReverbHiSettingsVa);
    ppc.r[3] = fx_buf; ppc.r[4] = fx_obj; call(kAxfxReverbHiCallbackVa);
    ppc.r[3] = fx_obj; call(kReverbHiFreeVa);

    std::printf("test_lift_sdk_dsp_mix_reverb PASSED (%d assertions)\n", g_assertions);
    return 0;
}
