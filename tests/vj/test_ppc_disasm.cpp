#include "vj_ppc_disasm.hpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <string>

using namespace vj::runtime;

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", name);
    }
}

// Clean-room PPC instruction encoders for deterministic unit testing
constexpr uint32_t enc_branch(int32_t offset, bool aa, bool lk) noexcept {
    return (18u << 26u) | (static_cast<uint32_t>(offset) & 0x03FFFFFCu) | (aa ? 2u : 0u) | (lk ? 1u : 0u);
}

constexpr uint32_t enc_bc(uint32_t bo, uint32_t bi, int32_t offset, bool aa, bool lk) noexcept {
    return (16u << 26u) | ((bo & 31u) << 21u) | ((bi & 31u) << 16u) |
           (static_cast<uint32_t>(offset) & 0xFFFCu) | (aa ? 2u : 0u) | (lk ? 1u : 0u);
}

constexpr uint32_t enc_spr(uint32_t xo, uint32_t r, uint32_t spr) noexcept {
    const uint32_t lo5 = spr & 31u;
    const uint32_t hi5 = (spr >> 5u) & 31u;
    return (31u << 26u) | ((r & 31u) << 21u) | (lo5 << 16u) | (hi5 << 11u) | (xo << 1u);
}

constexpr uint32_t enc_psq(uint32_t op, uint32_t fr, uint32_t ra, uint32_t w, uint32_t qr, int32_t d12) noexcept {
    return (op << 26u) | ((fr & 31u) << 21u) | ((ra & 31u) << 16u) |
           ((w & 1u) << 15u) | ((qr & 7u) << 12u) | (static_cast<uint32_t>(d12) & 0xFFFu);
}

constexpr uint32_t enc_ps_a(uint32_t fd, uint32_t fa, uint32_t fb, uint32_t fc, uint32_t xo5, bool rc = false) noexcept {
    return (4u << 26u) | ((fd & 31u) << 21u) | ((fa & 31u) << 16u) |
           ((fb & 31u) << 11u) | ((fc & 31u) << 6u) | ((xo5 & 31u) << 1u) | (rc ? 1u : 0u);
}

constexpr uint32_t enc_ps_x(uint32_t fd, uint32_t fa, uint32_t fb, uint32_t xo10, bool rc = false) noexcept {
    return (4u << 26u) | ((fd & 31u) << 21u) | ((fa & 31u) << 16u) |
           ((fb & 31u) << 11u) | ((xo10 & 0x3FFu) << 1u) | (rc ? 1u : 0u);
}

} // namespace

