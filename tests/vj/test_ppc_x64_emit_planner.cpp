#include "runtime/vj_ppc_x64_emit_planner.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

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

#define CHECK(expr) check((expr), #expr, __LINE__)

vj::runtime::PredecodedInsn make_alu(uint32_t pc, uint32_t read_g, uint32_t write_g, uint32_t read_f = 0u, uint32_t write_f = 0u) {
    vj::runtime::PredecodedInsn p{};
    p.pc = pc;
    p.kind = vj::runtime::PredecodedOpKind::Integer;
    p.gpr_read_mask = read_g;
    p.gpr_write_mask = write_g;
    p.fpr_read_mask = read_f;
    p.fpr_write_mask = write_f;
    return p;
}

vj::runtime::PredecodedInsn make_call(uint32_t pc) {
    vj::runtime::PredecodedInsn p{};
    p.pc = pc;
    p.primary_op = 18u;
    p.kind = vj::runtime::PredecodedOpKind::BranchDirect;
    p.writes_lr = true;
    return p;
}

vj::runtime::PredecodedInsn make_lwz(uint32_t pc, uint32_t rd, uint32_t ra) {
    vj::runtime::PredecodedInsn p{};
    p.pc = pc;
    p.primary_op = 32u;
    p.raw_word = (32u << 26) | ((rd & 31u) << 21) | ((ra & 31u) << 16);
    p.kind = vj::runtime::PredecodedOpKind::Load;
    p.gpr_read_mask = uint32_t{1u} << ra;
    p.gpr_write_mask = uint32_t{1u} << rd;
    p.reads_memory = true;
    return p;
}

vj::runtime::PredecodedInsn make_stw(uint32_t pc, uint32_t rs, uint32_t ra) {
    vj::runtime::PredecodedInsn p{};
    p.pc = pc;
    p.primary_op = 36u;
    p.raw_word = (36u << 26) | ((rs & 31u) << 21) | ((ra & 31u) << 16);
    p.kind = vj::runtime::PredecodedOpKind::Store;
    p.gpr_read_mask = (uint32_t{1u} << rs) | (uint32_t{1u} << ra);
    p.writes_memory = true;
    return p;
}

vj::runtime::PredecodedInsn make_bitwise_or(uint32_t pc, uint32_t ra, uint32_t rs, uint32_t rb) {
    vj::runtime::PredecodedInsn p{};
    p.pc = pc;
    p.primary_op = 31u;
    p.extended_op = 444u;
    p.raw_word = (31u << 26) | ((rs & 31u) << 21) | ((ra & 31u) << 16) | ((rb & 31u) << 11) | (444u << 1);
    p.kind = vj::runtime::PredecodedOpKind::Integer;
    p.gpr_read_mask = (uint32_t{1u} << rs) | (uint32_t{1u} << rb);
    p.gpr_write_mask = uint32_t{1u} << ra;
    return p;
}

void test_win64_volatile_nonvolatile_and_call_crossing() {
    using namespace vj::runtime;
    VjPpcX64EmitPlanner planner;

    // r3 is live across a call (0..2); r4 is short-lived before call (0..0)
    // f1 is live across a call (0..2); f2 is short-lived (0..0)
    std::vector<PredecodedInsn> insns = {
        make_alu(0x1000u, 0u, (1u << 3u) | (1u << 4u), 0u, (1u << 1u) | (1u << 2u)),
        make_call(0x1004u),
        make_alu(0x1008u, (1u << 3u), (1u << 5u), (1u << 1u), 0u)
    };

    const X64EmitPlan plan = planner.plan_block(insns);
    CHECK(plan.has_calls);
    CHECK(plan.gpr_spills == 0u);
    CHECK(plan.xmm_spills == 0u);
    CHECK(plan.stack_frame_bytes >= 32u);
    CHECK((plan.stack_frame_bytes % 16u) == 0u);

    bool checked_r3 = false;
    bool checked_r4 = false;
    for (const auto& iv : plan.gpr_allocs) {
        if (iv.ppc_reg == 3u) {
            CHECK(iv.crosses_call);
            CHECK(!iv.is_spilled);
            CHECK(!VjPpcX64EmitPlanner::is_win64_volatile_gpr(iv.host_reg));
            checked_r3 = true;
        }
        if (iv.ppc_reg == 4u) {
            CHECK(!iv.crosses_call);
            CHECK(!iv.is_spilled);
            CHECK(VjPpcX64EmitPlanner::is_win64_volatile_gpr(iv.host_reg));
            checked_r4 = true;
        }
    }
    CHECK(checked_r3 && checked_r4);

    bool checked_f1 = false;
    bool checked_f2 = false;
    for (const auto& iv : plan.xmm_allocs) {
        if (iv.ppc_reg == 1u) {
            CHECK(iv.crosses_call);
            CHECK(!VjPpcX64EmitPlanner::is_win64_volatile_xmm(iv.host_reg));
            checked_f1 = true;
        }
        if (iv.ppc_reg == 2u) {
            CHECK(!iv.crosses_call);
            CHECK(VjPpcX64EmitPlanner::is_win64_volatile_xmm(iv.host_reg));
            checked_f2 = true;
        }
    }
    CHECK(checked_f1 && checked_f2);
}

