#include "decompiled/vj_lift_sdk_os_boot_font_rtc.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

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
    using namespace vj::decompiled::sdk_os_boot_anchors;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    VJ_CHECK(register_os_boot_font_rtc_known_entries(reg) == kTotalVerifiedSymbols);

    auto dummy_fn = [](void*, uint32_t, uint32_t) -> int32_t { return 0; };
    VJ_CHECK(reg.register_handler(kOSInit + 4u, "non_entry", dummy_fn) ==
             DispatchRegisterStatus::NonEntryHookRejected);
    VJ_CHECK(reg.register_handler(kOSLoadFont + 1u, "unaligned", dummy_fn) ==
             DispatchRegisterStatus::UnalignedAddress);
    VJ_CHECK(register_os_boot_font_rtc_hooks(reg) == kTotalVerifiedSymbols);
    VJ_CHECK(reg.audit_report().registered_handler_count == kTotalVerifiedSymbols);

    OsBootFontRtcState st{};
    vj::runtime::PPCContext ctx{};
    vj::runtime::Memory mem{};
    ctx.reset(kOSInit);
    ctx.lr = kOSGetConsoleType;
    OsBootFontRtcExecContext exec{ &st, &ctx, &mem };
    int32_t rc = -1;

    // 1. OS.o boot init & globals
    VJ_CHECK(reg.dispatch(kOSInit, &exec, 0u, 0u, rc) && rc == 0 && st.os_initialized);
    VJ_CHECK(mem.read_u32(vj::runtime::kGcRamBase + 0x0028u) == vj::runtime::kGcRamSize);
    VJ_CHECK(mem.read_u32(vj::runtime::kGcRamBase + 0x00F8u) == 162000000u);
    VJ_CHECK(mem.read_u32(vj::runtime::kGcRamBase + 0x00FCu) == 486000000u);

    VJ_CHECK(reg.dispatch(kOSGetConsoleType, &exec, 0u, 0u, rc) && ctx.r[3] == OsBootFontRtcState::kDefaultConsoleRev);
    VJ_CHECK(reg.dispatch(kOSGetDIConfig, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    VJ_CHECK(reg.dispatch(kOSFPRInit, &exec, 0u, 0u, rc) && st.fpr_initialized);
    VJ_CHECK(reg.dispatch(kOSPSInit, &exec, 0u, 0u, rc) && ((ctx.hid2 & 0xA0000000u) == 0xA0000000u));

    ctx.r[3] = 5u;
    ctx.r[4] = kOSPanic;
    VJ_CHECK(reg.dispatch(kOSSetExceptionHandler, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);
    ctx.r[3] = 5u;
    ctx.r[4] = kOSReport;
    VJ_CHECK(reg.dispatch(kOSSetExceptionHandler, &exec, 0u, 0u, rc) && ctx.r[3] == kOSPanic);

    const uint32_t ver_va = vj::runtime::kGcRamBase + 0x00402000u;
    const char ver_str[] = "<< Dolphin SDK - OS release >>";
    mem.write_bytes(ver_va, ver_str, sizeof(ver_str));
    ctx.r[3] = ver_va;
    VJ_CHECK(reg.dispatch(kOSRegisterVersion, &exec, 0u, 0u, rc) && st.registered_versions.size() == 1u);

    // 2. OSFont.o (Shift-JIS + ANSI)
    VJ_CHECK(reg.dispatch(kOSGetFontEncode, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    const uint32_t font_hdr_va = vj::runtime::kGcRamBase + 0x00403000u;
    ctx.r[3] = font_hdr_va;
    VJ_CHECK(reg.dispatch(kOSLoadFont, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    VJ_CHECK(mem.read_u16(font_hdr_va + 0x00u) == 1u);
    VJ_CHECK(mem.read_u16(font_hdr_va + 0x10u) == 24u);

    const uint32_t sjis_va  = vj::runtime::kGcRamBase + 0x00403100u;
    const uint32_t tile_va  = vj::runtime::kGcRamBase + 0x00403200u;
    const uint32_t width_va = vj::runtime::kGcRamBase + 0x00403300u;
    const uint8_t sjis_bytes[4] = { 0x82u, 0xA0u, 'A', 0x00u };
    mem.write_bytes(sjis_va, sjis_bytes, 4u);

    ctx.r[3] = sjis_va;
    VJ_CHECK(reg.dispatch(kGetFontCode, &exec, 0u, 0u, rc) && ctx.r[3] == 0x82A0u);

    ctx.r[3] = sjis_va;
    ctx.r[4] = tile_va;
    ctx.r[7] = width_va;
    VJ_CHECK(reg.dispatch(kOSGetFontTexel, &exec, 0u, 0u, rc) && ctx.r[3] == sjis_va + 2u);
    VJ_CHECK(mem.read_u32(width_va) == 24u);

    // Next char is ASCII 'A' (1 byte, width 12)
    ctx.r[3] = sjis_va + 2u;
    ctx.r[4] = tile_va;
    ctx.r[7] = width_va;
    VJ_CHECK(reg.dispatch(kOSGetFontTexel, &exec, 0u, 0u, rc) && ctx.r[3] == sjis_va + 3u);
    VJ_CHECK(mem.read_u32(width_va) == 12u);

    // 3. OSRtc.o / SRAM / Sound / Progressive Mode
    VJ_CHECK(reg.dispatch(kOSInitSram, &exec, 0u, 0u, rc) && st.sram_initialized);
    VJ_CHECK(reg.dispatch(kOSLockSram, &exec, 0u, 0u, rc) && ctx.r[3] == OsBootFontRtcState::kSramBufferVa);
    VJ_CHECK(reg.dispatch(kOSLockSram, &exec, 0u, 0u, rc) && ctx.r[3] == 0u); // already locked
    ctx.r[3] = 1u;
    VJ_CHECK(reg.dispatch(kOSUnlockSram, &exec, 0u, 0u, rc) && ctx.r[3] == 1u && !st.sram_locked);
    VJ_CHECK(reg.dispatch(kOSSyncSram, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);

    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kOSSetSoundMode, &exec, 0u, 0u, rc));
    VJ_CHECK(reg.dispatch(kOSGetSoundMode, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);
    ctx.r[3] = 1u;
    VJ_CHECK(reg.dispatch(kOSSetProgressiveMode, &exec, 0u, 0u, rc));
    VJ_CHECK(reg.dispatch(kOSGetProgressiveMode, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 2u;
    VJ_CHECK(reg.dispatch(kOSGetWirelessID, &exec, 0u, 0u, rc) && ctx.r[3] == 0x3300u);

    // 4. OSReset.o / OSResetSW.o
    ctx.r[3] = vj::runtime::kGcRamBase + 0x00404000u;
    VJ_CHECK(reg.dispatch(kOSRegisterResetFunction, &exec, 0u, 0u, rc) && st.reset_info_list.size() == 1u);
    ctx.r[3] = 1u;
    ctx.r[4] = 0x1234u;
    VJ_CHECK(reg.dispatch(kOSResetSystem, &exec, 0u, 0u, rc) && st.reset_calls == 1u);
    VJ_CHECK(reg.dispatch(kOSGetResetCode, &exec, 0u, 0u, rc) && ctx.r[3] == 0x1234u);
    VJ_CHECK(reg.dispatch(kOSGetResetButtonState, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);
    VJ_CHECK(reg.dispatch(kOSResetSWIrqHandler, &exec, 0u, 0u, rc) && st.reset_sw_irq_count == 1u);
    VJ_CHECK(reg.dispatch(kOSGetResetButtonState, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);

    // 5. OSError.o
    const uint32_t msg_va = vj::runtime::kGcRamBase + 0x00405000u;
    const char rep_msg[] = "VJ Boot OK";
    mem.write_bytes(msg_va, rep_msg, sizeof(rep_msg));
    ctx.r[3] = msg_va;
    VJ_CHECK(reg.dispatch(kOSReport, &exec, 0u, 0u, rc) && st.os_report_log.size() == 1u && st.os_report_log[0] == "VJ Boot OK");
    ctx.r[3] = 3u;
    ctx.r[4] = kOSReport;
    VJ_CHECK(reg.dispatch(kOSSetErrorHandler, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);
    ctx.r[5] = msg_va;
    VJ_CHECK(reg.dispatch(kOSPanic, &exec, 0u, 0u, rc) && st.panicked && ctx.panic_halted);

    std::printf("test_lift_sdk_os_boot_font_rtc: %d assertions, %d failures\n", g_assertions, g_failures);
    return (g_failures == 0 && g_assertions >= 30) ? EXIT_SUCCESS : EXIT_FAILURE;
}
