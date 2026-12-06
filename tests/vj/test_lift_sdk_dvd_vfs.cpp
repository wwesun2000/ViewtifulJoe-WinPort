#include "decompiled/vj_lift_sdk_dvd_vfs.hpp"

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
    using namespace vj::decompiled::sdk_dvd_anchors;

    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    VJ_CHECK(register_dvd_vfs_known_entries(reg) == kTotalVerifiedSymbols);

    auto dummy_fn = [](void*, uint32_t, uint32_t) -> int32_t { return 0; };
    VJ_CHECK(reg.register_handler(kDVDOpen + 4u, "non_entry", dummy_fn) ==
             DispatchRegisterStatus::NonEntryHookRejected);
    VJ_CHECK(reg.register_handler(kDVDInit + 2u, "unaligned", dummy_fn) ==
             DispatchRegisterStatus::UnalignedAddress);
    VJ_CHECK(register_dvd_vfs_hooks(reg) == kTotalVerifiedSymbols);
    VJ_CHECK(reg.audit_report().registered_handler_count == kTotalVerifiedSymbols);

    DvdVfsState st{};
    vj::runtime::PPCContext ctx{};
    vj::runtime::Memory mem{};
    ctx.reset(kDVDInit);
    ctx.lr = kDVDOpen;
    DvdVfsExecContext exec{ &st, &ctx, &mem };
    int32_t rc = -1;

    // 1. DVDInit, DiskID, FSTLoad, FileServer
    VJ_CHECK(reg.dispatch(kDVDInit, &exec, 0u, 0u, rc) && st.dvd_initialized && st.dvdfs_initialized);
    VJ_CHECK(reg.dispatch(kDVDGetCurrentDiskID, &exec, 0u, 0u, rc) && ctx.r[3] == DvdVfsState::kDiskIdVa);
    VJ_CHECK(mem.read_u8(DvdVfsState::kDiskIdVa + 0u) == 'G');
    VJ_CHECK(mem.read_u8(DvdVfsState::kDiskIdVa + 5u) == '8');
    VJ_CHECK(reg.dispatch(kFstLoad, &exec, 0u, 0u, rc) && st.fst_loaded);
    VJ_CHECK(reg.dispatch(kFileServerEntry, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);

    // 2. Virtual FST: ConvertPathToEntrynum, DVDOpen, DVDFastOpen, entryToPath, DVDReadAsyncPrio
    std::vector<uint8_t> dat_bytes = { 'D', 'A', 'T', '0', 0x11u, 0x22u, 0x33u, 0x44u };
    const int32_t eid = st.add_virtual_file("data/stage01.dat", 0x00100000u, dat_bytes);
    VJ_CHECK(eid == 1);

    const uint32_t path_va = vj::runtime::kGcRamBase + 0x00440000u;
    const uint32_t fi_va   = vj::runtime::kGcRamBase + 0x00440100u;
    const uint32_t dst_va  = vj::runtime::kGcRamBase + 0x00440200u;
    const uint32_t outp_va = vj::runtime::kGcRamBase + 0x00440300u;
    const char path_str[] = "/DATA/stage01.dat";
    mem.write_bytes(path_va, path_str, sizeof(path_str));

    ctx.r[3] = path_va;
    VJ_CHECK(reg.dispatch(kDVDConvertPathToEntrynum, &exec, 0u, 0u, rc) && static_cast<int32_t>(ctx.r[3]) == eid);

    ctx.r[3] = path_va; ctx.r[4] = fi_va;
    VJ_CHECK(reg.dispatch(kDVDOpen, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    VJ_CHECK(mem.read_u32(fi_va + 0x30u) == 0x00100000u);
    VJ_CHECK(mem.read_u32(fi_va + 0x34u) == 8u);

    ctx.r[3] = fi_va; ctx.r[4] = dst_va; ctx.r[5] = 8u; ctx.r[6] = 0u;
    VJ_CHECK(reg.dispatch(kDVDReadAsyncPrio, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    VJ_CHECK(mem.read_u32(dst_va + 0u) == 0x44415430u); // "DAT0" BE
    VJ_CHECK(mem.read_u32(dst_va + 4u) == 0x11223344u);
    VJ_CHECK(mem.read_u32(fi_va + 0x1Cu) == 8u); // transferredSize
    VJ_CHECK(st.total_bytes_read == 8ull);

    ctx.r[3] = fi_va;
    VJ_CHECK(reg.dispatch(kDVDGetCommandBlockStatus, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);
    VJ_CHECK(reg.dispatch(kDVDGetDriveStatus, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);

    ctx.r[3] = static_cast<uint32_t>(eid); ctx.r[4] = outp_va; ctx.r[5] = 64u;
    VJ_CHECK(reg.dispatch(kEntryToPath, &exec, 0u, 0u, rc) && ctx.r[3] > 0u);
    VJ_CHECK(mem.read_cstring(outp_va, 64u) == "/data/stage01.dat");

    ctx.r[3] = outp_va; ctx.r[4] = 64u;
    VJ_CHECK(reg.dispatch(kDVDGetCurrentDir, &exec, 0u, 0u, rc) && ctx.r[3] == 1u && mem.read_cstring(outp_va, 64u) == "/");

    ctx.r[3] = fi_va;
    VJ_CHECK(reg.dispatch(kDVDClose, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);

    // 3. dvdqueue.o priority queue (0 = highest, 3 = lowest)
    const uint32_t blk_lo = vj::runtime::kGcRamBase + 0x00441000u;
    const uint32_t blk_hi = vj::runtime::kGcRamBase + 0x00441100u;
    const uint32_t blk_md = vj::runtime::kGcRamBase + 0x00441200u;
    VJ_CHECK(reg.dispatch(kDVDClearWaitingQueue, &exec, 0u, 0u, rc));
    VJ_CHECK(reg.dispatch(kDVDCheckWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);

    ctx.r[3] = 3u; ctx.r[4] = blk_lo;
    VJ_CHECK(reg.dispatch(kDVDPushWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 1u; ctx.r[4] = blk_md;
    VJ_CHECK(reg.dispatch(kDVDPushWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 0u; ctx.r[4] = blk_hi;
    VJ_CHECK(reg.dispatch(kDVDPushWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);

    VJ_CHECK(reg.dispatch(kDVDCheckWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    VJ_CHECK(reg.dispatch(kDVDPopWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == blk_hi); // highest prio first
    ctx.r[3] = blk_lo;
    VJ_CHECK(reg.dispatch(kDVDDequeueWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    VJ_CHECK(reg.dispatch(kDVDPopWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == blk_md);
    VJ_CHECK(reg.dispatch(kDVDPopWaitingQueue, &exec, 0u, 0u, rc) && ctx.r[3] == 0u);

    // 4. dvdlow.o & dvderror.o
    const uint32_t low_dst_va = vj::runtime::kGcRamBase + 0x00442000u;
    ctx.r[3] = low_dst_va; ctx.r[4] = 4u; ctx.r[5] = 0x00100004u;
    VJ_CHECK(reg.dispatch(kDVDLowRead, &exec, 0u, 0u, rc) && ctx.r[3] == 1u && mem.read_u32(low_dst_va) == 0x11223344u);
    ctx.r[3] = 0x00100000u;
    VJ_CHECK(reg.dispatch(kDVDLowSeek, &exec, 0u, 0u, rc) && st.low_seek_calls == 1u);
    ctx.r[3] = 0x00020400u;
    VJ_CHECK(reg.dispatch(kCategorizeError, &exec, 0u, 0u, rc) && ctx.r[3] == 1u);
    ctx.r[3] = 0x00052000u;
    VJ_CHECK(reg.dispatch(kDVDStoreErrorCode, &exec, 0u, 0u, rc) && st.last_error_code == 0x00052000u);
    ctx.r[3] = 0u;
    VJ_CHECK(reg.dispatch(kDVDSetAutoInvalidation, &exec, 0u, 0u, rc) && ctx.r[3] == 1u && !st.auto_invalidation);

    std::printf("test_lift_sdk_dvd_vfs: %d assertions, %d failures\n", g_assertions, g_failures);
    return (g_failures == 0 && g_assertions >= 30) ? EXIT_SUCCESS : EXIT_FAILURE;
}
