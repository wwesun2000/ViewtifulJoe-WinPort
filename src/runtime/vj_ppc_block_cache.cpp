#include "vj_ppc_block_cache.hpp"

#include <algorithm>

namespace vj::runtime {

namespace {

constexpr uint32_t ppc_bits(uint32_t w, unsigned hi_bit, unsigned lo_bit) noexcept {
    const unsigned shift = 31u - lo_bit;
    const unsigned width = lo_bit - hi_bit + 1u;
    const uint32_t mask = (width == 32u) ? 0xFFFFFFFFu : ((1u << width) - 1u);
    return (w >> shift) & mask;
}

constexpr int32_t sign_ext(uint32_t val, unsigned bit_width) noexcept {
    const uint32_t sign_bit = 1u << (bit_width - 1u);
    if ((val & sign_bit) != 0u) {
        const uint32_t ext_mask = ~((1u << bit_width) - 1u);
        return static_cast<int32_t>(val | ext_mask);
    }
    return static_cast<int32_t>(val);
}

constexpr uint32_t reg_bit(uint32_t r) noexcept {
    return 1u << (r & 31u);
}

constexpr uint8_t cr_bit(uint32_t field) noexcept {
    return static_cast<uint8_t>(1u << (field & 7u));
}

constexpr uint32_t decode_spr(uint32_t w) noexcept {
    return (ppc_bits(w, 16u, 20u) << 5u) | ppc_bits(w, 11u, 15u);
}

constexpr bool ranges_overlap(uint32_t a_start, uint32_t a_end, uint32_t b_start, uint32_t b_end) noexcept {
    return (a_start < b_end) && (b_start < a_end);
}

} // namespace

VjPpcBlockCache::VjPpcBlockCache(size_t max_blocks, uint32_t max_block_insns)
    : max_blocks_(std::max<size_t>(1u, max_blocks)),
      max_block_insns_(std::max<uint32_t>(1u, max_block_insns)) {
    stats_.capacity = max_blocks_;
}

PredecodedInsn VjPpcBlockCache::predecode_insn(uint32_t pc, uint32_t word) noexcept {
    PredecodedInsn out{};
    out.pc         = pc;
    out.raw_word   = word;
    out.primary_op = static_cast<uint8_t>(ppc_bits(word, 0u, 5u));

    const uint32_t rd = ppc_bits(word, 6u, 10u);
    const uint32_t ra = ppc_bits(word, 11u, 15u);
    const uint32_t rb = ppc_bits(word, 16u, 20u);
    const uint32_t rc_reg = ppc_bits(word, 21u, 25u);
    const bool rc_bit = (word & 1u) != 0u;

    switch (out.primary_op) {
        case 3u: // twi
            out.kind = PredecodedOpKind::System;
            out.gpr_read_mask = reg_bit(ra);
            out.terminates_block = true;
            return out;

        case 4u: { // Gekko Paired-Singles
            out.kind = PredecodedOpKind::PairedSingles;
            const uint32_t xo5  = ppc_bits(word, 26u, 30u);
            const uint32_t xo6  = ppc_bits(word, 25u, 30u);
            const uint32_t xo10 = ppc_bits(word, 21u, 30u);
            out.extended_op = static_cast<uint16_t>(xo10);

            if (xo6 == 6u || xo6 == 38u) { // psq_lx / psq_lux
                out.gpr_read_mask = (ra != 0u ? reg_bit(ra) : 0u) | reg_bit(rb);
                if (xo6 == 38u && ra != 0u) out.gpr_write_mask = reg_bit(ra);
                out.fpr_write_mask = reg_bit(rd);
                out.reads_memory = true;
                return out;
            }
            if (xo6 == 7u || xo6 == 39u) { // psq_stx / psq_stux
                out.gpr_read_mask = (ra != 0u ? reg_bit(ra) : 0u) | reg_bit(rb);
                if (xo6 == 39u && ra != 0u) out.gpr_write_mask = reg_bit(ra);
                out.fpr_read_mask = reg_bit(rd);
                out.writes_memory = true;
                return out;
            }

            if (xo5 == 10u || xo5 == 11u || xo5 == 14u || xo5 == 15u ||
                xo5 == 23u || (xo5 >= 28u && xo5 <= 31u)) {
                // 3-operand PS ops: ps_sum*, ps_madds*, ps_sel, ps_msub/madd/nmsub/nmadd
                out.extended_op = static_cast<uint16_t>(xo5);
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rb) | reg_bit(rc_reg);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo5 == 12u || xo5 == 13u || xo5 == 25u) {
                // ps_muls0 / ps_muls1 / ps_mul (fa, fc)
                out.extended_op = static_cast<uint16_t>(xo5);
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rc_reg);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo5 == 18u || xo5 == 20u || xo5 == 21u) {
                // ps_div / ps_sub / ps_add (fa, fb)
                out.extended_op = static_cast<uint16_t>(xo5);
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rb);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo5 == 24u || xo5 == 26u) {
                // ps_res / ps_rsqrte (fb)
                out.extended_op = static_cast<uint16_t>(xo5);
                out.fpr_read_mask = reg_bit(rb);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo10 == 0u || xo10 == 32u || xo10 == 64u || xo10 == 96u) {
                // ps_cmpu0 / ps_cmpo0 / ps_cmpu1 / ps_cmpo1
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rb);
                out.cr_write_mask = cr_bit(ppc_bits(word, 6u, 8u));
                return out;
            }
            if (xo10 == 40u || xo10 == 72u || xo10 == 136u || xo10 == 264u) {
                // ps_neg / ps_mr / ps_nabs / ps_abs
                out.fpr_read_mask = reg_bit(rb);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo10 == 528u || xo10 == 560u || xo10 == 592u || xo10 == 624u) {
                // ps_merge00/01/10/11
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rb);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo10 == 1014u) { // dcbz_l
                out.kind = PredecodedOpKind::System;
                out.gpr_read_mask = (ra != 0u ? reg_bit(ra) : 0u) | reg_bit(rb);
                out.writes_memory = true;
                return out;
            }
            return out;
        }

        case 7u:  // mulli
        case 8u:  // subfic
        case 12u: // addic
        case 13u: // addic.
            out.kind = PredecodedOpKind::Integer;
            out.gpr_read_mask = reg_bit(ra);
            out.gpr_write_mask = reg_bit(rd);
            if (out.primary_op == 13u) out.cr_write_mask = cr_bit(0u);
            return out;

        case 10u: // cmplwi
        case 11u: // cmpwi
            out.kind = PredecodedOpKind::Integer;
            out.gpr_read_mask = reg_bit(ra);
            out.cr_write_mask = cr_bit(ppc_bits(word, 6u, 8u));
            return out;

        case 14u: // addi / li
        case 15u: // addis / lis
            out.kind = PredecodedOpKind::Integer;
            if (ra != 0u) out.gpr_read_mask = reg_bit(ra);
            out.gpr_write_mask = reg_bit(rd);
            return out;

        case 16u: { // bc / bcl / bca / bcla
            const uint32_t bo = rd;
            const uint32_t bi = ra;
            const int32_t bd = sign_ext(ppc_bits(word, 16u, 29u) << 2u, 16u);
            const bool aa = (word & 2u) != 0u;
            const bool lk = rc_bit;
            out.kind = PredecodedOpKind::BranchConditional;
            out.branch_target = aa ? static_cast<uint32_t>(bd) : (pc + static_cast<uint32_t>(bd));
            if ((bo & 0x10u) == 0u) out.cr_read_mask = cr_bit(bi >> 2u);
            if ((bo & 0x04u) == 0u) {
                out.reads_ctr = true;
                out.writes_ctr = true;
            }
            if (lk) out.writes_lr = true;
            out.terminates_block = true;
            return out;
        }

        case 17u: // sc
            out.kind = PredecodedOpKind::System;
            out.terminates_block = true;
            return out;

        case 18u: { // b / bl / ba / bla
            const int32_t li = sign_ext(ppc_bits(word, 6u, 29u) << 2u, 26u);
            const bool aa = (word & 2u) != 0u;
            out.kind = PredecodedOpKind::BranchDirect;
            out.branch_target = aa ? static_cast<uint32_t>(li) : (pc + static_cast<uint32_t>(li));
            if (rc_bit) out.writes_lr = true;
            out.terminates_block = true;
            return out;
        }

        case 19u: { // bclr / bcctr / rfi / isync / cr*
            const uint32_t xo = ppc_bits(word, 21u, 30u);
            out.extended_op = static_cast<uint16_t>(xo);
            if (xo == 16u || xo == 528u) {
                const uint32_t bo = rd;
                const uint32_t bi = ra;
                out.kind = PredecodedOpKind::BranchIndirect;
                if ((bo & 0x10u) == 0u) out.cr_read_mask = cr_bit(bi >> 2u);
                if (xo == 16u) {
                    out.reads_lr = true;
                    if ((bo & 0x04u) == 0u) {
                        out.reads_ctr = true;
                        out.writes_ctr = true;
                    }
                } else {
                    out.reads_ctr = true;
                }
                if (rc_bit) out.writes_lr = true;
                out.terminates_block = true;
                return out;
            }
            if (xo == 50u) { // rfi
                out.kind = PredecodedOpKind::System;
                out.terminates_block = true;
                return out;
            }
            if (xo == 150u) { // isync
                out.kind = PredecodedOpKind::System;
                return out;
            }
            out.kind = PredecodedOpKind::Integer;
            out.cr_read_mask = cr_bit(ra >> 2u) | cr_bit(rb >> 2u);
            out.cr_write_mask = cr_bit(rd >> 2u);
            return out;
        }

        case 20u: // rlwimi
        case 21u: // rlwinm
        case 23u: // rlwnm
            out.kind = PredecodedOpKind::Integer;
            out.gpr_read_mask = reg_bit(rd);
            if (out.primary_op == 20u) out.gpr_read_mask |= reg_bit(ra);
            if (out.primary_op == 23u) out.gpr_read_mask |= reg_bit(rb);
            out.gpr_write_mask = reg_bit(ra);
            if (rc_bit) out.cr_write_mask = cr_bit(0u);
            return out;

        case 24u: // ori / nop
        case 25u: // oris
        case 26u: // xori
        case 27u: // xoris
        case 28u: // andi.
        case 29u: // andis.
            out.kind = PredecodedOpKind::Integer;
            if (word != 0x60000000u) {
                out.gpr_read_mask = reg_bit(rd);
                out.gpr_write_mask = reg_bit(ra);
            }
            if (out.primary_op == 28u || out.primary_op == 29u) {
                out.cr_write_mask = cr_bit(0u);
            }
            return out;

        case 31u: {
            const uint32_t xo = ppc_bits(word, 21u, 30u);
            out.extended_op = static_cast<uint16_t>(xo);

            if (xo == 339u) { // mfspr
                const uint32_t spr = decode_spr(word);
                out.kind = PredecodedOpKind::Spr;
                out.gpr_write_mask = reg_bit(rd);
                if (spr == 8u) out.reads_lr = true;
                else if (spr == 9u) out.reads_ctr = true;
                return out;
            }
            if (xo == 467u) { // mtspr
                const uint32_t spr = decode_spr(word);
                out.kind = PredecodedOpKind::Spr;
                out.gpr_read_mask = reg_bit(rd);
                if (spr == 8u) out.writes_lr = true;
                else if (spr == 9u) out.writes_ctr = true;
                return out;
            }
            if (xo == 19u) { // mfcr
                out.kind = PredecodedOpKind::Spr;
                out.cr_read_mask = 0xFFu;
                out.gpr_write_mask = reg_bit(rd);
                return out;
            }
            if (xo == 144u) { // mtcrf
                out.kind = PredecodedOpKind::Spr;
                out.gpr_read_mask = reg_bit(rd);
                const uint32_t crm = ppc_bits(word, 12u, 19u);
                for (uint32_t f = 0u; f < 8u; ++f) {
                    if ((crm & (1u << (7u - f))) != 0u) out.cr_write_mask |= cr_bit(f);
                }
                return out;
            }
            if (xo == 0u || xo == 32u) { // cmp / cmpl
                out.kind = PredecodedOpKind::Integer;
                out.gpr_read_mask = reg_bit(ra) | reg_bit(rb);
                out.cr_write_mask = cr_bit(ppc_bits(word, 6u, 8u));
                return out;
            }

            // Indexed loads
            if (xo == 20u || xo == 23u || xo == 55u || xo == 87u || xo == 119u ||
                xo == 279u || xo == 311u || xo == 343u || xo == 534u || xo == 790u) {
                out.kind = PredecodedOpKind::Load;
                out.gpr_read_mask = (ra != 0u ? reg_bit(ra) : 0u) | reg_bit(rb);
                out.gpr_write_mask = reg_bit(rd);
                if ((xo == 55u || xo == 119u || xo == 311u) && ra != 0u) {
                    out.gpr_write_mask |= reg_bit(ra);
                }
                out.reads_memory = true;
                return out;
            }
            // Indexed stores
            if (xo == 150u || xo == 151u || xo == 183u || xo == 215u || xo == 247u ||
                xo == 407u || xo == 662u || xo == 918u) {
                out.kind = PredecodedOpKind::Store;
                out.gpr_read_mask = reg_bit(rd) | (ra != 0u ? reg_bit(ra) : 0u) | reg_bit(rb);
                if ((xo == 183u || xo == 247u) && ra != 0u) out.gpr_write_mask = reg_bit(ra);
                if (xo == 150u) out.cr_write_mask = cr_bit(0u); // stwcx.
                out.writes_memory = true;
                return out;
            }
            // Indexed float loads/stores
            if (xo == 535u || xo == 567u || xo == 599u || xo == 631u) {
                out.kind = PredecodedOpKind::Load;
                out.gpr_read_mask = (ra != 0u ? reg_bit(ra) : 0u) | reg_bit(rb);
                if ((xo == 567u || xo == 631u) && ra != 0u) out.gpr_write_mask = reg_bit(ra);
                out.fpr_write_mask = reg_bit(rd);
                out.reads_memory = true;
                return out;
            }
            if (xo == 663u || xo == 695u || xo == 727u || xo == 759u) {
                out.kind = PredecodedOpKind::Store;
                out.gpr_read_mask = (ra != 0u ? reg_bit(ra) : 0u) | reg_bit(rb);
                if ((xo == 695u || xo == 759u) && ra != 0u) out.gpr_write_mask = reg_bit(ra);
                out.fpr_read_mask = reg_bit(rd);
                out.writes_memory = true;
                return out;
            }
            // Cache / sync ops
            if (xo == 54u || xo == 86u || xo == 470u || xo == 598u || xo == 854u || xo == 982u || xo == 1014u) {
                out.kind = PredecodedOpKind::System;
                if (xo != 598u && xo != 854u) {
                    out.gpr_read_mask = (ra != 0u ? reg_bit(ra) : 0u) | reg_bit(rb);
                }
                if (xo == 1014u) out.writes_memory = true;
                return out;
            }
            // Logical/shift ops write rA, read rS (rd) & rB
            if (xo == 24u || xo == 26u || xo == 28u || xo == 60u || xo == 124u ||
                xo == 284u || xo == 316u || xo == 412u || xo == 444u || xo == 476u ||
                xo == 536u || xo == 792u || xo == 824u || xo == 922u || xo == 954u) {
                out.kind = PredecodedOpKind::Integer;
                out.gpr_read_mask = reg_bit(rd);
                if (xo != 26u && xo != 824u && xo != 922u && xo != 954u) {
                    out.gpr_read_mask |= reg_bit(rb);
                }
                out.gpr_write_mask = reg_bit(ra);
                if (rc_bit) out.cr_write_mask = cr_bit(0u);
                return out;
            }
            // Standard ALU ops write rD, read rA (& rB)
            out.kind = PredecodedOpKind::Integer;
            out.gpr_read_mask = reg_bit(ra);
            if (xo != 104u && xo != 200u && xo != 202u) out.gpr_read_mask |= reg_bit(rb);
            out.gpr_write_mask = reg_bit(rd);
            if (rc_bit) out.cr_write_mask = cr_bit(0u);
            return out;
        }

        // Integer loads (d-form)
        case 32u: case 33u: case 34u: case 35u:
        case 40u: case 41u: case 42u: case 43u: {
            const bool is_update = (out.primary_op == 33u || out.primary_op == 35u ||
                                    out.primary_op == 41u || out.primary_op == 43u);
            out.kind = PredecodedOpKind::Load;
            if (ra != 0u) out.gpr_read_mask = reg_bit(ra);
            out.gpr_write_mask = reg_bit(rd);
            if (is_update && ra != 0u) out.gpr_write_mask |= reg_bit(ra);
            out.reads_memory = true;
            return out;
        }

        // Integer stores (d-form)
        case 36u: case 37u: case 38u: case 39u:
        case 44u: case 45u: {
            const bool is_update = (out.primary_op == 37u || out.primary_op == 39u || out.primary_op == 45u);
            out.kind = PredecodedOpKind::Store;
            out.gpr_read_mask = reg_bit(rd) | (ra != 0u ? reg_bit(ra) : 0u);
            if (is_update && ra != 0u) out.gpr_write_mask = reg_bit(ra);
            out.writes_memory = true;
            return out;
        }

        case 46u: // lmw
            out.kind = PredecodedOpKind::Load;
            if (ra != 0u) out.gpr_read_mask = reg_bit(ra);
            for (uint32_t r = rd; r < 32u; ++r) out.gpr_write_mask |= reg_bit(r);
            out.reads_memory = true;
            return out;

        case 47u: // stmw
            out.kind = PredecodedOpKind::Store;
            if (ra != 0u) out.gpr_read_mask = reg_bit(ra);
            for (uint32_t r = rd; r < 32u; ++r) out.gpr_read_mask |= reg_bit(r);
            out.writes_memory = true;
            return out;

        // Float loads (d-form)
        case 48u: case 49u: case 50u: case 51u: {
            const bool is_update = (out.primary_op == 49u || out.primary_op == 51u);
            out.kind = PredecodedOpKind::Load;
            if (ra != 0u) out.gpr_read_mask = reg_bit(ra);
            if (is_update && ra != 0u) out.gpr_write_mask = reg_bit(ra);
            out.fpr_write_mask = reg_bit(rd);
            out.reads_memory = true;
            return out;
        }

        // Float stores (d-form)
        case 52u: case 53u: case 54u: case 55u: {
            const bool is_update = (out.primary_op == 53u || out.primary_op == 55u);
            out.kind = PredecodedOpKind::Store;
            if (ra != 0u) out.gpr_read_mask = reg_bit(ra);
            if (is_update && ra != 0u) out.gpr_write_mask = reg_bit(ra);
            out.fpr_read_mask = reg_bit(rd);
            out.writes_memory = true;
            return out;
        }

        // Paired-Singles quantized loads/stores (d-form)
        case 56u: case 57u: { // psq_l / psq_lu
            out.kind = PredecodedOpKind::PairedSingles;
            if (ra != 0u) out.gpr_read_mask = reg_bit(ra);
            if (out.primary_op == 57u && ra != 0u) out.gpr_write_mask = reg_bit(ra);
            out.fpr_write_mask = reg_bit(rd);
            out.reads_memory = true;
            return out;
        }
        case 60u: case 61u: { // psq_st / psq_stu
            out.kind = PredecodedOpKind::PairedSingles;
            if (ra != 0u) out.gpr_read_mask = reg_bit(ra);
            if (out.primary_op == 61u && ra != 0u) out.gpr_write_mask = reg_bit(ra);
            out.fpr_read_mask = reg_bit(rd);
            out.writes_memory = true;
            return out;
        }

        // Single & Double FPU
        case 59u:
        case 63u: {
            out.kind = PredecodedOpKind::Float;
            const uint32_t xo5  = ppc_bits(word, 26u, 30u);
            const uint32_t xo10 = ppc_bits(word, 21u, 30u);
            out.extended_op = static_cast<uint16_t>(xo10);
            if (xo5 == 23u || (xo5 >= 28u && xo5 <= 31u)) {
                out.extended_op = static_cast<uint16_t>(xo5);
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rb) | reg_bit(rc_reg);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo5 == 25u) {
                out.extended_op = static_cast<uint16_t>(xo5);
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rc_reg);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo5 == 18u || xo5 == 20u || xo5 == 21u) {
                out.extended_op = static_cast<uint16_t>(xo5);
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rb);
                out.fpr_write_mask = reg_bit(rd);
                if (rc_bit) out.cr_write_mask = cr_bit(1u);
                return out;
            }
            if (xo10 == 0u || xo10 == 32u) { // fcmpu / fcmpo
                out.fpr_read_mask = reg_bit(ra) | reg_bit(rb);
                out.cr_write_mask = cr_bit(ppc_bits(word, 6u, 8u));
                return out;
            }
            out.fpr_read_mask = reg_bit(rb);
            out.fpr_write_mask = reg_bit(rd);
            if (rc_bit) out.cr_write_mask = cr_bit(1u);
            return out;
        }

        default:
            out.kind = PredecodedOpKind::Unknown;
            out.terminates_block = true;
            return out;
    }
}

