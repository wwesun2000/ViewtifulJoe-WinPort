#include "decompiled/vj_lift_sdk_card_subsystem.hpp"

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
    using namespace vj::decompiled::sdk_card_anchors;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    VJ_CHECK(register_card_subsystem_known_entries(reg) == kTotalVerifiedSymbols);

    auto dummy_fn = [](void*, uint32_t, uint32_t) -> int32_t { return 0; };
    VJ_CHECK(reg.register_handler(kCARDInit + 4u, "non_entry", dummy_fn) ==
             DispatchRegisterStatus::NonEntryHookRejected);
    VJ_CHECK(reg.register_handler(kCARDReadAsync + 2u, "unaligned", dummy_fn) ==
             DispatchRegisterStatus::UnalignedAddress);
    VJ_CHECK(register_card_subsystem_hooks(reg) == kTotalVerifiedSymbols);
    VJ_CHECK(reg.audit_report().registered_handler_count == kTotalVerifiedSymbols);

    CardSubsystemState st{};
    vj::runtime::PPCContext ctx{};
    vj::runtime::Memory mem{};
    ctx.reset(kCARDInit);
    ctx.lr = kCARDProbeEx;
    CardSubsystemExecContext exec{ &st, &ctx, &mem };
    int32_t rc = -1;

    // 1. Init, IsCard, ProbeEx
    VJ_CHECK(reg.dispatch(kCARDInit, &exec, 0u, 0u, rc) && st.initialized && st.slots[0].inserted);
    VJ_CHECK(reg.dispatch(kCARDGetFontEncode, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);

    ctx.r[3] = 0x00000004u;
    VJ_CHECK(reg.dispatch(kIsCard, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 0x12340000u;
    VJ_CHECK(reg.dispatch(kIsCard, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);

    const uint32_t mem_sz_va = vj::runtime::kGcRamBase + 0x00420000u;
    const uint32_t sec_sz_va = vj::runtime::kGcRamBase + 0x00420004u;
    ctx.r[3] = 0u; ctx.r[4] = mem_sz_va; ctx.r[5] = sec_sz_va;
    VJ_CHECK(reg.dispatch(kCARDProbeEx, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kReady);
    VJ_CHECK(mem.read_u32(mem_sz_va) == VirtualCardSlot::kMemSizeMb);
    VJ_CHECK(mem.read_u32(sec_sz_va) == VirtualCardSlot::kSectorSize);

    // Slot 1 has no card
    ctx.r[3] = 1u; ctx.r[4] = mem_sz_va; ctx.r[5] = sec_sz_va;
    VJ_CHECK(reg.dispatch(kCARDProbeEx, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kNoCard);

    // 2. Mount (unformatted -> kBroken), Format -> kReady, Check -> kReady
    const uint32_t work_va = vj::runtime::kGcRamBase + 0x00430000u;
    ctx.r[3] = 0u; ctx.r[4] = work_va;
    VJ_CHECK(reg.dispatch(kCARDMountAsync, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kBroken);
    VJ_CHECK(st.slots[0].mounted);

    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kCARDCheck, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kBroken);

    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kCARDFormatAsync, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kReady);
    VJ_CHECK(st.slots[0].formatted && st.slots[0].free_blocks == VirtualCardSlot::kTotalUserBlocks);

    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kCARDCheck, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kReady);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kCARDGetResultCode, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kReady);

    // 3. Create save file, duplicate check, FreeBlocks, Write, Read
    const uint32_t fname_va = vj::runtime::kGcRamBase + 0x00420100u;
    const uint32_t finfo_va = vj::runtime::kGcRamBase + 0x00420200u;
    const char save_name[] = "VJ_SAVE_01";
    mem.write_bytes(fname_va, save_name, sizeof(save_name));

    ctx.r[3] = 0u; ctx.r[4] = fname_va; ctx.r[5] = 16384u; ctx.r[6] = finfo_va;
    VJ_CHECK(reg.dispatch(kCARDCreateAsync, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kReady);
    VJ_CHECK(mem.read_u32(finfo_va + 0u) == 0u); // chan 0
    VJ_CHECK(mem.read_u32(finfo_va + 4u) == 0u); // fileNo 0
    VJ_CHECK(st.slots[0].free_blocks == VirtualCardSlot::kTotalUserBlocks - 2u);

    // Duplicate create rejected with kExist
    ctx.r[3] = 0u; ctx.r[4] = fname_va; ctx.r[5] = 8192u; ctx.r[6] = finfo_va;
    VJ_CHECK(reg.dispatch(kCARDCreateAsync, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kExist);

    const uint32_t free_b_va = vj::runtime::kGcRamBase + 0x00420300u;
    const uint32_t free_f_va = vj::runtime::kGcRamBase + 0x00420304u;
    ctx.r[3] = 0u; ctx.r[4] = free_b_va; ctx.r[5] = free_f_va;
    VJ_CHECK(reg.dispatch(kCARDFreeBlocks, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kReady);
    VJ_CHECK(mem.read_u32(free_b_va) == (VirtualCardSlot::kTotalUserBlocks - 2u) * VirtualCardSlot::kSectorSize);
    VJ_CHECK(mem.read_u32(free_f_va) == VirtualCardSlot::kMaxFiles - 1u);

    // Write 512 bytes & read back
    const uint32_t src_va = vj::runtime::kGcRamBase + 0x00421000u;
    const uint32_t dst_va = vj::runtime::kGcRamBase + 0x00422000u;
    mem.write_u32(src_va + 0u, 0x564A3031u);
    mem.write_u32(src_va + 4u, 0xCAFEBABEu);

    ctx.r[3] = finfo_va; ctx.r[4] = src_va; ctx.r[5] = 512u; ctx.r[6] = 0u;
    VJ_CHECK(reg.dispatch(kCARDWriteAsync, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kReady);
    VJ_CHECK(st.slots[0].write_ops == 1u);

    ctx.r[3] = finfo_va; ctx.r[4] = dst_va; ctx.r[5] = 512u; ctx.r[6] = 0u;
    VJ_CHECK(reg.dispatch(kCARDReadAsync, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == card_result::kReady);
    VJ_CHECK(st.slots[0].read_ops == 1u);
    VJ_CHECK(mem.read_u32(dst_va + 0u) == 0x564A3031u);
    VJ_CHECK(mem.read_u32(dst_va + 4u) == 0xCAFEBABEu);

    // 4. __CARDCheckSum verification
    const uint32_t c1_va = vj::runtime::kGcRamBase + 0x00420400u;
    const uint32_t c2_va = vj::runtime::kGcRamBase + 0x00420402u;
    ctx.r[3] = src_va; ctx.r[4] = 8u; ctx.r[5] = c1_va; ctx.r[6] = c2_va;
    VJ_CHECK(reg.dispatch(kCARDCheckSum, &exec, 0u, 0u, rc) && rc == 0);
    VJ_CHECK(mem.read_u16(c1_va) != 0u && mem.read_u16(c2_va) != 0u);

    // 5. ControlBlock lock/unlock & Unmount
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kCARDGetControlBlock, &exec, 0u, 0u, rc) && st.slots[0].locked);
    ctx.r[3] = 0u; ctx.r[4] = 0u;
    VJ_CHECK(reg.dispatch(kCARDPutControlBlock, &exec, 0u, 0u, rc) && !st.slots[0].locked);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kCARDUnmount, &exec, 0u, 0u, rc) && !st.slots[0].mounted);

    std::printf("test_lift_sdk_card_subsystem: %d assertions, %d failures\n", g_assertions, g_failures);
    return (g_failures == 0 && g_assertions >= 30) ? EXIT_SUCCESS : EXIT_FAILURE;
}
