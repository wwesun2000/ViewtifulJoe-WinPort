#include "runtime/vj_ppc_alu_branch_interp.hpp"

#include <cstdint>
#include <iostream>
#include <limits>

namespace {

int g_assertions_passed = 0;
int g_assertions_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_assertions_passed;
    } else {
        ++g_assertions_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

// PowerPC instruction encoders for clean-room unit testing
constexpr uint32_t enc_d(uint32_t op, uint32_t rd, uint32_t ra, int16_t imm) noexcept {
    return (op << 26) | ((rd & 31u) << 21) | ((ra & 31u) << 16) |
           static_cast<uint16_t>(imm);
}

constexpr uint32_t enc_xo(
    uint32_t rd, uint32_t ra, uint32_t rb, uint32_t xo9, bool oe, bool rc
) noexcept {
    return (31u << 26) | ((rd & 31u) << 21) | ((ra & 31u) << 16) | ((rb & 31u) << 11) |
           (oe ? (1u << 10) : 0u) | ((xo9 & 0x1FFu) << 1) | (rc ? 1u : 0u);
}

constexpr uint32_t enc_x(
    uint32_t op, uint32_t rd, uint32_t ra, uint32_t rb, uint32_t xo10, bool rc = false
) noexcept {
    return ((op & 0x3Fu) << 26) | ((rd & 31u) << 21) | ((ra & 31u) << 16) |
           ((rb & 31u) << 11) | ((xo10 & 0x3FFu) << 1) | (rc ? 1u : 0u);
}

constexpr uint32_t enc_m(
    uint32_t op, uint32_t rs, uint32_t ra, uint32_t sh_or_rb, uint32_t mb, uint32_t me, bool rc
) noexcept {
    return ((op & 0x3Fu) << 26) | ((rs & 31u) << 21) | ((ra & 31u) << 16) |
           ((sh_or_rb & 31u) << 11) | ((mb & 31u) << 6) | ((me & 31u) << 1) |
           (rc ? 1u : 0u);
}

constexpr uint32_t enc_b(int32_t disp, bool aa, bool lk) noexcept {
    return (18u << 26) | (static_cast<uint32_t>(disp) & 0x03FFFFFCu) |
           (aa ? 2u : 0u) | (lk ? 1u : 0u);
}

constexpr uint32_t enc_bc(uint32_t bo, uint32_t bi, int16_t bd, bool aa, bool lk) noexcept {
    return (16u << 26) | ((bo & 31u) << 21) | ((bi & 31u) << 16) |
           (static_cast<uint16_t>(bd) & 0xFFFCu) | (aa ? 2u : 0u) | (lk ? 1u : 0u);
}

constexpr uint32_t enc_xl(uint32_t bo, uint32_t bi, uint32_t xo10, bool lk) noexcept {
    return (19u << 26) | ((bo & 31u) << 21) | ((bi & 31u) << 16) |
           ((xo10 & 0x3FFu) << 1) | (lk ? 1u : 0u);
}

constexpr uint32_t enc_cmpi(uint32_t crfd, uint32_t ra, int16_t simm) noexcept {
    return (11u << 26) | ((crfd & 7u) << 23) | ((ra & 31u) << 16) |
           static_cast<uint16_t>(simm);
}

constexpr uint32_t enc_cmpli(uint32_t crfd, uint32_t ra, uint16_t uimm) noexcept {
    return (10u << 26) | ((crfd & 7u) << 23) | ((ra & 31u) << 16) | uimm;
}

constexpr uint32_t enc_cmp(uint32_t crfd, uint32_t ra, uint32_t rb, bool is_unsigned) noexcept {
    return (31u << 26) | ((crfd & 7u) << 23) | ((ra & 31u) << 16) |
           ((rb & 31u) << 11) | ((is_unsigned ? 32u : 0u) << 1);
}

constexpr uint32_t enc_spr(uint32_t reg, uint32_t spr, uint32_t xo10) noexcept {
    const uint32_t lo = spr & 0x1Fu;
    const uint32_t hi = (spr >> 5) & 0x1Fu;
    return (31u << 26) | ((reg & 31u) << 21) | (lo << 16) | (hi << 11) | (xo10 << 1);
}

void test_add_sub_carry_overflow() {
    using namespace vj::runtime;
    VjPpcAluBranchInterp interp;
    PPCContext ctx{};
    ctx.pc = 0x00001000u;

    // addi with rA=0 loads immediate directly (ignores r0 value)
    ctx.r[0] = 0x12345678u;
    auto res = interp.execute(ctx, enc_d(14u, 3u, 0u, -12));
    CHECK(res.status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[3] == static_cast<uint32_t>(-12));
    CHECK(ctx.pc == 0x00001004u);

    // addis with rA=3 adds (imm << 16)
    res = interp.execute(ctx, enc_d(15u, 4u, 3u, 2));
    CHECK(res.status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[4] == static_cast<uint32_t>(-12 + (2 << 16)));

    // addic. sets CA on wraparound and updates CR0
    ctx.r[5] = 0xFFFFFFFEu;
    res = interp.execute(ctx, enc_d(13u, 6u, 5u, 5));
    CHECK(ctx.r[6] == 3u);
    CHECK(ctx.get_ca());
    CHECK(res.wrote_xer && res.wrote_cr);
    CHECK(ctx.cr[0] == 0x4u); // GT, SO=0

    // addo. signed overflow (INT32_MAX + 1) latches XER[OV] & XER[SO] and propagates SO to CR0
    ctx.r[7] = 0x7FFFFFFFu;
    ctx.r[8] = 1u;
    res = interp.execute(ctx, enc_xo(9u, 7u, 8u, 266u, true, true));
    CHECK(ctx.r[9] == 0x80000000u);
    CHECK(VjPpcAluBranchInterp::get_xer_ov(ctx));
    CHECK(ctx.get_so());
    CHECK(res.overflow_occurred);
    CHECK(ctx.cr[0] == 0x9u); // LT (0x8) | SO (0x1)

    // Subsequent addo without overflow clears OV but preserves sticky SO
    ctx.r[7] = 10u;
    ctx.r[8] = 20u;
    res = interp.execute(ctx, enc_xo(9u, 7u, 8u, 266u, true, true));
    CHECK(ctx.r[9] == 30u);
    CHECK(!VjPpcAluBranchInterp::get_xer_ov(ctx));
    CHECK(ctx.get_so());
    CHECK(!res.overflow_occurred);
    CHECK(ctx.cr[0] == 0x5u); // GT (0x4) | sticky SO (0x1)

    // mcrxr transfers XER[0..3] to cr[3] and clears XER[0..3]
    res = interp.execute(ctx, enc_x(31u, 3u << 2, 0u, 0u, 512u));
    CHECK(res.status == AluBranchExecStatus::Executed);
    CHECK(ctx.cr[3] == 0xAu); // SO(8) | CA(2)
    CHECK(!ctx.get_so());
    CHECK(!ctx.get_ca());

    // 64-bit multi-word addition using addc + adde
    ctx.r[10] = 0xFFFFFFFFu; // low A
    ctx.r[11] = 0x00000001u; // high A
    ctx.r[12] = 0x00000005u; // low B
    ctx.r[13] = 0x00000002u; // high B
    CHECK(interp.execute(ctx, enc_xo(14u, 10u, 12u, 10u, false, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[14] == 4u);
    CHECK(ctx.get_ca());
    CHECK(interp.execute(ctx, enc_xo(15u, 11u, 13u, 138u, false, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[15] == 4u);
    CHECK(!ctx.get_ca());

    // subfc + subfe (64-bit subtraction: {r11:r10} - {r13:r12})
    ctx.r[10] = 0x00000002u; // low minuend
    ctx.r[11] = 0x00000005u; // high minuend
    ctx.r[12] = 0x00000007u; // low subtrahend
    ctx.r[13] = 0x00000001u; // high subtrahend
    CHECK(interp.execute(ctx, enc_xo(14u, 12u, 10u, 8u, false, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[14] == 0xFFFFFFFBu);
    CHECK(!ctx.get_ca()); // borrow occurred
    CHECK(interp.execute(ctx, enc_xo(15u, 13u, 11u, 136u, false, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[15] == 3u);
    CHECK(ctx.get_ca());

    // subfic rD, rA, SIMM
    ctx.r[3] = 10u;
    CHECK(interp.execute(ctx, enc_d(8u, 4u, 3u, 10)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[4] == 0u);
    CHECK(ctx.get_ca());

    // nego on INT32_MIN triggers overflow
    ctx.r[3] = 0x80000000u;
    res = interp.execute(ctx, enc_xo(4u, 3u, 0u, 104u, true, false));
    CHECK(ctx.r[4] == 0x80000000u);
    CHECK(res.overflow_occurred);
    CHECK(VjPpcAluBranchInterp::get_xer_ov(ctx));
}

void test_rotate_mask_and_cntlzw() {
    using namespace vj::runtime;
    VjPpcAluBranchInterp interp;
    PPCContext ctx{};
    ctx.pc = 0x00002000u;

    // Mask helper checks (standard & wrap-around)
    CHECK(VjPpcAluBranchInterp::make_ppc_mask(0u, 31u) == 0xFFFFFFFFu);
    CHECK(VjPpcAluBranchInterp::make_ppc_mask(24u, 31u) == 0x000000FFu);
    CHECK(VjPpcAluBranchInterp::make_ppc_mask(28u, 3u) == 0xF000000Fu);

    // rlwinm: extract byte [8..15] into LSB (SH=16, MB=24, ME=31)
    ctx.r[3] = 0x12AB3456u;
    CHECK(interp.execute(ctx, enc_m(21u, 3u, 4u, 16u, 24u, 31u, true)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[4] == 0x000000ABu);
    CHECK(ctx.cr[0] == 0x4u);

    // rlwinm wrap-around mask (MB=28, ME=3)
    ctx.r[3] = 0xA123456Bu;
    CHECK(interp.execute(ctx, enc_m(21u, 3u, 5u, 0u, 28u, 3u, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[5] == 0xA000000Bu);

    // rlwimi: insert low 8 bits of r3 into bits [8..15] of r6 (SH=16, MB=8, ME=15)
    ctx.r[3] = 0x000000CDu;
    ctx.r[6] = 0xFF001122u;
    CHECK(interp.execute(ctx, enc_m(20u, 3u, 6u, 16u, 8u, 15u, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[6] == 0xFFCD1122u);

    // rlwnm: variable rotate by rB[27..31]
    ctx.r[3] = 0x80000001u;
    ctx.r[7] = 4u;
    CHECK(interp.execute(ctx, enc_m(23u, 3u, 8u, 7u, 0u, 31u, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[8] == 0x00000018u);

    // cntlzw edge cases: 0 -> 32, MSB set -> 0, LSB set -> 31
    ctx.r[3] = 0u;
    CHECK(interp.execute(ctx, enc_x(31u, 3u, 9u, 0u, 26u, true)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[9] == 32u);
    CHECK(ctx.cr[0] == 0x4u);

    ctx.r[3] = 0x80000000u;
    CHECK(interp.execute(ctx, enc_x(31u, 3u, 9u, 0u, 26u, true)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[9] == 0u);
    CHECK(ctx.cr[0] == 0x2u); // EQ

    ctx.r[3] = 1u;
    CHECK(interp.execute(ctx, enc_x(31u, 3u, 9u, 0u, 26u, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[9] == 31u);

    // srawi negative with dropped 1-bit sets CA; negative without dropped 1-bit clears CA
    ctx.r[3] = static_cast<uint32_t>(-5); // ...11111011
    CHECK(interp.execute(ctx, enc_x(31u, 3u, 10u, 1u, 824u, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[10] == static_cast<uint32_t>(-3));
    CHECK(ctx.get_ca());

    ctx.r[3] = static_cast<uint32_t>(-4); // ...11111100
    CHECK(interp.execute(ctx, enc_x(31u, 3u, 10u, 2u, 824u, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[10] == static_cast<uint32_t>(-1));
    CHECK(!ctx.get_ca());
}

void test_mul_div_edge_cases() {
    using namespace vj::runtime;
    VjPpcAluBranchInterp interp;
    PPCContext ctx{};
    ctx.pc = 0x00003000u;

    // mulhw (signed high 32 bits)
    ctx.r[3] = static_cast<uint32_t>(-0x10000000);
    ctx.r[4] = 0x00000020u;
    CHECK(interp.execute(ctx, enc_x(31u, 5u, 3u, 4u, 75u, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[5] == 0xFFFFFFFEu);

    // mulhwu (unsigned high 32 bits)
    ctx.r[3] = 0x80000000u;
    ctx.r[4] = 4u;
    CHECK(interp.execute(ctx, enc_x(31u, 5u, 3u, 4u, 11u, false)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[5] == 2u);

    // mullwo overflow detection
    ctx.r[3] = 0x40000000u;
    ctx.r[4] = 4u;
    auto res = interp.execute(ctx, enc_xo(5u, 3u, 4u, 235u, true, false));
    CHECK(ctx.r[5] == 0u);
    CHECK(res.overflow_occurred);
    CHECK(VjPpcAluBranchInterp::get_xer_ov(ctx));

    // divwo normal signed division clears OV
    ctx.r[3] = static_cast<uint32_t>(-100);
    ctx.r[4] = 7u;
    res = interp.execute(ctx, enc_xo(5u, 3u, 4u, 491u, true, true));
    CHECK(ctx.r[5] == static_cast<uint32_t>(-14));
    CHECK(!res.overflow_occurred);
    CHECK(!VjPpcAluBranchInterp::get_xer_ov(ctx));

    // divwo INT32_MIN / -1 (no UB, sets OV and sticky SO)
    ctx.xer = 0u;
    ctx.r[3] = static_cast<uint32_t>(std::numeric_limits<int32_t>::min());
    ctx.r[4] = 0xFFFFFFFFu;
    res = interp.execute(ctx, enc_xo(5u, 3u, 4u, 491u, true, true));
    CHECK(res.status == AluBranchExecStatus::Executed);
    CHECK(res.overflow_occurred);
    CHECK(VjPpcAluBranchInterp::get_xer_ov(ctx));
    CHECK(ctx.get_so());
    CHECK((ctx.cr[0] & 0x1u) != 0u);

    // divw divide-by-zero (no UB)
    ctx.xer = 0u;
    ctx.r[3] = 42u;
    ctx.r[4] = 0u;
    res = interp.execute(ctx, enc_xo(5u, 3u, 4u, 491u, true, false));
    CHECK(res.overflow_occurred);
    CHECK(ctx.r[5] == 0u);

    // divwu normal & divide-by-zero
    ctx.xer = 0u;
    ctx.r[3] = 0x80000000u;
    ctx.r[4] = 2u;
    res = interp.execute(ctx, enc_xo(5u, 3u, 4u, 459u, true, false));
    CHECK(ctx.r[5] == 0x40000000u);
    CHECK(!res.overflow_occurred);

    ctx.r[4] = 0u;
    res = interp.execute(ctx, enc_xo(5u, 3u, 4u, 459u, true, false));
    CHECK(ctx.r[5] == 0u);
    CHECK(res.overflow_occurred);
}

void test_compare_cr_and_branches() {
    using namespace vj::runtime;
    VjPpcAluBranchInterp interp;
    PPCContext ctx{};
    ctx.pc = 0x00004000u;

    // Signed vs unsigned compare on 0xFFFFFFFF vs 1
    ctx.r[3] = 0xFFFFFFFFu;
    ctx.r[4] = 1u;
    CHECK(interp.execute(ctx, enc_cmp(2u, 3u, 4u, false)).status == AluBranchExecStatus::Executed);
    CHECK(interp.execute(ctx, enc_cmp(3u, 3u, 4u, true)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.cr[2] == 0x8u);
    CHECK(ctx.cr[3] == 0x4u);

    // cmpi & cmpli
    CHECK(interp.execute(ctx, enc_cmpi(4u, 3u, -1)).status == AluBranchExecStatus::Executed);
    CHECK(interp.execute(ctx, enc_cmpli(5u, 4u, 1u)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.cr[4] == 0x2u); // EQ
    CHECK(ctx.cr[5] == 0x2u); // EQ

    // CR logical ops: crand, crxor on specific CR bits
    // CR2.LT is bit 8 (true), CR3.GT is bit 13 (true), CR3.LT is bit 12 (false)
    CHECK(interp.execute(ctx, enc_x(19u, 28u, 8u, 13u, 257u)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.get_cr_bit(28u));
    CHECK(interp.execute(ctx, enc_x(19u, 29u, 8u, 12u, 193u)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.get_cr_bit(29u));
    CHECK(interp.execute(ctx, enc_x(19u, 30u, 8u, 13u, 193u)).status == AluBranchExecStatus::Executed);
    CHECK(!ctx.get_cr_bit(30u));

    // bdnz loop countdown (BO=16, BI=0, BD=-8): runs 4 iterations then falls through
    ctx.ctr = 4u;
    const uint32_t loop_pc = 0x00005008u;
    int taken_count = 0;
    for (int i = 0; i < 4; ++i) {
        ctx.pc = loop_pc;
        auto bres = interp.execute(ctx, enc_bc(16u, 0u, -8, false, false));
        CHECK(bres.branch.is_branch);
        CHECK(bres.branch.is_conditional);
        CHECK(bres.branch.static_predicted_taken); // backward branch with y=0
        if (bres.branch.actual_taken) {
            ++taken_count;
            CHECK(ctx.pc == 0x00005000u);
        } else {
            CHECK(ctx.pc == 0x0000500Cu);
        }
    }
    CHECK(taken_count == 3);
    CHECK(ctx.ctr == 0u);
    CHECK(interp.stats().conditional_branches == 4u);
    CHECK(interp.stats().static_correct == 3u);
    CHECK(interp.stats().static_mispredicts == 1u);

    // bl + bclr return round-trip
    ctx.pc = 0x00006000u;
    auto bl_res = interp.execute(ctx, enc_b(0x100, false, true)); // bl +0x100
    CHECK(bl_res.branch.actual_taken);
    CHECK(ctx.lr == 0x00006004u);
    CHECK(ctx.pc == 0x00006100u);

    // Conditional bclr on CR2.LT (bit 8 == true): BO=12 (branch if CR bit set)
    auto ret_res = interp.execute(ctx, enc_xl(12u, 8u, 16u, false));
    CHECK(ret_res.branch.actual_taken);
    CHECK(ret_res.branch.is_indirect);
    CHECK(!ret_res.branch.static_predicted_taken); // indirect with y=0 -> not taken
    CHECK(ctx.pc == 0x00006004u);

    // bcctrl (jump to CTR and link): preserves target CTR while writing new LR
    ctx.ctr = 0x00007203u; // low 2 bits masked off by ISA
    ctx.pc = 0x00006010u;
    auto ctr_res = interp.execute(ctx, enc_xl(20u, 0u, 528u, true)); // bctrl
    CHECK(ctr_res.branch.actual_taken);
    CHECK(ctx.pc == 0x00007200u);
    CHECK(ctx.lr == 0x00006014u);

    // mtspr / mfspr for CTR and LR
    ctx.r[20] = 0x00009000u;
    CHECK(interp.execute(ctx, enc_spr(20u, 9u, 467u)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.ctr == 0x00009000u);
    CHECK(interp.execute(ctx, enc_spr(21u, 9u, 339u)).status == AluBranchExecStatus::Executed);
    CHECK(ctx.r[21] == 0x00009000u);

    // Unsupported opcode returns UnsupportedInstruction without advancing PC
    const uint32_t saved_pc = ctx.pc;
    auto unk = interp.execute(ctx, 0x00000000u);
    CHECK(unk.status == AluBranchExecStatus::UnsupportedInstruction);
    CHECK(ctx.pc == saved_pc);
}

} // namespace

int main() {
    test_add_sub_carry_overflow();
    test_rotate_mask_and_cntlzw();
    test_mul_div_edge_cases();
    test_compare_cr_and_branches();

    std::cout << "VjPpcAluBranchInterp tests: "
              << g_assertions_passed << " passed, "
              << g_assertions_failed << " failed.\n";
    return (g_assertions_failed == 0) ? 0 : 1;
}