DecodedBasicBlock VjPpcBlockCache::decode_block_uncached(uint32_t start_pc, const ReadWordFn& read_word) const {
    DecodedBasicBlock blk{};
    blk.start_pc   = start_pc;
    blk.end_pc     = start_pc;
    blk.generation = generation_;
    blk.insns.reserve(std::min<uint32_t>(max_block_insns_, 32u));

    uint32_t defined_gpr = 0u;
    uint32_t defined_fpr = 0u;
    uint8_t  defined_cr  = 0u;

    for (uint32_t i = 0u; i < max_block_insns_; ++i) {
        const uint32_t cur_pc = start_pc + i * 4u;
        uint32_t word = 0u;
        if (!read_word || !read_word(cur_pc, word)) {
            break;
        }

        const PredecodedInsn insn = predecode_insn(cur_pc, word);
        blk.live_in_gpr_mask |= (insn.gpr_read_mask & ~defined_gpr);
        blk.live_in_fpr_mask |= (insn.fpr_read_mask & ~defined_fpr);
        blk.live_in_cr_mask  = static_cast<uint8_t>(blk.live_in_cr_mask | (insn.cr_read_mask & ~defined_cr));

        blk.gpr_read_mask  |= insn.gpr_read_mask;
        blk.gpr_write_mask |= insn.gpr_write_mask;
        blk.fpr_read_mask  |= insn.fpr_read_mask;
        blk.fpr_write_mask |= insn.fpr_write_mask;
        blk.cr_read_mask   = static_cast<uint8_t>(blk.cr_read_mask | insn.cr_read_mask);
        blk.cr_write_mask  = static_cast<uint8_t>(blk.cr_write_mask | insn.cr_write_mask);

        defined_gpr |= insn.gpr_write_mask;
        defined_fpr |= insn.fpr_write_mask;
        defined_cr  = static_cast<uint8_t>(defined_cr | insn.cr_write_mask);

        blk.reads_lr      = blk.reads_lr || insn.reads_lr;
        blk.writes_lr     = blk.writes_lr || insn.writes_lr;
        blk.reads_ctr     = blk.reads_ctr || insn.reads_ctr;
        blk.writes_ctr    = blk.writes_ctr || insn.writes_ctr;
        blk.reads_memory  = blk.reads_memory || insn.reads_memory;
        blk.writes_memory = blk.writes_memory || insn.writes_memory;

        blk.insns.push_back(insn);
        blk.end_pc = cur_pc + 4u;

        if (insn.terminates_block) {
            blk.ended_by_branch = (insn.kind == PredecodedOpKind::BranchDirect ||
                                   insn.kind == PredecodedOpKind::BranchConditional ||
                                   insn.kind == PredecodedOpKind::BranchIndirect);
            return blk;
        }
    }

    if (blk.insns.size() == static_cast<size_t>(max_block_insns_)) {
        blk.truncated_by_cap = true;
    }
    return blk;
}

