#include "decompiled/vj_lift_sdk_hvqm4_proview.hpp"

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
    using namespace vj::decompiled::hvqm4_proview_anchors;

    constexpr uint32_t kTextStart = 0x80003100u;
    constexpr uint32_t kTextEnd   = 0x801F6760u;

    DecompDispatchRegistry reg(kTextStart, kTextEnd);
    CHECK(register_hvqm4_proview_known_entries(reg) == 35u);

    CHECK(reg.register_handler(kHvqmInitSeqObjVa + 4u, "non_entry", &dummy_handler) == DispatchRegisterStatus::NonEntryHookRejected);
    CHECK(reg.register_handler(kProviewHook00Va + 2u, "unaligned", &dummy_handler) == DispatchRegisterStatus::UnalignedAddress);
    CHECK(reg.register_handler(kHvqmBuffSizeVa, "null_fn", nullptr) == DispatchRegisterStatus::NullHandler);

    CHECK(register_hvqm4_proview_hooks(reg) == 35u);
    CHECK(reg.audit_report().registered_handler_count == 35u);

    vj::runtime::Memory mem;
    vj::runtime::PPCContext ppc;
    ppc.reset(kHvqmInitSeqObjVa);
    Hvqm4ProviewLiftContext ctx{&ppc, &mem, {}};

    auto call = [&](uint32_t va) {
        ppc.lr = kHvqmInitSeqObjVa;
        int32_t rc = -99;
        CHECK(reg.dispatch(va, &ctx, 0u, 0u, rc));
        CHECK(rc == 0);
        CHECK(ppc.pc == kHvqmInitSeqObjVa);
    };

    const uint32_t base_va = vj::runtime::kGcRamBase + 0x00540000u;

    // 1. Bitstream getByte & getBit
    const uint32_t bs_va = base_va + 0x000u;
    const uint32_t data_va = base_va + 0x040u;
    mem.write_u32(data_va, 0xA55A00FFu);
    mem.write_u32(bs_va + Hvqm4BitStreamLayout::kOffPtr, data_va);
    mem.write_u32(bs_va + Hvqm4BitStreamLayout::kOffBitCnt, 0u);

    ppc.r[3] = bs_va;
    call(kHvqmGetByteVa);
    CHECK(ppc.r[3] == 0xA5u);
    CHECK(mem.read_u32(bs_va + Hvqm4BitStreamLayout::kOffPtr) == data_va + 1u);

    mem.write_u32(bs_va + Hvqm4BitStreamLayout::kOffPtr, data_va);
    mem.write_u32(bs_va + Hvqm4BitStreamLayout::kOffBitCnt, 0u);
    ppc.r[3] = bs_va; call(kHvqmGetBitVa); CHECK(ppc.r[3] == 1u); // MSB of 0xA5 is 1
    ppc.r[3] = bs_va; call(kHvqmGetBitVa); CHECK(ppc.r[3] == 0u); // next bit is 0
    ppc.r[3] = bs_va; call(kHvqmGetBitVa); CHECK(ppc.r[3] == 1u); // next bit is 1

    // 2. MakeNestMinMax & MotionComp 00/10/01/11
    const uint32_t nest_va = base_va + 0x100u;
    const uint32_t min_va = base_va + 0x140u;
    const uint32_t max_va = base_va + 0x144u;
    for (uint32_t i = 0u; i < 16u; ++i) {
        mem.write_u8(nest_va + i, static_cast<uint8_t>(20u + i * 5u));
    }
    ppc.r[3] = nest_va; ppc.r[4] = min_va; ppc.r[5] = max_va;
    call(kHvqmMakeNestMinMaxVa);
    CHECK(mem.read_u8(min_va) == 20u);
    CHECK(mem.read_u8(max_va) == 95u);
    CHECK(ppc.r[3] == 75u);

    const uint32_t mc_src = base_va + 0x200u;
    const uint32_t mc_dst = base_va + 0x300u;
    for (uint32_t y = 0u; y < 5u; ++y) {
        for (uint32_t x = 0u; x < 5u; ++x) {
            mem.write_u8(mc_src + y * 8u + x, static_cast<uint8_t>(x * 20u + y * 10u));
        }
    }
    ppc.r[3] = mc_dst; ppc.r[4] = mc_src; ppc.r[5] = 8u; call(kHvqmMotionComp00Va);
    CHECK(mem.read_u8(mc_dst) == 0u);
    ppc.r[3] = mc_dst; ppc.r[4] = mc_src; ppc.r[5] = 8u; call(kHvqmMotionComp10Va);
    CHECK(mem.read_u8(mc_dst) == 10u);
    ppc.r[3] = mc_dst; ppc.r[4] = mc_src; ppc.r[5] = 8u; call(kHvqmMotionComp01Va);
    CHECK(mem.read_u8(mc_dst) == 5u);
    ppc.r[3] = mc_dst; ppc.r[4] = mc_src; ppc.r[5] = 8u; call(kHvqmMotionComp11Va);
    CHECK(mem.read_u8(mc_dst) == 15u);

    // 3. HVQM4InitSeqObj, HVQM4BuffSize, Decode I/P/B
    const uint32_t seq_va  = base_va + 0x400u;
    const uint32_t info_va = base_va + 0x440u;
    const uint32_t fb_va   = base_va + 0x500u;
    mem.write_u16(info_va + 0x00u, 640u);
    mem.write_u16(info_va + 0x02u, 480u);
    mem.write_u8(info_va + 0x04u, 1u);
    mem.write_u8(info_va + 0x05u, 1u);

    ppc.r[3] = seq_va; ppc.r[4] = info_va; call(kHvqmInitSeqObjVa);
    CHECK(mem.read_u16(seq_va + Hvqm4SeqObjLayout::kOffWidth) == 640u);
    CHECK(mem.read_u16(seq_va + Hvqm4SeqObjLayout::kOffHeight) == 480u);

    ppc.r[3] = seq_va; call(kHvqmBuffSizeVa);
    CHECK(ppc.r[3] > 4096u);
    CHECK((ppc.r[3] & 31u) == 0u);

    ppc.r[3] = seq_va; ppc.r[5] = fb_va; call(kHvqmDecodeIpicVa);
    CHECK(mem.read_u32(fb_va) == 0x49504943u);
    ppc.r[3] = seq_va; ppc.r[5] = fb_va; call(kHvqmDecodePpicVa);
    CHECK(mem.read_u32(fb_va) == 0x50504943u);
    ppc.r[3] = seq_va; ppc.r[5] = fb_va; call(kHvqmDecodeBpicVa);
    CHECK(mem.read_u32(fb_va) == 0x42504943u);
    CHECK(mem.read_u32(seq_va + Hvqm4SeqObjLayout::kOffFrameCnt) == 3u);

    // Block helper hooks
    call(kHvqmIpicBasisNumDecVa);
    call(kHvqmIpicDcvDecVa);
    call(kHvqmMakeNestVa);
    call(kHvqmWeightImBlockVa);
    call(kHvqmGetAotBasisVa);
    call(kHvqmIpicBlockDecVa);
    call(kHvqmIpicLineDecVa);
    call(kHvqmIpicPlaneDecVa);
    call(kHvqmDecodePbCcVa);
    call(kHvqmGetMcAotBasisVa);
    call(kHvqmMcBlockDecMcNestVa);
    call(kHvqmMcBlockDecDcNestVa);
    call(kHvqmSpreadPbDescMapVa);

    // 4. ProView hooks (all 10)
    call(kProviewHook00Va);
    call(kProviewHook01Va);
    call(kProviewHook02Va);
    call(kProviewHook03Va);
    call(kProviewHook04Va);
    call(kProviewHook05Va);
    call(kProviewHook06Va);
    call(kProviewHook07Va);
    call(kProviewHook08Va);
    call(kProviewHook09Va);
    CHECK(ctx.state.proview_attached);
    CHECK(ctx.state.proview_hook_hits[9u] == 1u);

    std::printf("test_lift_sdk_hvqm4_proview PASSED (%d assertions)\n", g_assertions);
    return 0;
}
