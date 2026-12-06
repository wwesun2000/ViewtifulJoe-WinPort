#include "decompiled/vj_recomp_core_sys_fibers.hpp"

#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

std::filesystem::path find_symbols_manifest() {
    const std::filesystem::path candidates[] = {
        std::filesystem::path("re_data/vj_text_symbols.json"),
        std::filesystem::path("../re_data/vj_text_symbols.json"),
        std::filesystem::path("../../re_data/vj_text_symbols.json"),
        std::filesystem::path("vj_text_symbols.json")
    };
    for (const auto& p : candidates) {
        if (std::filesystem::exists(p)) {
            return p;
        }
    }
    return {};
}

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    // 1. Verify symbol table size >= 18 and all aligned within [0x80003100, 0x801F6760)
    size_t sym_count = 0u;
    const auto* table = recomp_core_sys_fibers_table(sym_count);
    VJ_CHECK(table != nullptr);
    VJ_CHECK(sym_count == 24u);
    for (size_t i = 0u; i < sym_count; ++i) {
        VJ_CHECK((table[i].ppc_va & 3u) == 0u);
        VJ_CHECK(table[i].ppc_va >= recomp_core_addrs::kTextStart);
        VJ_CHECK(table[i].ppc_va < recomp_core_addrs::kTextEnd);
    }

    // 2. Register all 24 handlers against vj_text_symbols.json (or verified fallback)
    DecompDispatchRegistry reg(recomp_core_addrs::kTextStart, recomp_core_addrs::kTextEnd);
    const auto manifest_path = find_symbols_manifest();
    const auto summary = register_recomp_core_sys_fibers(reg, manifest_path);

    VJ_CHECK(summary.handlers_registered == 24u);
    VJ_CHECK(summary.handlers_failed == 0u);
    VJ_CHECK(summary.rejected_non_entry == 0u);
    VJ_CHECK(summary.rejected_out_of_text == 0u);
    if (!manifest_path.empty()) {
        VJ_CHECK(summary.manifest_loaded);
        VJ_CHECK(summary.symbols_loaded >= 5000u);
    }

    // 3. Setup Memory + PPCContext + RecompCoreSysFibersContext
    Memory mem;
    PPCContext cpu;
    cpu.reset(recomp_core_addrs::kMainLoopEntry, 0x817FFF00u, abi_anchors::kR13Sda1Base, abi_anchors::kR2Sda2Base);
    cpu.lr = 0x800E1D74u;

    RecompCoreSysFibersContext ctx{};
    ctx.mem = &mem;
    ctx.cpu = &cpu;
    ctx.reset_runtime_state();

    // 4. Dispatch OS/VI/Memory init sequence
    int32_t rc = 0;
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOsViMemInit, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(ctx.os_initialized);
    VJ_CHECK(ctx.vi_initialized);
    VJ_CHECK(ctx.alloc_initialized);
    VJ_CHECK(cpu.r[13] == abi_anchors::kR13Sda1Base);
    VJ_CHECK(cpu.r[2] == abi_anchors::kR2Sda2Base);
    VJ_CHECK(mem.read_u32(abi_anchors::kGTitleCtxPtrAddr) == abi_anchors::kGTitleCtxBssAddr);

    // 5. Arena getter/setter roundtrip
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSGetArenaLo, &ctx, 0u, 0u, rc));
    VJ_CHECK(cpu.r[3] == 0x80340000u);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSGetArenaHi, &ctx, 0u, 0u, rc));
    VJ_CHECK(cpu.r[3] == 0x817C0000u);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSSetArenaLo, &ctx, 0x80360004u, 0u, rc));
    VJ_CHECK(ctx.arena_lo == 0x80360020u); // 32-byte aligned up
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSSetArenaHi, &ctx, 0x81700010u, 0u, rc));
    VJ_CHECK(ctx.arena_hi == 0x81700000u); // 32-byte aligned down

    // 6. OSThread create / resume / suspend
    cpu.r[6] = 0x817E0000u;
    cpu.r[8] = 12u;
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSCreateThread, &ctx, 0x80370000u, 0x800E20A8u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(ctx.threads.size() == 1u);
    VJ_CHECK(ctx.threads[0].suspended);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSResumeThread, &ctx, 0x80370000u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(!ctx.threads[0].suspended);
    VJ_CHECK(cpu.thread_yield_requested);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSSuspendThread, &ctx, 0x80370000u, 0u, rc));
    VJ_CHECK(ctx.threads[0].suspended);

    // 7. DVD + ARAM + ARQ init & DMA copy MRAM -> ARAM -> MRAM
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kDVDInit, &ctx, 0u, 0u, rc));
    VJ_CHECK(ctx.dvd_initialized);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kDVDGetCommandBlockStatus, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 0);

    VJ_CHECK(reg.dispatch(recomp_core_addrs::kARInit, &ctx, 0x80380000u, 4u, rc));
    VJ_CHECK(ctx.ar_initialized);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kARQInit, &ctx, 0u, 0u, rc));
    VJ_CHECK(ctx.arq_initialized);

    VJ_CHECK(mem.write_u32(0x80400000u, 0x564A3038u)); // "VJ08"
    cpu.r[4] = 0x80400000u;
    cpu.r[5] = 0x00010000u;
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kARStartDMA, &ctx, 0u, 32u, rc)); // MRAM -> ARAM
    VJ_CHECK(rc == 32);
    cpu.r[4] = 0x80401000u;
    cpu.r[5] = 0x00010000u;
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kARStartDMA, &ctx, 1u, 32u, rc)); // ARAM -> MRAM
    VJ_CHECK(mem.read_u32(0x80401000u) == 0x564A3038u);
    VJ_CHECK(ctx.aram_dma_transfers == 2u);

    // 8. Main loop, root fiber registration, fiber ticks, VI retrace & OSGetTime/OSGetTick
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kRegisterRootFiber, &ctx, 0x800E20A8u, 0u, rc));
    VJ_CHECK(rc == 1 && ctx.fibers.size() == 1u);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kMainLoopEntry, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kFiberSchedulerTick, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 1 && ctx.fibers[0].tick_count == 1u);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kVIWaitForRetrace, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 1 && cpu.tb_ticks == 675000ull && cpu.frame_yield_requested);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSGetTick, &ctx, 0u, 0u, rc));
    VJ_CHECK(cpu.r[3] == 675000u);
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kOSGetTime, &ctx, 0u, 0u, rc));
    VJ_CHECK(cpu.r[4] == 675000u);

    // 9. Verify g_sys MEM1 big-endian state & soft-reset mask handling
    const uint32_t g_sys = mem.read_u32(abi_anchors::kGSysPtrAddr);
    VJ_CHECK(mem.read_u32(g_sys + GSysView::kOffMainLoopFrameCounter) == 1u);
    VJ_CHECK(mem.read_u32(g_sys + GSysView::kOffLastViRetraceCount) == 1u);

    VJ_CHECK(mem.write_u32(abi_anchors::kGSysFlagsAddr, abi_anchors::kGSysSoftResetTarget));
    VJ_CHECK(mem.write_u32(abi_anchors::kGTitleCtxBssAddr, 0x05000000u));
    VJ_CHECK(reg.dispatch(recomp_core_addrs::kDiscAndResetGate, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 1 && ctx.soft_reset_pending);

    VJ_CHECK(reg.dispatch(recomp_core_addrs::kSoftResetCleanup, &ctx, 0u, 0u, rc));
    VJ_CHECK(rc == 1 && !ctx.soft_reset_pending && ctx.fibers.empty());
    VJ_CHECK((mem.read_u32(abi_anchors::kGSysFlagsAddr) & abi_anchors::kGSysSoftResetMask) == 0u);
    VJ_CHECK(mem.read_u32(abi_anchors::kGTitleCtxBssAddr) == 0u);

    std::cout << "[test_recomp_core_sys_fibers] passed=" << g_pass
              << " failed=" << g_fail << "\n";
    return (g_fail == 0 && g_pass >= 45) ? 0 : 1;
}