void test_pressure_eviction_and_spill_slots() {
    using namespace vj::runtime;
    // Default reserved GPRs: RSP, RCX, RDX -> 13 allocatable GPRs.
    // Keep 16 PPC GPRs (r0..r15) simultaneously live across indices 0..16 -> must spill 3 GPRs!
    std::vector<PredecodedInsn> insns;
    for (uint32_t i = 0; i < 16u; ++i) {
        insns.push_back(make_alu(0x2000u + i * 4u, 0u, uint32_t{1u} << i));
    }
    // Use all 16 at the end (r0 expires earliest at 16, r15 at 17, etc. - vary ends to test eviction)
    insns.push_back(make_alu(0x2040u, 0x0000FFFFu, 0u));

    VjPpcX64EmitPlanner planner;
    const X64EmitPlan plan = planner.plan_block(insns);

    CHECK(plan.gpr_allocs.size() == 16u);
    CHECK(plan.gpr_spills == 3u);
    CHECK(plan.stack_frame_bytes >= 24u);
    CHECK((plan.stack_frame_bytes % 16u) == 0u);

    uint32_t non_spilled = 0u;
    uint32_t spilled = 0u;
    for (const auto& iv : plan.gpr_allocs) {
        if (iv.is_spilled) {
            CHECK(iv.host_reg == 0xFFu);
            CHECK(iv.spill_slot_offset >= 0);
            ++spilled;
        } else {
            CHECK(iv.host_reg < 16u);
            CHECK(iv.host_reg != 4u && iv.host_reg != 1u && iv.host_reg != 2u);
            ++non_spilled;
        }
    }
    CHECK(non_spilled == 13u);
    CHECK(spilled == 3u);
}

void test_bswap32_endian_elision_pass() {
    using namespace vj::runtime;
    std::vector<PredecodedInsn> insns = {
        make_lwz(0x3000u, 5u, 3u),              // 0: lwz r5, 0(r3)
        make_stw(0x3004u, 5u, 4u),              // 1: stw r5, 0(r4) -> direct copy pair elision
        make_lwz(0x3008u, 6u, 3u),              // 2: lwz r6, 0(r3)
        make_lwz(0x300Cu, 7u, 3u),              // 3: lwz r7, 0(r3)
        make_bitwise_or(0x3010u, 8u, 6u, 7u),   // 4: or r8, r6, r7 -> endian-neutral bitwise
        make_stw(0x3014u, 8u, 4u),              // 5: stw r8, 0(r4) -> bitwise pass-through elision
        make_lwz(0x3018u, 9u, 3u),              // 6: lwz r9, 0(r3)
        make_alu(0x301Cu, (1u << 9u), (1u << 9u)), // 7: modifies r9 arithmetically -> breaks elision
        make_stw(0x3020u, 9u, 4u)               // 8: stw r9, 0(r4) -> NOT elided
    };

    VjPpcX64EmitPlanner planner;
    const X64EmitPlan plan = planner.plan_block(insns);

    CHECK(plan.endian_hints.size() == 2u);
    CHECK(plan.elided_bswap_count == 4u);
    CHECK(plan.endian_hints[0].kind == X64EmitEndianHintKind::ElideLoadStoreCopyPair);
    CHECK(plan.endian_hints[0].load_insn_idx == 0u && plan.endian_hints[0].store_insn_idx == 1u);
    CHECK(plan.endian_hints[1].kind == X64EmitEndianHintKind::ElideBitwisePassThrough);
    CHECK(plan.endian_hints[1].store_insn_idx == 5u && plan.endian_hints[1].ppc_gpr == 8u);
}

} // namespace

int main() {
    test_win64_volatile_nonvolatile_and_call_crossing();
    test_pressure_eviction_and_spill_slots();
    test_bswap32_endian_elision_pass();

    std::cout << "VjPpcX64EmitPlanner tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
