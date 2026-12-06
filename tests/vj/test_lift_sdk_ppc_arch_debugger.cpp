#include "decompiled/vj_lift_sdk_ppc_arch_debugger.hpp"

#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    DecompDispatchRegistry registry(
        VjLiftSdkPpcArchDebugger::kTextStart,
        VjLiftSdkPpcArchDebugger::kTextEnd
    );

    // 1. Register all 40 verified entry points and handlers
    const size_t known_count = VjLiftSdkPpcArchDebugger::register_known_entries(registry);
    VJ_CHECK(known_count == VjLiftSdkPpcArchDebugger::kVerifiedEntryCount);
    VJ_CHECK(known_count == 40u);

    const size_t reg_count = VjLiftSdkPpcArchDebugger::register_all_handlers(registry, false);
    VJ_CHECK(reg_count == 40u);

    // Duplicate registration without override must fail
    const auto dup_status = registry.register_handler(
        VjLiftSdkPpcArchDebugger::kVaPPCMfmsr,
        "PPCMfmsr",
        VjLiftSdkPpcArchDebugger::descriptors()[0u].handler,
        false
    );
    VJ_CHECK(dup_status == DispatchRegisterStatus::DuplicateEntry);

    // Non-entry mid-function address inside PPCArch.o (kVaPPCHalt + 4) must be rejected
    const auto non_entry_status = registry.register_handler(
        VjLiftSdkPpcArchDebugger::kVaPPCHalt + 4u,
        "InvalidMidFn",
        VjLiftSdkPpcArchDebugger::descriptors()[0u].handler,
        false
    );
    VJ_CHECK(non_entry_status == DispatchRegisterStatus::NonEntryHookRejected);

    // 2. Bind external PPCContext & test SPR/HID0/HID2/L2CR/WPAR/FPSCR via registry dispatch
    PPCContext ppc{};
    VjLiftSdkPpcArchDebugger lifted(&ppc);
    int32_t rc = 0;

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMtmsr, &lifted, 0x00009032u, 0u, rc));
    VJ_CHECK(rc == 0 && ppc.msr == 0x00009032u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMfmsr, &lifted, 0u, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0x00009032u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMthid0, &lifted, 0x0011C464u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMfhid0, &lifted, 0u, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0x0011C464u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCDisableSpeculation, &lifted, 0u, 0u, rc));
    VJ_CHECK((ppc.hid0 & VjLiftSdkPpcArchDebugger::kHid0SpdBit) != 0u);
    VJ_CHECK(lifted.stats().speculation_disabled);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMthid2, &lifted, 0xE0000000u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMfhid2, &lifted, 0u, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0xE0000000u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMtl2cr, &lifted, 0x80000000u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMfl2cr, &lifted, 0u, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0x80000000u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMtwpar, &lifted, 0xCC008000u, 0u, rc));
    VJ_CHECK(ppc.wpar == 0xCC008000u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMtmmcr0, &lifted, 0x00000040u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMtmmcr1, &lifted, 0x00000080u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMtpmc1, &lifted, 101u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMtpmc4, &lifted, 404u, 0u, rc));
    VJ_CHECK(ppc.mmcr0 == 0x40u && ppc.mmcr1 == 0x80u && ppc.pmc[0] == 101u && ppc.pmc[3] == 404u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMtfpscr, &lifted, 0x00000000u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCSetFpNonIEEEMode, &lifted, 0u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCMffpscr, &lifted, 0u, 0u, rc));
    VJ_CHECK((static_cast<uint32_t>(rc) & VjLiftSdkPpcArchDebugger::kFpscrNiBit) != 0u);

    // 3. Test db.o & DebuggerDriver.o probe hooks
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBInit, &lifted, 0x00000014u, 0u, rc));
    VJ_CHECK(lifted.stats().db_initialized);
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBIsExceptionMarked, &lifted, 2u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBIsExceptionMarked, &lifted, 3u, 0u, rc));
    VJ_CHECK(rc == 0);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBInitComm, &lifted, 0u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBInitInterrupts, &lifted, 0u, 0u, rc));
    lifted.dbg_push_inbound_word(0x12345678u);
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBQueryData, &lifted, 0u, 0u, rc));
    VJ_CHECK(rc == 4);
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBRead, &lifted, 0u, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0x12345678u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBWrite, &lifted, 0xCAFEBABEu, 0u, rc));
    VJ_CHECK(lifted.outbound_words().size() == 1u && lifted.outbound_words()[0u] == 0xCAFEBABEu);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBGHandler, &lifted, 0x0000AA55u, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBGReadMailbox, &lifted, 0u, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0x0000AA55u);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBGReadStatus, &lifted, 0u, 0u, rc));
    VJ_CHECK((static_cast<uint32_t>(rc) & 0x0Bu) == 0x0Bu);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBGEXIImm, &lifted, 0x55AA00FFu, 0u, rc));
    VJ_CHECK(static_cast<uint32_t>(rc) == 0x55AA00FFu);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaDBPrintf, &lifted, 0x801C8028u, 7u, rc));
    VJ_CHECK(lifted.printf_log().size() == 1u);

    // 4. Test tealeaf.o & PPCHalt
    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaTealeafEntry0, &lifted, 42u, 0u, rc));
    VJ_CHECK(rc == 42 && lifted.stats().tealeaf_calls == 1ull);

    VJ_CHECK(registry.dispatch(VjLiftSdkPpcArchDebugger::kVaPPCHalt, &lifted, 0u, 0u, rc));
    VJ_CHECK(ppc.panic_halted && lifted.stats().cpu_halted);

    const DispatchAuditReport audit = registry.audit_report();
    VJ_CHECK(audit.registered_handler_count == 40u);
    VJ_CHECK(audit.rejected_duplicate == 1u);
    VJ_CHECK(audit.rejected_non_entry == 1u);

    std::cout << "test_lift_sdk_ppc_arch_debugger: "
              << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