const DecodedBasicBlock* VjPpcBlockCache::find_cached(uint32_t start_pc) noexcept {
    auto it = map_.find(start_pc);
    if (it == map_.end()) {
        ++stats_.misses;
        return nullptr;
    }
    ++stats_.hits;
    lru_.splice(lru_.begin(), lru_, it->second);
    return &it->second->block;
}

const DecodedBasicBlock* VjPpcBlockCache::get_or_decode(uint32_t start_pc, const ReadWordFn& read_word) {
    if ((start_pc & 3u) != 0u) {
        return nullptr;
    }
    auto it = map_.find(start_pc);
    if (it != map_.end()) {
        ++stats_.hits;
        lru_.splice(lru_.begin(), lru_, it->second);
        return &it->second->block;
    }

    ++stats_.misses;
    DecodedBasicBlock blk = decode_block_uncached(start_pc, read_word);
    if (blk.insns.empty()) {
        return nullptr;
    }
    ++stats_.blocks_decoded;

    if (map_.size() >= max_blocks_ && !lru_.empty()) {
        const uint32_t victim_pc = lru_.back().start_pc;
        map_.erase(victim_pc);
        lru_.pop_back();
        ++stats_.evictions;
    }

    lru_.push_front(CacheEntry{start_pc, std::move(blk)});
    map_[start_pc] = lru_.begin();
    stats_.cached_blocks = map_.size();
    return &lru_.front().block;
}