int main() {
    constexpr uint32_t kBasePc = 0x00004000u;

    // 1. Branches & Target Resolution (b, bl, bne, blr, blrl, bctrl, bcctr)
    {
        const auto d_b = decode_ppc_insn(kBasePc, enc_branch(0x100, false, false));
        check(d_b.category == PpcInsnCategory::Branch && d_b.mnemonic == "b", "branch_b_mnemonic");
        check(d_b.is_branch && !d_b.is_link && d_b.branch_target == 0x00004100u, "branch_b_target");

        const auto d_bl = decode_ppc_insn(kBasePc + 4u, enc_branch(-0x20, false, true));
        check(d_bl.mnemonic == "bl" && d_bl.is_link && d_bl.branch_target == 0x00003FE4u, "branch_bl_negative_target");

        const auto d_bne = decode_ppc_insn(kBasePc + 8u, enc_bc(4u, 2u, 0x18, false, false));
        check(d_bne.mnemonic == "bne" && d_bne.branch_target == 0x00004020u, "branch_bne_target");

        const auto d_blr = decode_ppc_insn(kBasePc, 0x4E800020u);
        check(d_blr.mnemonic == "blr" && d_blr.is_return && d_blr.is_indirect_branch && !d_blr.is_link, "branch_blr");

        const auto d_blrl = decode_ppc_insn(kBasePc, 0x4E800021u);
        check(d_blrl.mnemonic == "blrl" && d_blrl.is_link && d_blrl.is_indirect_branch && !d_blrl.is_return, "branch_blrl");

        const auto d_bctrl = decode_ppc_insn(kBasePc, 0x4E800421u);
        check(d_bctrl.mnemonic == "bctrl" && d_bctrl.is_link && d_bctrl.is_indirect_branch, "branch_bctrl");

        const auto d_bclr = decode_ppc_insn(kBasePc, (19u << 26u) | (12u << 21u) | (2u << 16u) | (16u << 1u));
        check(d_bclr.mnemonic == "bclr" && d_bclr.is_indirect_branch, "branch_bclr");

        const auto d_bcctr = decode_ppc_insn(kBasePc, (19u << 26u) | (12u << 21u) | (2u << 16u) | (528u << 1u));
        check(d_bcctr.mnemonic == "bcctr" && d_bcctr.is_indirect_branch, "branch_bcctr");
    }

    // 2. SPR Moves (mflr, mtlr, mfctr, mtctr, mfgqr0, mtgqr7)
    {
        const auto d_mflr = decode_ppc_insn(kBasePc, enc_spr(339u, 0u, 8u));
        check(d_mflr.category == PpcInsnCategory::Spr && d_mflr.full_text == "mflr r0", "spr_mflr");

        const auto d_mtlr = decode_ppc_insn(kBasePc, enc_spr(467u, 0u, 8u));
        check(d_mtlr.full_text == "mtlr r0", "spr_mtlr");

        const auto d_mfctr = decode_ppc_insn(kBasePc, enc_spr(339u, 3u, 9u));
        check(d_mfctr.full_text == "mfctr r3", "spr_mfctr");

        const auto d_mtctr = decode_ppc_insn(kBasePc, enc_spr(467u, 12u, 9u));
        check(d_mtctr.full_text == "mtctr r12", "spr_mtctr");

        const auto d_mtgqr = decode_ppc_insn(kBasePc, enc_spr(467u, 4u, 919u));
        check(d_mtgqr.full_text == "mtgqr7 r4", "spr_mtgqr7");
    }

    // 3. Integer, Load/Store, and Simplified Mnemonics (nop, li, lis, mr, stwu, lwz, rlwinm)
    {
        const auto d_nop = decode_ppc_insn(kBasePc, 0x60000000u);
        check(d_nop.full_text == "nop", "int_nop");

        const auto d_li = decode_ppc_insn(kBasePc, (14u << 26u) | (3u << 21u) | 0x0010u);
        check(d_li.full_text == "li r3, 0x10", "int_li");

        const auto d_lis = decode_ppc_insn(kBasePc, (15u << 26u) | (4u << 21u) | 0x1234u);
        check(d_lis.full_text == "lis r4, 0x1234", "int_lis");

        const auto d_mr = decode_ppc_insn(kBasePc, (31u << 26u) | (3u << 21u) | (31u << 16u) | (3u << 11u) | (444u << 1u));
        check(d_mr.full_text == "mr r31, r3", "int_mr");

        const auto d_stwu = decode_ppc_insn(kBasePc, (37u << 26u) | (1u << 21u) | (1u << 16u) | 0xFFE0u);
        check(d_stwu.category == PpcInsnCategory::LoadStore && d_stwu.full_text == "stwu r1, -0x20(r1)", "ls_stwu");

        const auto d_lwz = decode_ppc_insn(kBasePc, (32u << 26u) | (5u << 21u) | (3u << 16u) | 0x000Cu);
        check(d_lwz.full_text == "lwz r5, 0xC(r3)", "ls_lwz");

        const auto d_rlwinm = decode_ppc_insn(kBasePc, (21u << 26u) | (3u << 21u) | (4u << 16u) | (2u << 11u) | (0u << 6u) | (29u << 1u));
        check(d_rlwinm.full_text == "rlwinm r4, r3, 2, 0, 29", "int_rlwinm");
    }

    // 4. FPU Single & Double (fmadds, fadd, fmr)
    {
        const uint32_t w_fmadds = (59u << 26u) | (1u << 21u) | (2u << 16u) | (4u << 11u) | (3u << 6u) | (29u << 1u);
        const auto d_fmadds = decode_ppc_insn(kBasePc, w_fmadds);
        check(d_fmadds.category == PpcInsnCategory::Float && d_fmadds.full_text == "fmadds f1, f2, f3, f4", "fpu_fmadds");

        const uint32_t w_fmr = (63u << 26u) | (6u << 21u) | (7u << 11u) | (72u << 1u);
        const auto d_fmr = decode_ppc_insn(kBasePc, w_fmr);
        check(d_fmr.full_text == "fmr f6, f7", "fpu_fmr");
    }

    // 5. Gekko Paired-Singles (psq_l, psq_st, ps_add, ps_madd, ps_muls0, ps_merge00)
    {
        const auto d_psql = decode_ppc_insn(kBasePc, enc_psq(56u, 1u, 3u, 0u, 2u, 0x10));
        check(d_psql.category == PpcInsnCategory::PairedSingles && d_psql.full_text == "psq_l f1, 0x10(r3), 0, qr2", "ps_psq_l");

        const auto d_psqst = decode_ppc_insn(kBasePc, enc_psq(60u, 2u, 4u, 1u, 5u, -8));
        check(d_psqst.full_text == "psq_st f2, -0x8(r4), 1, qr5", "ps_psq_st_neg_disp");

        const auto d_psadd = decode_ppc_insn(kBasePc, enc_ps_a(3u, 1u, 2u, 0u, 21u));
        check(d_psadd.full_text == "ps_add f3, f1, f2", "ps_add");

        const auto d_psmadd = decode_ppc_insn(kBasePc, enc_ps_a(5u, 1u, 3u, 2u, 29u));
        check(d_psmadd.full_text == "ps_madd f5, f1, f2, f3", "ps_madd");

        const auto d_psmuls0 = decode_ppc_insn(kBasePc, enc_ps_a(6u, 1u, 0u, 2u, 12u));
        check(d_psmuls0.full_text == "ps_muls0 f6, f1, f2", "ps_muls0");

        const auto d_psmerge00 = decode_ppc_insn(kBasePc, enc_ps_x(7u, 1u, 2u, 528u));
        check(d_psmerge00.full_text == "ps_merge00 f7, f1, f2", "ps_merge00");
    }

    // 6. Jump-to-Zero & Crash Window Diagnostic Formatter
    {
        const std::array<uint32_t, 6> code = {
            enc_spr(339u, 0u, 8u),       // 0x4000: mflr r0
            0x60000000u,                 // 0x4004: nop
            enc_spr(467u, 12u, 9u),      // 0x4008: mtctr r12
            0x4E800421u,                 // 0x400C: bctrl  <-- LR-4 callsite when LR=0x4010
            0x60000000u,                 // 0x4010: nop
            0x4E800020u                  // 0x4014: blr
        };

        CrashTraceContextOptions opts{};
        opts.pc = 0x00000000u; // Jump-to-zero fault
        opts.lr = 0x00004010u;
        opts.ctr = 0x00000000u;
        opts.sp = 0x003FF000u;
        opts.words_before = 2u;
        opts.words_after = 2u;
        opts.callstack_lrs = {0x00004010u};

        const std::string report = format_crash_trace_context(opts, kBasePc, code.data(), code.size(), true);
        check(report.find("[JUMP-TO-ZERO DETECTED]") != std::string::npos, "crash_jump_to_zero_banner");
        check(report.find("bctrl") != std::string::npos, "crash_identifies_bctrl_callsite");
        check(report.find("[LR-4 CALLSITE]") != std::string::npos, "crash_marks_lr_minus_4");
        check(report.find("mtctr r12") != std::string::npos, "crash_disassembles_context_before_callsite");
        check(report.find("[Callstack LRs]") != std::string::npos, "crash_formats_callstack_lrs");
    }

    std::printf("[test_ppc_disasm] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
