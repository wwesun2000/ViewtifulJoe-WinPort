#include "runtime/vj_ppc_alu_branch_interp.hpp"

#include <bit>
#include <limits>

namespace vj::runtime {

namespace {

[[nodiscard]] constexpr uint32_t field_op(uint32_t w) noexcept { return (w >> 26) & 0x3Fu; }
[[nodiscard]] constexpr uint32_t field_rd(uint32_t w) noexcept { return (w >> 21) & 0x1Fu; }
[[nodiscard]] constexpr uint32_t field_rs(uint32_t w) noexcept { return (w >> 21) & 0x1Fu; }
[[nodiscard]] constexpr uint32_t field_ra(uint32_t w) noexcept { return (w >> 16) & 0x1Fu; }
[[nodiscard]] constexpr uint32_t field_rb(uint32_t w) noexcept { return (w >> 11) & 0x1Fu; }
[[nodiscard]] constexpr uint32_t field_sh(uint32_t w) noexcept { return (w >> 11) & 0x1Fu; }
[[nodiscard]] constexpr uint32_t field_mb(uint32_t w) noexcept { return (w >> 6) & 0x1Fu; }
[[nodiscard]] constexpr uint32_t field_me(uint32_t w) noexcept { return (w >> 1) & 0x1Fu; }
[[nodiscard]] constexpr uint32_t field_xo10(uint32_t w) noexcept { return (w >> 1) & 0x3FFu; }
[[nodiscard]] constexpr uint32_t field_xo9(uint32_t w) noexcept { return (w >> 1) & 0x1FFu; }
[[nodiscard]] constexpr bool field_oe(uint32_t w) noexcept { return ((w >> 10) & 1u) != 0u; }
[[nodiscard]] constexpr bool field_rc(uint32_t w) noexcept { return (w & 1u) != 0u; }
[[nodiscard]] constexpr bool field_aa(uint32_t w) noexcept { return ((w >> 1) & 1u) != 0u; }
[[nodiscard]] constexpr bool field_lk(uint32_t w) noexcept { return (w & 1u) != 0u; }

[[nodiscard]] constexpr uint32_t field_uimm(uint32_t w) noexcept { return w & 0xFFFFu; }

[[nodiscard]] constexpr int32_t field_simm(uint32_t w) noexcept {
    return static_cast<int32_t>(static_cast<int16_t>(w & 0xFFFFu));
}

[[nodiscard]] constexpr int32_t sign_extend_26(uint32_t v) noexcept {
    const uint32_t masked = v & 0x03FFFFFFu;
    if ((masked & 0x02000000u) != 0u) {
        return static_cast<int32_t>(masked | 0xFC000000u);
    }
    return static_cast<int32_t>(masked);
}

[[nodiscard]] constexpr uint32_t decode_spr(uint32_t w) noexcept {
    const uint32_t lo = (w >> 16) & 0x1Fu;
    const uint32_t hi = (w >> 11) & 0x1Fu;
    return (hi << 5) | lo;
}

[[nodiscard]] constexpr bool signed_fits_i32(int64_t v) noexcept {
    return v >= static_cast<int64_t>(std::numeric_limits<int32_t>::min()) &&
           v <= static_cast<int64_t>(std::numeric_limits<int32_t>::max());
}

[[nodiscard]] constexpr size_t bht_index(uint32_t pc) noexcept {
    return static_cast<size_t>((pc >> 2) & (VjPpcAluBranchInterp::kBhtSize - 1u));
}

} // namespace

VjPpcAluBranchInterp::VjPpcAluBranchInterp() noexcept {
    reset_predictor();
}

void VjPpcAluBranchInterp::reset_predictor() noexcept {
    // Initialize 2-bit saturating counters to weakly taken (2).
    bht_.fill(uint8_t{2u});
    stats_ = AluBranchPredictorStats{};
}

void VjPpcAluBranchInterp::set_xer_ov(PPCContext& ctx, bool overflow) noexcept {
    if (overflow) {
        ctx.xer |= (kPpcXerOvBit | kPpcXerSoBit);
    } else {
        ctx.xer &= ~kPpcXerOvBit;
    }
}

bool VjPpcAluBranchInterp::predict_static_branch(
    uint32_t bo,
    int32_t displacement,
    bool is_indirect
) noexcept {
    if ((bo & 0x14u) == 0x14u) {
        return true;
    }
    const bool y_bit = (bo & 0x01u) != 0u;
    if (is_indirect) {
        return y_bit;
    }
    const bool backward = displacement < 0;
    return y_bit ? !backward : backward;
}

void VjPpcAluBranchInterp::record_branch_outcome(
    uint32_t pc,
    bool is_conditional,
    bool is_indirect,
    bool static_pred,
    bool actual_taken,
    AluBranchExecResult& out
) noexcept {
    out.branch.is_branch = true;
    out.branch.is_conditional = is_conditional;
    out.branch.is_indirect = is_indirect;
    out.branch.static_predicted_taken = static_pred;
    out.branch.actual_taken = actual_taken;
    out.branch.static_correct = (static_pred == actual_taken);

    stats_.total_branches += 1u;
    if (actual_taken) {
        stats_.branches_taken += 1u;
    }

    if (!is_conditional) {
        out.branch.dynamic_predicted_taken = true;
        out.branch.dynamic_correct = true;
        stats_.static_correct += 1u;
        stats_.dynamic_correct += 1u;
        return;
    }

    stats_.conditional_branches += 1u;
    const size_t idx = bht_index(pc);
    const uint8_t ctr = bht_[idx];
    const bool dyn_pred = ctr >= 2u;
    out.branch.dynamic_predicted_taken = dyn_pred;
    out.branch.dynamic_correct = (dyn_pred == actual_taken);

    if (out.branch.static_correct) {
        stats_.static_correct += 1u;
    } else {
        stats_.static_mispredicts += 1u;
    }
    if (out.branch.dynamic_correct) {
        stats_.dynamic_correct += 1u;
    } else {
        stats_.dynamic_mispredicts += 1u;
    }

    if (actual_taken) {
        if (ctr < 3u) {
            bht_[idx] = static_cast<uint8_t>(ctr + 1u);
        }
    } else {
        if (ctr > 0u) {
            bht_[idx] = static_cast<uint8_t>(ctr - 1u);
        }
    }
}

bool VjPpcAluBranchInterp::execute_branch_b(
    PPCContext& ctx,
    uint32_t word,
    AluBranchExecResult& out
) noexcept {
    const uint32_t pc = ctx.pc;
    const int32_t disp = sign_extend_26(word & 0x03FFFFFCu);
    const bool aa = field_aa(word);
    const bool lk = field_lk(word);

    if (lk) {
        ctx.lr = pc + 4u;
    }
    const uint32_t target = aa ? static_cast<uint32_t>(disp)
                               : static_cast<uint32_t>(pc + static_cast<uint32_t>(disp));
    ctx.pc = target;
    record_branch_outcome(pc, false, false, true, true, out);
    return true;
}

bool VjPpcAluBranchInterp::execute_branch_bc(
    PPCContext& ctx,
    uint32_t word,
    AluBranchExecResult& out
) noexcept {
    const uint32_t pc = ctx.pc;
    const uint32_t bo = field_rd(word);
    const uint32_t bi = field_ra(word);
    const int32_t bd = field_simm(word & 0xFFFCu);
    const bool aa = field_aa(word);
    const bool lk = field_lk(word);

    const bool is_uncond = (bo & 0x14u) == 0x14u;
    const bool static_pred = predict_static_branch(bo, bd, false);

    if ((bo & 0x04u) == 0u) {
        ctx.ctr -= 1u;
    }
    const bool ctr_ok = ((bo & 0x04u) != 0u) ||
                        ((ctx.ctr != 0u) ^ ((bo & 0x02u) != 0u));
    const bool cond_ok = ((bo & 0x10u) != 0u) ||
                         (ctx.get_cr_bit(bi) == ((bo & 0x08u) != 0u));
    const bool taken = ctr_ok && cond_ok;

    if (lk) {
        ctx.lr = pc + 4u;
    }
    const uint32_t target = aa ? static_cast<uint32_t>(bd)
                               : static_cast<uint32_t>(pc + static_cast<uint32_t>(bd));
    ctx.pc = taken ? target : (pc + 4u);
    record_branch_outcome(pc, !is_uncond, false, static_pred, taken, out);
    return true;
}

bool VjPpcAluBranchInterp::execute_op19(
    PPCContext& ctx,
    uint32_t word,
    AluBranchExecResult& out
) noexcept {
    const uint32_t xo = field_xo10(word);
    const uint32_t pc = ctx.pc;

    if (xo == 16u) {
        // bclr / bclrl
        const uint32_t bo = field_rd(word);
        const uint32_t bi = field_ra(word);
        const bool lk = field_lk(word);
        const bool is_uncond = (bo & 0x14u) == 0x14u;
        const bool static_pred = predict_static_branch(bo, 0, true);
        const uint32_t target = ctx.lr & ~3u;

        if ((bo & 0x04u) == 0u) {
            ctx.ctr -= 1u;
        }
        const bool ctr_ok = ((bo & 0x04u) != 0u) ||
                            ((ctx.ctr != 0u) ^ ((bo & 0x02u) != 0u));
        const bool cond_ok = ((bo & 0x10u) != 0u) ||
                             (ctx.get_cr_bit(bi) == ((bo & 0x08u) != 0u));
        const bool taken = ctr_ok && cond_ok;

        if (lk) {
            ctx.lr = pc + 4u;
        }
        ctx.pc = taken ? target : (pc + 4u);
        record_branch_outcome(pc, !is_uncond, true, static_pred, taken, out);
        return true;
    }

    if (xo == 528u) {
        // bcctr / bcctrl (CTR is never decremented)
        const uint32_t bo = field_rd(word);
        const uint32_t bi = field_ra(word);
        const bool lk = field_lk(word);
        const bool is_uncond = (bo & 0x10u) != 0u;
        const bool static_pred = predict_static_branch(bo | 0x04u, 0, true);
        const uint32_t target = ctx.ctr & ~3u;

        const bool cond_ok = ((bo & 0x10u) != 0u) ||
                             (ctx.get_cr_bit(bi) == ((bo & 0x08u) != 0u));
        if (lk) {
            ctx.lr = pc + 4u;
        }
        ctx.pc = cond_ok ? target : (pc + 4u);
        record_branch_outcome(pc, !is_uncond, true, static_pred, cond_ok, out);
        return true;
    }

    if (xo == 0u) {
        // mcrf crfD, crfS
        const uint32_t crfd = (word >> 23) & 7u;
        const uint32_t crfs = (word >> 18) & 7u;
        ctx.cr[crfd] = ctx.cr[crfs];
        out.wrote_cr = true;
        ctx.pc = pc + 4u;
        return true;
    }

    // Condition Register logical operations
    const uint32_t bt = field_rd(word);
    const uint32_t ba = field_ra(word);
    const uint32_t bb = field_rb(word);
    const bool a = ctx.get_cr_bit(ba);
    const bool b = ctx.get_cr_bit(bb);
    bool res = false;

    switch (xo) {
        case 257u: res = a && b; break;        // crand
        case 129u: res = a && !b; break;       // crandc
        case 289u: res = (a == b); break;      // creqv
        case 225u: res = !(a && b); break;     // crnand
        case 33u:  res = !(a || b); break;     // crnor
        case 449u: res = a || b; break;        // cror
        case 417u: res = a || !b; break;       // crorc
        case 193u: res = (a != b); break;      // crxor
        default: return false;
    }

    ctx.set_cr_bit(bt, res);
    out.wrote_cr = true;
    ctx.pc = pc + 4u;
    return true;
}

bool VjPpcAluBranchInterp::execute_op31(
    PPCContext& ctx,
    uint32_t word,
    AluBranchExecResult& out
) noexcept {
    const uint32_t xo10 = field_xo10(word);
    const uint32_t xo9 = field_xo9(word);
    const uint32_t rd = field_rd(word);
    const uint32_t rs = field_rs(word);
    const uint32_t ra = field_ra(word);
    const uint32_t rb = field_rb(word);
    const bool oe = field_oe(word);
    const bool rc = field_rc(word);

    // First handle XO-10 instructions that do not use the OE bit.
    switch (xo10) {
        case 0u: {
            // cmp crfD, L, rA, rB (32-bit signed compare)
            const uint32_t crfd = (word >> 23) & 7u;
            ctx.cmp_signed(crfd, static_cast<int32_t>(ctx.r[ra]), static_cast<int32_t>(ctx.r[rb]));
            out.wrote_cr = true;
            ctx.pc += 4u;
            return true;
        }
        case 32u: {
            // cmpl crfD, L, rA, rB (32-bit unsigned compare)
            const uint32_t crfd = (word >> 23) & 7u;
            ctx.cmp_unsigned(crfd, ctx.r[ra], ctx.r[rb]);
            out.wrote_cr = true;
            ctx.pc += 4u;
            return true;
        }
        case 19u: {
            // mfcr rD
            ctx.r[rd] = ctx.pack_cr();
            ctx.pc += 4u;
            return true;
        }
        case 144u: {
            // mtcrf CRM, rS
            const uint8_t crm = static_cast<uint8_t>((word >> 12) & 0xFFu);
            ctx.unpack_cr(crm, ctx.r[rs]);
            out.wrote_cr = true;
            ctx.pc += 4u;
            return true;
        }
        case 512u: {
            // mcrxr crfD
            const uint32_t crfd = (word >> 23) & 7u;
            ctx.cr[crfd] = static_cast<uint8_t>((ctx.xer >> 28) & 0xFu);
            ctx.xer &= 0x0FFFFFFFu;
            out.wrote_cr = true;
            out.wrote_xer = true;
            ctx.pc += 4u;
            return true;
        }
        case 339u: {
            // mfspr rD, SPR (XER=1, LR=8, CTR=9)
            const uint32_t spr = decode_spr(word);
            if (spr == 1u) {
                ctx.r[rd] = ctx.xer;
            } else if (spr == 8u) {
                ctx.r[rd] = ctx.lr;
            } else if (spr == 9u) {
                ctx.r[rd] = ctx.ctr;
            } else {
                return false;
            }
            ctx.pc += 4u;
            return true;
        }
        case 467u: {
            // mtspr SPR, rS (XER=1, LR=8, CTR=9)
            const uint32_t spr = decode_spr(word);
            if (spr == 1u) {
                ctx.xer = ctx.r[rs];
                out.wrote_xer = true;
            } else if (spr == 8u) {
                ctx.lr = ctx.r[rs];
            } else if (spr == 9u) {
                ctx.ctr = ctx.r[rs];
            } else {
                return false;
            }
            ctx.pc += 4u;
            return true;
        }
        case 26u: {
            // cntlzw / cntlzw. rA, rS
            const uint32_t res = static_cast<uint32_t>(std::countl_zero(ctx.r[rs]));
            ctx.r[ra] = res;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 11u: {
            // mulhwu / mulhwu. rD, rA, rB
            const uint64_t prod = static_cast<uint64_t>(ctx.r[ra]) * static_cast<uint64_t>(ctx.r[rb]);
            const uint32_t res = static_cast<uint32_t>(prod >> 32);
            ctx.r[rd] = res;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 75u: {
            // mulhw / mulhw. rD, rA, rB
            const int64_t prod = static_cast<int64_t>(static_cast<int32_t>(ctx.r[ra])) *
                                 static_cast<int64_t>(static_cast<int32_t>(ctx.r[rb]));
            const uint32_t res = static_cast<uint32_t>(static_cast<uint64_t>(prod) >> 32);
            ctx.r[rd] = res;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 28u:   // and
        case 60u:   // andc
        case 124u:  // nor
        case 284u:  // eqv
        case 316u:  // xor
        case 412u:  // orc
        case 444u:  // or
        case 476u: { // nand
            const uint32_t a = ctx.r[rs];
            const uint32_t b = ctx.r[rb];
            uint32_t res = 0u;
            switch (xo10) {
                case 28u:  res = a & b; break;
                case 60u:  res = a & ~b; break;
                case 124u: res = ~(a | b); break;
                case 284u: res = ~(a ^ b); break;
                case 316u: res = a ^ b; break;
                case 412u: res = a | ~b; break;
                case 444u: res = a | b; break;
                case 476u: res = ~(a & b); break;
                default: break;
            }
            ctx.r[ra] = res;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 954u: {
            // extsb / extsb. rA, rS
            const uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(ctx.r[rs] & 0xFFu)));
            ctx.r[ra] = res;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 922u: {
            // extsh / extsh. rA, rS
            const uint32_t res = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(ctx.r[rs] & 0xFFFFu)));
            ctx.r[ra] = res;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 24u: {
            // slw / slw. rA, rS, rB
            const uint32_t sh = ctx.r[rb] & 0x3Fu;
            const uint32_t res = (sh < 32u) ? (ctx.r[rs] << sh) : 0u;
            ctx.r[ra] = res;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 536u: {
            // srw / srw. rA, rS, rB
            const uint32_t sh = ctx.r[rb] & 0x3Fu;
            const uint32_t res = (sh < 32u) ? (ctx.r[rs] >> sh) : 0u;
            ctx.r[ra] = res;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 792u: {
            // sraw / sraw. rA, rS, rB
            const int32_t sval = static_cast<int32_t>(ctx.r[rs]);
            const uint32_t sh = ctx.r[rb] & 0x3Fu;
            uint32_t res = 0u;
            bool ca = false;
            if (sh == 0u) {
                res = ctx.r[rs];
                ca = false;
            } else if (sh < 32u) {
                res = static_cast<uint32_t>(sval >> sh);
                const uint32_t dropped_mask = (1u << sh) - 1u;
                ca = (sval < 0) && ((ctx.r[rs] & dropped_mask) != 0u);
            } else {
                res = (sval < 0) ? 0xFFFFFFFFu : 0u;
                ca = (sval < 0);
            }
            ctx.r[ra] = res;
            ctx.set_ca(ca);
            out.wrote_xer = true;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        case 824u: {
            // srawi / srawi. rA, rS, SH
            const int32_t sval = static_cast<int32_t>(ctx.r[rs]);
            const uint32_t sh = field_sh(word);
            uint32_t res = 0u;
            bool ca = false;
            if (sh == 0u) {
                res = ctx.r[rs];
                ca = false;
            } else {
                res = static_cast<uint32_t>(sval >> sh);
                const uint32_t dropped_mask = (1u << sh) - 1u;
                ca = (sval < 0) && ((ctx.r[rs] & dropped_mask) != 0u);
            }
            ctx.r[ra] = res;
            ctx.set_ca(ca);
            out.wrote_xer = true;
            if (rc) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            return true;
        }
        default:
            break;
    }

    // Handle XO-9 arithmetic instructions (with optional OE bit 21 and Rc bit 31).
    const uint32_t a = ctx.r[ra];
    const uint32_t b = ctx.r[rb];
    const uint32_t ca_in = ctx.get_ca() ? 1u : 0u;
    uint32_t res = 0u;
    bool ov = false;

    switch (xo9) {
        case 266u: {
            // add / addo
            const int64_t wide_s = static_cast<int64_t>(static_cast<int32_t>(a)) +
                                   static_cast<int64_t>(static_cast<int32_t>(b));
            res = static_cast<uint32_t>(a + b);
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 10u: {
            // addc / addco
            const uint64_t wide_u = static_cast<uint64_t>(a) + static_cast<uint64_t>(b);
            const int64_t wide_s = static_cast<int64_t>(static_cast<int32_t>(a)) +
                                   static_cast<int64_t>(static_cast<int32_t>(b));
            res = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 138u: {
            // adde / addeo
            const uint64_t wide_u = static_cast<uint64_t>(a) + static_cast<uint64_t>(b) +
                                    static_cast<uint64_t>(ca_in);
            const int64_t wide_s = static_cast<int64_t>(static_cast<int32_t>(a)) +
                                   static_cast<int64_t>(static_cast<int32_t>(b)) +
                                   static_cast<int64_t>(ca_in);
            res = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 202u: {
            // addze / addzeo
            const uint64_t wide_u = static_cast<uint64_t>(a) + static_cast<uint64_t>(ca_in);
            const int64_t wide_s = static_cast<int64_t>(static_cast<int32_t>(a)) +
                                   static_cast<int64_t>(ca_in);
            res = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 234u: {
            // addme / addmeo
            const uint64_t wide_u = static_cast<uint64_t>(a) + 0xFFFFFFFFull +
                                    static_cast<uint64_t>(ca_in);
            const int64_t wide_s = static_cast<int64_t>(static_cast<int32_t>(a)) - 1 +
                                   static_cast<int64_t>(ca_in);
            res = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 40u: {
            // subf / subfo (rB - rA)
            const int64_t wide_s = static_cast<int64_t>(static_cast<int32_t>(b)) -
                                   static_cast<int64_t>(static_cast<int32_t>(a));
            res = static_cast<uint32_t>(b - a);
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 8u: {
            // subfc / subfco (~rA + rB + 1)
            const uint64_t wide_u = (0xFFFFFFFFull - a) + static_cast<uint64_t>(b) + 1ull;
            const int64_t wide_s = static_cast<int64_t>(static_cast<int32_t>(b)) -
                                   static_cast<int64_t>(static_cast<int32_t>(a));
            res = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 136u: {
            // subfe / subfeo (~rA + rB + CA)
            const uint64_t wide_u = (0xFFFFFFFFull - a) + static_cast<uint64_t>(b) +
                                    static_cast<uint64_t>(ca_in);
            const int64_t wide_s = static_cast<int64_t>(static_cast<int32_t>(b)) -
                                   static_cast<int64_t>(static_cast<int32_t>(a)) - 1 +
                                   static_cast<int64_t>(ca_in);
            res = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 200u: {
            // subfze / subfzeo (~rA + CA)
            const uint64_t wide_u = (0xFFFFFFFFull - a) + static_cast<uint64_t>(ca_in);
            const int64_t wide_s = -static_cast<int64_t>(static_cast<int32_t>(a)) - 1 +
                                   static_cast<int64_t>(ca_in);
            res = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 232u: {
            // subfme / subfmeo (~rA + 0xFFFFFFFF + CA)
            const uint64_t wide_u = (0xFFFFFFFFull - a) + 0xFFFFFFFFull +
                                    static_cast<uint64_t>(ca_in);
            const int64_t wide_s = -static_cast<int64_t>(static_cast<int32_t>(a)) - 2 +
                                   static_cast<int64_t>(ca_in);
            res = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ov = !signed_fits_i32(wide_s);
            break;
        }
        case 104u: {
            // neg / nego (~rA + 1)
            ov = (a == 0x80000000u);
            res = static_cast<uint32_t>(~a + 1u);
            break;
        }
        case 235u: {
            // mullw / mullwo
            const int64_t prod = static_cast<int64_t>(static_cast<int32_t>(a)) *
                                 static_cast<int64_t>(static_cast<int32_t>(b));
            res = static_cast<uint32_t>(prod);
            ov = !signed_fits_i32(prod);
            break;
        }
        case 491u: {
            // divw / divwo (signed 32-bit division; avoid C++ UB on /0 and INT32_MIN/-1)
            const int32_t sa = static_cast<int32_t>(a);
            const int32_t sb = static_cast<int32_t>(b);
            if (sb == 0 || (sa == std::numeric_limits<int32_t>::min() && sb == -1)) {
                ov = true;
                // Deterministic PowerPC 750/Gekko fallback: 0 if dividend >= 0, -1 if dividend < 0.
                res = (sa < 0) ? 0xFFFFFFFFu : 0u;
            } else {
                ov = false;
                res = static_cast<uint32_t>(sa / sb);
            }
            break;
        }
        case 459u: {
            // divwu / divwuo (unsigned 32-bit division; avoid C++ UB on /0)
            if (b == 0u) {
                ov = true;
                res = 0u;
            } else {
                ov = false;
                res = a / b;
            }
            break;
        }
        default:
            return false;
    }

    ctx.r[rd] = res;
    if (oe) {
        set_xer_ov(ctx, ov);
        out.wrote_xer = true;
        out.overflow_occurred = ov;
    }
    if (rc) {
        ctx.update_cr0(res);
        out.wrote_cr = true;
    }
    ctx.pc += 4u;
    return true;
}

AluBranchExecResult VjPpcAluBranchInterp::execute(PPCContext& ctx, uint32_t word) noexcept {
    AluBranchExecResult out{};
    out.pc_before = ctx.pc;
    out.pc_after = ctx.pc;
    out.raw_word = word;

    const uint32_t op = field_op(word);
    bool handled = false;

    switch (op) {
        case 7u: {
            // mulli rD, rA, SIMM
            const int64_t prod = static_cast<int64_t>(static_cast<int32_t>(ctx.r[field_ra(word)])) *
                                 static_cast<int64_t>(field_simm(word));
            ctx.r[field_rd(word)] = static_cast<uint32_t>(prod);
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 8u: {
            // subfic rD, rA, SIMM (~rA + SIMM + 1)
            const uint32_t a = ctx.r[field_ra(word)];
            const uint32_t imm = static_cast<uint32_t>(field_simm(word));
            const uint64_t wide_u = (0xFFFFFFFFull - a) + static_cast<uint64_t>(imm) + 1ull;
            ctx.r[field_rd(word)] = static_cast<uint32_t>(wide_u);
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 10u: {
            // cmpli crfD, L, rA, UIMM
            const uint32_t crfd = (word >> 23) & 7u;
            ctx.cmp_unsigned(crfd, ctx.r[field_ra(word)], field_uimm(word));
            out.wrote_cr = true;
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 11u: {
            // cmpi crfD, L, rA, SIMM
            const uint32_t crfd = (word >> 23) & 7u;
            ctx.cmp_signed(crfd, static_cast<int32_t>(ctx.r[field_ra(word)]), field_simm(word));
            out.wrote_cr = true;
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 12u:
        case 13u: {
            // addic (12) / addic. (13) rD, rA, SIMM
            const uint32_t a = ctx.r[field_ra(word)];
            const uint32_t imm = static_cast<uint32_t>(field_simm(word));
            const uint64_t wide_u = static_cast<uint64_t>(a) + static_cast<uint64_t>(imm);
            const uint32_t res = static_cast<uint32_t>(wide_u);
            ctx.r[field_rd(word)] = res;
            ctx.set_ca(wide_u > 0xFFFFFFFFull);
            out.wrote_xer = true;
            if (op == 13u) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 14u: {
            // addi rD, rA, SIMM (if rA == 0, base is 0)
            const uint32_t ra = field_ra(word);
            const uint32_t base = (ra == 0u) ? 0u : ctx.r[ra];
            ctx.r[field_rd(word)] = static_cast<uint32_t>(base + static_cast<uint32_t>(field_simm(word)));
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 15u: {
            // addis rD, rA, SIMM (if rA == 0, base is 0)
            const uint32_t ra = field_ra(word);
            const uint32_t base = (ra == 0u) ? 0u : ctx.r[ra];
            const uint32_t shifted = field_uimm(word) << 16;
            ctx.r[field_rd(word)] = base + shifted;
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 16u:
            handled = execute_branch_bc(ctx, word, out);
            break;
        case 18u:
            handled = execute_branch_b(ctx, word, out);
            break;
        case 19u:
            handled = execute_op19(ctx, word, out);
            break;
        case 20u: {
            // rlwimi / rlwimi. rA, rS, SH, MB, ME
            const uint32_t ra = field_ra(word);
            const uint32_t rs = field_rs(word);
            const uint32_t sh = field_sh(word);
            const uint32_t mask = make_ppc_mask(field_mb(word), field_me(word));
            const uint32_t rot = std::rotl(ctx.r[rs], static_cast<int>(sh));
            const uint32_t res = (rot & mask) | (ctx.r[ra] & ~mask);
            ctx.r[ra] = res;
            if (field_rc(word)) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 21u: {
            // rlwinm / rlwinm. rA, rS, SH, MB, ME
            const uint32_t ra = field_ra(word);
            const uint32_t rs = field_rs(word);
            const uint32_t sh = field_sh(word);
            const uint32_t mask = make_ppc_mask(field_mb(word), field_me(word));
            const uint32_t res = std::rotl(ctx.r[rs], static_cast<int>(sh)) & mask;
            ctx.r[ra] = res;
            if (field_rc(word)) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 23u: {
            // rlwnm / rlwnm. rA, rS, rB, MB, ME
            const uint32_t ra = field_ra(word);
            const uint32_t rs = field_rs(word);
            const uint32_t sh = ctx.r[field_rb(word)] & 31u;
            const uint32_t mask = make_ppc_mask(field_mb(word), field_me(word));
            const uint32_t res = std::rotl(ctx.r[rs], static_cast<int>(sh)) & mask;
            ctx.r[ra] = res;
            if (field_rc(word)) {
                ctx.update_cr0(res);
                out.wrote_cr = true;
            }
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 24u: {
            // ori rA, rS, UIMM
            ctx.r[field_ra(word)] = ctx.r[field_rs(word)] | field_uimm(word);
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 25u: {
            // oris rA, rS, UIMM
            ctx.r[field_ra(word)] = ctx.r[field_rs(word)] | (field_uimm(word) << 16);
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 26u: {
            // xori rA, rS, UIMM
            ctx.r[field_ra(word)] = ctx.r[field_rs(word)] ^ field_uimm(word);
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 27u: {
            // xoris rA, rS, UIMM
            ctx.r[field_ra(word)] = ctx.r[field_rs(word)] ^ (field_uimm(word) << 16);
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 28u: {
            // andi. rA, rS, UIMM (always updates CR0)
            const uint32_t res = ctx.r[field_rs(word)] & field_uimm(word);
            ctx.r[field_ra(word)] = res;
            ctx.update_cr0(res);
            out.wrote_cr = true;
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 29u: {
            // andis. rA, rS, UIMM (always updates CR0)
            const uint32_t res = ctx.r[field_rs(word)] & (field_uimm(word) << 16);
            ctx.r[field_ra(word)] = res;
            ctx.update_cr0(res);
            out.wrote_cr = true;
            ctx.pc += 4u;
            handled = true;
            break;
        }
        case 31u:
            handled = execute_op31(ctx, word, out);
            break;
        default:
            handled = false;
            break;
    }

    if (handled) {
        out.status = AluBranchExecStatus::Executed;
        out.pc_after = ctx.pc;
        ctx.insn_count += 1u;
        stats_.total_executed += 1u;
    } else {
        out.status = AluBranchExecStatus::UnsupportedInstruction;
        out.pc_after = ctx.pc;
    }
    return out;
}

} // namespace vj::runtime