size_t VjPpcBlockCache::invalidate_range(uint32_t addr, uint32_t byte_len) noexcept {
    if (byte_len == 0u || lru_.empty()) {
        return 0u;
    }
    ++stats_.range_invalidations;
    const uint64_t end64 = static_cast<uint64_t>(addr) + static_cast<uint64_t>(byte_len);
    const uint32_t range_end = (end64 > 0xFFFFFFFFull) ? 0xFFFFFFFFu : static_cast<uint32_t>(end64);

    size_t removed = 0u;
    for (auto it = lru_.begin(); it != lru_.end(); ) {
        if (ranges_overlap(it->block.start_pc, it->block.end_pc, addr, range_end)) {
            map_.erase(it->start_pc);
            it = lru_.erase(it);
            ++removed;
            ++stats_.invalidations;
        } else {
            ++it;
        }
    }
    if (removed > 0u) {
        ++generation_;
    }
    stats_.cached_blocks = map_.size();
    return removed;
}

void VjPpcBlockCache::invalidate_all() noexcept {
    stats_.invalidations += map_.size();
    map_.clear();
    lru_.clear();
    ++generation_;
    stats_.cached_blocks = 0u;
}

BlockCacheStats VjPpcBlockCache::stats() const noexcept {
    BlockCacheStats out = stats_;
    out.cached_blocks = map_.size();
    out.capacity = max_blocks_;
    return out;
}

void VjPpcBlockCache::reset_stats() noexcept {
    stats_ = BlockCacheStats{};
    stats_.cached_blocks = map_.size();
    stats_.capacity = max_blocks_;
}

} // namespace vj::runtime
