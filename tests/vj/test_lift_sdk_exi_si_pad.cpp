#include "decompiled/vj_lift_sdk_exi_si_pad.hpp"

#include <cstdio>
#include <cstdlib>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::fprintf(stderr, "[FAIL] line %d: %s\n", line, expr);
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::decompiled::sdk_exi_si_pad_anchors;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    VJ_CHECK(register_exi_si_pad_known_entries(reg) == kTotalVerifiedSymbols);

    auto dummy_fn = [](void*, uint32_t, uint32_t) -> int32_t { return 0; };
    VJ_CHECK(reg.register_handler(kPADRead + 4u, "non_entry", dummy_fn) ==
             DispatchRegisterStatus::NonEntryHookRejected);
    VJ_CHECK(reg.register_handler(kEXIInit + 2u, "unaligned", dummy_fn) ==
             DispatchRegisterStatus::UnalignedAddress);
    VJ_CHECK(register_exi_si_pad_hooks(reg) == kTotalVerifiedSymbols);
    VJ_CHECK(reg.audit_report().registered_handler_count == kTotalVerifiedSymbols);

    ExiSiPadState st{};
    vj::runtime::PPCContext ctx{};
    vj::runtime::Memory mem{};
    ctx.reset(kEXIInit);
    ctx.lr = kPADInit;
    ExiSiPadExecContext exec{ &st, &ctx, &mem };
    int32_t rc = -1;

    // 1. EXIBios.o
    VJ_CHECK(reg.dispatch(kEXIInit, &exec, 0u, 0u, rc) && st.exi_initialized);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kEXIProbe, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kEXILock, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kEXILock, &exec, 0u, 0u, rc) && ctx.r[3] == 0u); // already locked
    ctx.r[3] = 0u; ctx.r[4] = 0u; ctx.r[5] = 4u;
    VJ_CHECK(reg.dispatch(kEXISelect, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kEXIImm, &exec, 0u, 0u, rc) && ctx.r[3] == 1u && st.exi[0].imm_transfers == 1u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kEXIDma, &exec, 0u, 0u, rc) && ctx.r[3] == 1u && st.exi[0].dma_transfers == 1u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kEXISync, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kEXIDeselect, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kEXIUnlock, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);

    const uint32_t id_va = vj::runtime::kGcRamBase + 0x00410000u;
    ctx.r[3] = 0u; ctx.r[4] = 0u; ctx.r[5] = id_va;
    VJ_CHECK(reg.dispatch(kEXIGetID, &exec, 0u, 0u, rc) && ctx.r[3] == 1u && mem.read_u32(id_va) == 0x00000004u);

    // 2. EXIUart.o
    VJ_CHECK(reg.dispatch(kProbeBarnacle, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);
    VJ_CHECK(reg.dispatch(kInitializeUART, &exec, 0u, 0u, rc) && st.uart_initialized);
    const uint32_t uart_va = vj::runtime::kGcRamBase + 0x00410100u;
    const char uart_msg[] = "EXI_OK";
    mem.write_bytes(uart_va, uart_msg, 6u);
    ctx.r[3] = uart_va; ctx.r[4] = 6u;
    VJ_CHECK(reg.dispatch(kWriteUARTN, &exec, 0u, 0u, rc) && st.uart_log == "EXI_OK");

    // 3. SIBios.o & SISamplingRate.o
    VJ_CHECK(reg.dispatch(kSIInit, &exec, 0u, 0u, rc) && st.si_initialized);
    ctx.r[3] = 0xF0000000u;
    VJ_CHECK(reg.dispatch(kSIEnablePolling, &exec, 0u, 0u, rc) && st.si_polling_mask == 0xF0000000u);
    ctx.r[3] = 0x10000000u;
    VJ_CHECK(reg.dispatch(kSIDisablePolling, &exec, 0u, 0u, rc) && st.si_polling_mask == 0xE0000000u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kSIGetType, &exec, 0u, 0u, rc) && ctx.r[3] == ExiSiPadState::kSiGcPadTypeId);
    ctx.r[3] = 1u;
    VJ_CHECK(reg.dispatch(kSISetSamplingRate, &exec, 0u, 0u, rc) && st.si_sampling_rate == 1u);

    // 4. Pad.o & Padclamp.o
    VJ_CHECK(reg.dispatch(kPADInit, &exec, 0u, 0u, rc) && st.pad_initialized && st.pads[0].connected);
    st.pads[0].button     = 0x0100u; // A button
    st.pads[0].stick_x    = 10;      // inside deadzone (15) -> clamps to 0
    st.pads[0].stick_y    = 100;     // above max (72) -> clamps to 57 (72-15)
    st.pads[0].substick_x = -80;
    st.pads[0].substick_y = 0;
    st.pads[0].trigger_l  = 25u;     // below min (30) -> 0
    st.pads[0].trigger_r  = 200u;    // above max (180) -> 150

    const uint32_t pad_va = vj::runtime::kGcRamBase + 0x00411000u;
    ctx.r[3] = pad_va;
    VJ_CHECK(reg.dispatch(kPADRead, &exec, 0u, 0u, rc) && rc == 0);
    VJ_CHECK(ctx.r[3] == 0x80000000u); // Port 0 motor bit
    VJ_CHECK(mem.read_u16(pad_va + 0u) == 0x0100u);
    VJ_CHECK(mem.read_s8(pad_va + 10u) == 0);
    VJ_CHECK(mem.read_s8(pad_va + 12u + 10u) == -1); // Port 1 disconnected

    ctx.r[3] = pad_va;
    VJ_CHECK(reg.dispatch(kPADClamp, &exec, 0u, 0u, rc) && rc == 0);
    VJ_CHECK(mem.read_s8(pad_va + 2u) == 0);    // stick_x deadzoned
    VJ_CHECK(mem.read_s8(pad_va + 3u) == 57);   // stick_y clamped
    VJ_CHECK(mem.read_s8(pad_va + 4u) == -44);  // substick_x clamped (59-15 = 44)
    VJ_CHECK(mem.read_u8(pad_va + 6u) == 0u);   // trigger_l deadzoned
    VJ_CHECK(mem.read_u8(pad_va + 7u) == 150u); // trigger_r clamped (180-30 = 150)

    ctx.r[3] = 0u; ctx.r[4] = 1u; // PAD_MOTOR_RUMBLE
    VJ_CHECK(reg.dispatch(kPADControlMotor, &exec, 0u, 0u, rc) && st.pads[0].motor_cmd == 1u);
    ctx.r[3] = 1u;
    VJ_CHECK(reg.dispatch(kPADDisableRecalibration, &exec, 0u, 0u, rc) && ctx.r[3] == 0u && st.pad_recal_disabled);

    std::printf("test_lift_sdk_exi_si_pad: %d assertions, %d failures\n", g_assertions, g_failures);
    return (g_failures == 0 && g_assertions >= 30) ? EXIT_SUCCESS : EXIT_FAILURE;
}
