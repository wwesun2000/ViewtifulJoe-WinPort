#include "vj_ppc_disasm.hpp"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace vj::runtime {

namespace {

constexpr uint32_t bits(uint32_t w, unsigned hi_bit, unsigned lo_bit) noexcept {
    // PowerPC bit numbering: bit 0 is MSB, bit 31 is LSB
    const unsigned shift = 31u - lo_bit;
    const unsigned width = lo_bit - hi_bit + 1u;
    const uint32_t mask = (width == 32u) ? 0xFFFFFFFFu : ((1u << width) - 1u);
    return (w >> shift) & mask;
}

constexpr int32_t sign_extend(uint32_t val, unsigned bit_width) noexcept {
    const uint32_t sign_bit = 1u << (bit_width - 1u);
    if ((val & sign_bit) != 0u) {
        const uint32_t ext_mask = ~((1u << bit_width) - 1u);
        return static_cast<int32_t>(val | ext_mask);
    }
    return static_cast<int32_t>(val);
}

std::string hex32(uint32_t v) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08X", v);
    return std::string(buf);
}

std::string hex16(uint32_t v) {
    char buf[12];
    std::snprintf(buf, sizeof(buf), "0x%X", v & 0xFFFFu);
    return std::string(buf);
}

std::string simm_str(int32_t v) {
    char buf[24];
    if (v < 0) {
        std::snprintf(buf, sizeof(buf), "-0x%X", static_cast<uint32_t>(-v));
    } else {
        std::snprintf(buf, sizeof(buf), "0x%X", static_cast<uint32_t>(v));
    }
    return std::string(buf);
}

std::string gpr(uint32_t idx) {
    return "r" + std::to_string(idx & 31u);
}

std::string fpr(uint32_t idx) {
    return "f" + std::to_string(idx & 31u);
}

std::string mem_disp(int32_t disp, uint32_t ra) {
    return simm_str(disp) + "(" + gpr(ra) + ")";
}

uint32_t decode_spr_number(uint32_t word) noexcept {
    // SPR field is split across bits 11..20 as (spr[5..9] << 5) | spr[0..4]
    const uint32_t lo5 = bits(word, 11u, 15u);
    const uint32_t hi5 = bits(word, 16u, 20u);
    return (hi5 << 5u) | lo5;
}

const char* spr_short_name(uint32_t spr) noexcept {
    switch (spr) {
        case 1u:   return "xer";
        case 8u:   return "lr";
        case 9u:   return "ctr";
        case 18u:  return "dsisr";
        case 19u:  return "dar";
        case 22u:  return "dec";
        case 25u:  return "sdr1";
        case 26u:  return "srr0";
        case 27u:  return "srr1";
        case 272u: return "sprg0";
        case 273u: return "sprg1";
        case 274u: return "sprg2";
        case 275u: return "sprg3";
        case 912u: return "gqr0";
        case 913u: return "gqr1";
        case 914u: return "gqr2";
        case 915u: return "gqr3";
        case 916u: return "gqr4";
        case 917u: return "gqr5";
        case 918u: return "gqr6";
        case 919u: return "gqr7";
        case 920u: return "hid2";
        case 921u: return "wpar";
        case 922u: return "dma_u";
        case 923u: return "dma_l";
        case 1008u: return "hid0";
        case 1009u: return "hid1";
        case 1017u: return "l2cr";
        default:   return nullptr;
    }
}

std::string cond_branch_mnemonic(const char* base_prefix, uint32_t bo, uint32_t bi, bool lk, bool aa) {
    const uint32_t cr_cond = bi & 3u;
    const bool dec_ctr = (bo & 0x04u) == 0u;
    const bool ignore_cr = (bo & 0x10u) != 0u;
    const bool cond_true = (bo & 0x08u) != 0u;

    std::string m;
    if (!dec_ctr && !ignore_cr) {
        static constexpr const char* kTrueCond[4]  = {"lt", "gt", "eq", "so"};
        static constexpr const char* kFalseCond[4] = {"ge", "le", "ne", "ns"};
        m = std::string(base_prefix) + (cond_true ? kTrueCond[cr_cond] : kFalseCond[cr_cond]);
    } else if (dec_ctr && ignore_cr) {
        const bool ctr_zero = (bo & 0x02u) != 0u;
        m = std::string(base_prefix) + (ctr_zero ? "dz" : "dnz");
    } else {
        m = std::string(base_prefix) + "c";
    }
    if (lk) m.push_back('l');
    if (aa) m.push_back('a');
    return m;
}

void finalize(DecodedPpcInsn& out, PpcInsnCategory cat, std::string mnem, std::string ops = {}) {
    out.category = cat;
    out.mnemonic = std::move(mnem);
    out.operands = std::move(ops);
    if (out.operands.empty()) {
        out.full_text = out.mnemonic;
    } else {
        out.full_text = out.mnemonic + " " + out.operands;
    }
}

void decode_primary_4(DecodedPpcInsn& out, uint32_t w) {
    const uint32_t fd = bits(w, 6u, 10u);
    const uint32_t fa = bits(w, 11u, 15u);
    const uint32_t fb = bits(w, 16u, 20u);
    const uint32_t fc = bits(w, 21u, 25u);
    const bool rc = (w & 1u) != 0u;
    const char* dot = rc ? "." : "";

    const uint32_t xo5 = bits(w, 26u, 30u);
    const uint32_t xo6 = bits(w, 25u, 30u);
    const uint32_t xo10 = bits(w, 21u, 30u);

    // Indexed quantized load/store (6-bit XO)
    if (xo6 == 6u || xo6 == 38u || xo6 == 7u || xo6 == 39u) {
        const char* mnem = "psq_lx";
        if (xo6 == 38u) mnem = "psq_lux";
        else if (xo6 == 7u) mnem = "psq_stx";
        else if (xo6 == 39u) mnem = "psq_stux";
        const uint32_t wbit = bits(w, 21u, 21u);
        const uint32_t qr = bits(w, 22u, 24u);
        finalize(out, PpcInsnCategory::PairedSingles, mnem,
                 fpr(fd) + ", " + gpr(fa) + ", " + gpr(fb) + ", " +
                 std::to_string(wbit) + ", qr" + std::to_string(qr));
        return;
    }

    // 5-bit XO Paired-Singles arithmetic
    switch (xo5) {
        case 10u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_sum0") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 11u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_sum1") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 12u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_muls0") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc)); return;
        case 13u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_muls1") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc)); return;
        case 14u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_madds0") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 15u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_madds1") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 18u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_div") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 20u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_sub") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 21u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_add") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 23u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_sel") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 24u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_res") + dot,
                           fpr(fd) + ", " + fpr(fb)); return;
        case 25u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_mul") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc)); return;
        case 26u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_rsqrte") + dot,
                           fpr(fd) + ", " + fpr(fb)); return;
        case 28u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_msub") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 29u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_madd") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 30u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_nmsub") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 31u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_nmadd") + dot,
                           fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        default: break;
    }

    // 10-bit XO Paired-Singles compare / unary / merge / dcbz_l
    const uint32_t crfd = bits(w, 6u, 8u);
    switch (xo10) {
        case 0u:   finalize(out, PpcInsnCategory::PairedSingles, "ps_cmpu0", "cr" + std::to_string(crfd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 32u:  finalize(out, PpcInsnCategory::PairedSingles, "ps_cmpo0", "cr" + std::to_string(crfd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 40u:  finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_neg") + dot, fpr(fd) + ", " + fpr(fb)); return;
        case 64u:  finalize(out, PpcInsnCategory::PairedSingles, "ps_cmpu1", "cr" + std::to_string(crfd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 72u:  finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_mr") + dot, fpr(fd) + ", " + fpr(fb)); return;
        case 96u:  finalize(out, PpcInsnCategory::PairedSingles, "ps_cmpo1", "cr" + std::to_string(crfd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 136u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_nabs") + dot, fpr(fd) + ", " + fpr(fb)); return;
        case 264u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_abs") + dot, fpr(fd) + ", " + fpr(fb)); return;
        case 528u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_merge00") + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 560u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_merge01") + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 592u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_merge10") + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 624u: finalize(out, PpcInsnCategory::PairedSingles, std::string("ps_merge11") + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 1014u: finalize(out, PpcInsnCategory::System, "dcbz_l", gpr(fa) + ", " + gpr(fb)); return;
        default: break;
    }

    finalize(out, PpcInsnCategory::Unknown, ".long", hex32(w));
}

void decode_primary_19(DecodedPpcInsn& out, uint32_t w) {
    const uint32_t xo = bits(w, 21u, 30u);
    const uint32_t bo = bits(w, 6u, 10u);
    const uint32_t bi = bits(w, 11u, 15u);
    const bool lk = (w & 1u) != 0u;

    if (xo == 16u) {
        out.is_branch = true;
        out.is_indirect_branch = true;
        out.is_link = lk;
        if ((bo & 0x14u) == 0x14u) {
            out.is_return = !lk;
            finalize(out, PpcInsnCategory::Branch, lk ? "blrl" : "blr");
        } else {
            finalize(out, PpcInsnCategory::Branch, lk ? "bclrl" : "bclr",
                     std::to_string(bo) + ", " + std::to_string(bi));
        }
        return;
    }
    if (xo == 528u) {
        out.is_branch = true;
        out.is_indirect_branch = true;
        out.is_link = lk;
        if ((bo & 0x14u) == 0x14u) {
            finalize(out, PpcInsnCategory::Branch, lk ? "bctrl" : "bctr");
        } else {
            finalize(out, PpcInsnCategory::Branch, lk ? "bcctrl" : "bcctr",
                     std::to_string(bo) + ", " + std::to_string(bi));
        }
        return;
    }
    if (xo == 50u) {
        out.is_branch = true;
        out.is_indirect_branch = true;
        finalize(out, PpcInsnCategory::System, "rfi");
        return;
    }
    if (xo == 150u) {
        finalize(out, PpcInsnCategory::System, "isync");
        return;
    }

    const uint32_t crbd = bits(w, 6u, 10u);
    const uint32_t crba = bits(w, 11u, 15u);
    const uint32_t crbb = bits(w, 16u, 20u);
    const auto cr_ops = [&]() {
        return std::to_string(crbd) + ", " + std::to_string(crba) + ", " + std::to_string(crbb);
    };
    switch (xo) {
        case 33u:  finalize(out, PpcInsnCategory::Integer, "crnor", cr_ops()); return;
        case 129u: finalize(out, PpcInsnCategory::Integer, "crandc", cr_ops()); return;
        case 193u: finalize(out, PpcInsnCategory::Integer, "crxor", cr_ops()); return;
        case 225u: finalize(out, PpcInsnCategory::Integer, "crnand", cr_ops()); return;
        case 257u: finalize(out, PpcInsnCategory::Integer, "crand", cr_ops()); return;
        case 289u: finalize(out, PpcInsnCategory::Integer, "creqv", cr_ops()); return;
        case 417u: finalize(out, PpcInsnCategory::Integer, "crorc", cr_ops()); return;
        case 449u: finalize(out, PpcInsnCategory::Integer, "cror", cr_ops()); return;
        default: break;
    }
    finalize(out, PpcInsnCategory::Unknown, ".long", hex32(w));
}

void decode_primary_31(DecodedPpcInsn& out, uint32_t w) {
    const uint32_t rd = bits(w, 6u, 10u);
    const uint32_t ra = bits(w, 11u, 15u);
    const uint32_t rb = bits(w, 16u, 20u);
    const uint32_t xo = bits(w, 21u, 30u);
    const bool rc = (w & 1u) != 0u;
    const char* dot = rc ? "." : "";

    // SPR move instructions (mflr / mtlr / mfctr / mtctr / mfxer / mtxer / mfspr / mtspr)
    if (xo == 339u) {
        const uint32_t spr = decode_spr_number(w);
        if (const char* sname = spr_short_name(spr)) {
            finalize(out, PpcInsnCategory::Spr, std::string("mf") + sname, gpr(rd));
        } else {
            finalize(out, PpcInsnCategory::Spr, "mfspr", gpr(rd) + ", " + std::to_string(spr));
        }
        return;
    }
    if (xo == 467u) {
        const uint32_t spr = decode_spr_number(w);
        if (const char* sname = spr_short_name(spr)) {
            finalize(out, PpcInsnCategory::Spr, std::string("mt") + sname, gpr(rd));
        } else {
            finalize(out, PpcInsnCategory::Spr, "mtspr", std::to_string(spr) + ", " + gpr(rd));
        }
        return;
    }
    if (xo == 371u) {
        const uint32_t tbr = decode_spr_number(w);
        finalize(out, PpcInsnCategory::Spr, (tbr == 269u) ? "mftbu" : "mftb", gpr(rd));
        return;
    }

    const auto r3_dab = [&]() { return gpr(rd) + ", " + gpr(ra) + ", " + gpr(rb); };
    const auto r3_asb = [&]() { return gpr(ra) + ", " + gpr(rd) + ", " + gpr(rb); };
    const auto ld_idx = [&](const char* m) { finalize(out, PpcInsnCategory::LoadStore, m, r3_dab()); };
    const auto fl_idx = [&](const char* m) { finalize(out, PpcInsnCategory::LoadStore, m, fpr(rd) + ", " + gpr(ra) + ", " + gpr(rb)); };

    switch (xo) {
        case 0u:   finalize(out, PpcInsnCategory::Integer, "cmpw", "cr" + std::to_string(bits(w, 6u, 8u)) + ", " + gpr(ra) + ", " + gpr(rb)); return;
        case 32u:  finalize(out, PpcInsnCategory::Integer, "cmplw", "cr" + std::to_string(bits(w, 6u, 8u)) + ", " + gpr(ra) + ", " + gpr(rb)); return;
        case 8u:   finalize(out, PpcInsnCategory::Integer, std::string("subfc") + dot, r3_dab()); return;
        case 10u:  finalize(out, PpcInsnCategory::Integer, std::string("addc") + dot, r3_dab()); return;
        case 11u:  finalize(out, PpcInsnCategory::Integer, std::string("mulhwu") + dot, r3_dab()); return;
        case 19u:  finalize(out, PpcInsnCategory::Spr, "mfcr", gpr(rd)); return;
        case 20u:  ld_idx("lwarx"); return;
        case 23u:  ld_idx("lwzx"); return;
        case 24u:  finalize(out, PpcInsnCategory::Integer, std::string("slw") + dot, r3_asb()); return;
        case 26u:  finalize(out, PpcInsnCategory::Integer, std::string("cntlzw") + dot, gpr(ra) + ", " + gpr(rd)); return;
        case 28u:  finalize(out, PpcInsnCategory::Integer, std::string("and") + dot, r3_asb()); return;
        case 40u:  finalize(out, PpcInsnCategory::Integer, std::string("subf") + dot, r3_dab()); return;
        case 54u:  finalize(out, PpcInsnCategory::System, "dcbst", gpr(ra) + ", " + gpr(rb)); return;
        case 55u:  ld_idx("lwzux"); return;
        case 60u:  finalize(out, PpcInsnCategory::Integer, std::string("andc") + dot, r3_asb()); return;
        case 75u:  finalize(out, PpcInsnCategory::Integer, std::string("mulhw") + dot, r3_dab()); return;
        case 83u:  finalize(out, PpcInsnCategory::Spr, "mfmsr", gpr(rd)); return;
        case 86u:  finalize(out, PpcInsnCategory::System, "dcbf", gpr(ra) + ", " + gpr(rb)); return;
        case 87u:  ld_idx("lbzx"); return;
        case 104u: finalize(out, PpcInsnCategory::Integer, std::string("neg") + dot, gpr(rd) + ", " + gpr(ra)); return;
        case 119u: ld_idx("lbzux"); return;
        case 124u: finalize(out, PpcInsnCategory::Integer, std::string("nor") + dot, r3_asb()); return;
        case 136u: finalize(out, PpcInsnCategory::Integer, std::string("subfe") + dot, r3_dab()); return;
        case 138u: finalize(out, PpcInsnCategory::Integer, std::string("adde") + dot, r3_dab()); return;
        case 144u: finalize(out, PpcInsnCategory::Spr, "mtcrf", hex16(bits(w, 12u, 19u)) + ", " + gpr(rd)); return;
        case 146u: finalize(out, PpcInsnCategory::Spr, "mtmsr", gpr(rd)); return;
        case 150u: ld_idx("stwcx."); return;
        case 151u: ld_idx("stwx"); return;
        case 183u: ld_idx("stwux"); return;
        case 200u: finalize(out, PpcInsnCategory::Integer, std::string("subfze") + dot, gpr(rd) + ", " + gpr(ra)); return;
        case 202u: finalize(out, PpcInsnCategory::Integer, std::string("addze") + dot, gpr(rd) + ", " + gpr(ra)); return;
        case 215u: ld_idx("stbx"); return;
        case 235u: finalize(out, PpcInsnCategory::Integer, std::string("mullw") + dot, r3_dab()); return;
        case 247u: ld_idx("stbux"); return;
        case 266u: finalize(out, PpcInsnCategory::Integer, std::string("add") + dot, r3_dab()); return;
        case 279u: ld_idx("lhzx"); return;
        case 284u: finalize(out, PpcInsnCategory::Integer, std::string("eqv") + dot, r3_asb()); return;
        case 311u: ld_idx("lhzux"); return;
        case 316u: finalize(out, PpcInsnCategory::Integer, std::string("xor") + dot, r3_asb()); return;
        case 343u: ld_idx("lhax"); return;
        case 407u: ld_idx("sthx"); return;
        case 412u: finalize(out, PpcInsnCategory::Integer, std::string("orc") + dot, r3_asb()); return;
        case 444u:
            if (rd == rb) {
                finalize(out, PpcInsnCategory::Integer, std::string("mr") + dot, gpr(ra) + ", " + gpr(rd));
            } else {
                finalize(out, PpcInsnCategory::Integer, std::string("or") + dot, r3_asb());
            }
            return;
        case 459u: finalize(out, PpcInsnCategory::Integer, std::string("divwu") + dot, r3_dab()); return;
        case 470u: finalize(out, PpcInsnCategory::System, "dcbi", gpr(ra) + ", " + gpr(rb)); return;
        case 476u: finalize(out, PpcInsnCategory::Integer, std::string("nand") + dot, r3_asb()); return;
        case 491u: finalize(out, PpcInsnCategory::Integer, std::string("divw") + dot, r3_dab()); return;
        case 512u: finalize(out, PpcInsnCategory::Spr, "mcrxr", "cr" + std::to_string(bits(w, 6u, 8u))); return;
        case 534u: ld_idx("lwbrx"); return;
        case 535u: fl_idx("lfsx"); return;
        case 536u: finalize(out, PpcInsnCategory::Integer, std::string("srw") + dot, r3_asb()); return;
        case 567u: fl_idx("lfsux"); return;
        case 598u: finalize(out, PpcInsnCategory::System, "sync"); return;
        case 599u: fl_idx("lfdx"); return;
        case 662u: ld_idx("stwbrx"); return;
        case 663u: fl_idx("stfsx"); return;
        case 727u: fl_idx("stfdx"); return;
        case 790u: ld_idx("lhbrx"); return;
        case 792u: finalize(out, PpcInsnCategory::Integer, std::string("sraw") + dot, r3_asb()); return;
        case 824u: finalize(out, PpcInsnCategory::Integer, std::string("srawi") + dot, gpr(ra) + ", " + gpr(rd) + ", " + std::to_string(rb)); return;
        case 854u: finalize(out, PpcInsnCategory::System, "eieio"); return;
        case 918u: ld_idx("sthbrx"); return;
        case 922u: finalize(out, PpcInsnCategory::Integer, std::string("extsh") + dot, gpr(ra) + ", " + gpr(rd)); return;
        case 954u: finalize(out, PpcInsnCategory::Integer, std::string("extsb") + dot, gpr(ra) + ", " + gpr(rd)); return;
        case 982u: finalize(out, PpcInsnCategory::System, "icbi", gpr(ra) + ", " + gpr(rb)); return;
        case 1014u: finalize(out, PpcInsnCategory::System, "dcbz", gpr(ra) + ", " + gpr(rb)); return;
        default: break;
    }

    finalize(out, PpcInsnCategory::Unknown, ".long", hex32(w));
}

void decode_primary_59_63(DecodedPpcInsn& out, uint32_t w, bool is_single) {
    const uint32_t fd = bits(w, 6u, 10u);
    const uint32_t fa = bits(w, 11u, 15u);
    const uint32_t fb = bits(w, 16u, 20u);
    const uint32_t fc = bits(w, 21u, 25u);
    const uint32_t xo5 = bits(w, 26u, 30u);
    const uint32_t xo10 = bits(w, 21u, 30u);
    const bool rc = (w & 1u) != 0u;
    const char* s = is_single ? "s" : "";
    const char* dot = rc ? "." : "";

    switch (xo5) {
        case 18u: finalize(out, PpcInsnCategory::Float, std::string("fdiv") + s + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 20u: finalize(out, PpcInsnCategory::Float, std::string("fsub") + s + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 21u: finalize(out, PpcInsnCategory::Float, std::string("fadd") + s + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
        case 23u: if (!is_single) { finalize(out, PpcInsnCategory::Float, std::string("fsel") + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return; } break;
        case 24u: if (is_single) { finalize(out, PpcInsnCategory::Float, std::string("fres") + dot, fpr(fd) + ", " + fpr(fb)); return; } break;
        case 25u: finalize(out, PpcInsnCategory::Float, std::string("fmul") + s + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc)); return;
        case 26u: if (!is_single) { finalize(out, PpcInsnCategory::Float, std::string("frsqrte") + dot, fpr(fd) + ", " + fpr(fb)); return; } break;
        case 28u: finalize(out, PpcInsnCategory::Float, std::string("fmsub") + s + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 29u: finalize(out, PpcInsnCategory::Float, std::string("fmadd") + s + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 30u: finalize(out, PpcInsnCategory::Float, std::string("fnmsub") + s + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        case 31u: finalize(out, PpcInsnCategory::Float, std::string("fnmadd") + s + dot, fpr(fd) + ", " + fpr(fa) + ", " + fpr(fc) + ", " + fpr(fb)); return;
        default: break;
    }

    if (!is_single) {
        const uint32_t crfd = bits(w, 6u, 8u);
        switch (xo10) {
            case 0u:   finalize(out, PpcInsnCategory::Float, "fcmpu", "cr" + std::to_string(crfd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
            case 12u:  finalize(out, PpcInsnCategory::Float, std::string("frsp") + dot, fpr(fd) + ", " + fpr(fb)); return;
            case 14u:  finalize(out, PpcInsnCategory::Float, std::string("fctiw") + dot, fpr(fd) + ", " + fpr(fb)); return;
            case 15u:  finalize(out, PpcInsnCategory::Float, std::string("fctiwz") + dot, fpr(fd) + ", " + fpr(fb)); return;
            case 32u:  finalize(out, PpcInsnCategory::Float, "fcmpo", "cr" + std::to_string(crfd) + ", " + fpr(fa) + ", " + fpr(fb)); return;
            case 40u:  finalize(out, PpcInsnCategory::Float, std::string("fneg") + dot, fpr(fd) + ", " + fpr(fb)); return;
            case 72u:  finalize(out, PpcInsnCategory::Float, std::string("fmr") + dot, fpr(fd) + ", " + fpr(fb)); return;
            case 136u: finalize(out, PpcInsnCategory::Float, std::string("fnabs") + dot, fpr(fd) + ", " + fpr(fb)); return;
            case 264u: finalize(out, PpcInsnCategory::Float, std::string("fabs") + dot, fpr(fd) + ", " + fpr(fb)); return;
            case 583u: finalize(out, PpcInsnCategory::Float, std::string("mffs") + dot, fpr(fd)); return;
            case 711u: finalize(out, PpcInsnCategory::Float, std::string("mtfsf") + dot, hex16(bits(w, 7u, 14u)) + ", " + fpr(fb)); return;
            default: break;
        }
    }

    finalize(out, PpcInsnCategory::Unknown, ".long", hex32(w));
}

void append_disasm_window(
    std::ostringstream& oss,
    const char* title,
    uint32_t center_addr,
    uint32_t words_before,
    uint32_t words_after,
    const ReadBe32Fn& read_be32,
    uint32_t highlight_pc,
    uint32_t highlight_callsite
) {
    oss << title << " (center=" << hex32(center_addr) << "):\n";
    if (center_addr == 0u) {
        oss << "  <unmapped 0x00000000>\n";
        return;
    }
    const uint32_t aligned = center_addr & ~3u;
    const uint32_t start = (aligned >= words_before * 4u) ? (aligned - words_before * 4u) : 0u;
    const uint32_t total = words_before + words_after + 1u;
    for (uint32_t i = 0u; i < total; ++i) {
        const uint32_t addr = start + i * 4u;
        uint32_t word = 0u;
        const bool ok = read_be32 ? read_be32(addr, word) : false;

        const char* marker = "   ";
        if (addr == highlight_pc) {
            marker = ">>>";
        } else if (highlight_callsite != 0u && addr == highlight_callsite) {
            marker = "LR>";
        }

        if (!ok) {
            oss << "  " << marker << " " << hex32(addr) << ": <unreadable>\n";
            continue;
        }
        const DecodedPpcInsn insn = decode_ppc_insn(addr, word);
        oss << "  " << marker << " " << hex32(addr) << ": " << hex32(word) << "  " << insn.full_text;
        if (highlight_callsite != 0u && addr == highlight_callsite) {
            oss << "   ; [LR-4 CALLSITE]";
        }
        oss << "\n";
    }
}

uint32_t bswap32_local(uint32_t v) noexcept {
    return ((v & 0xFF000000u) >> 24u) |
           ((v & 0x00FF0000u) >> 8u)  |
           ((v & 0x0000FF00u) << 8u)  |
           ((v & 0x000000FFu) << 24u);
}

} // namespace

DecodedPpcInsn decode_ppc_insn(uint32_t pc, uint32_t word) {
    DecodedPpcInsn out{};
    out.pc = pc;
    out.raw_word = word;

    const uint32_t op = bits(word, 0u, 5u);
    const uint32_t rd = bits(word, 6u, 10u);
    const uint32_t ra = bits(word, 11u, 15u);
    const int32_t simm = sign_extend(bits(word, 16u, 31u), 16u);
    const uint32_t uimm = bits(word, 16u, 31u);

    switch (op) {
        case 3u:
            finalize(out, PpcInsnCategory::System, "twi", std::to_string(rd) + ", " + gpr(ra) + ", " + simm_str(simm));
            return out;
        case 4u:
            decode_primary_4(out, word);
            return out;
        case 7u:
            finalize(out, PpcInsnCategory::Integer, "mulli", gpr(rd) + ", " + gpr(ra) + ", " + simm_str(simm));
            return out;
        case 8u:
            finalize(out, PpcInsnCategory::Integer, "subfic", gpr(rd) + ", " + gpr(ra) + ", " + simm_str(simm));
            return out;
        case 10u:
            finalize(out, PpcInsnCategory::Integer, "cmplwi", "cr" + std::to_string(bits(word, 6u, 8u)) + ", " + gpr(ra) + ", " + hex16(uimm));
            return out;
        case 11u:
            finalize(out, PpcInsnCategory::Integer, "cmpwi", "cr" + std::to_string(bits(word, 6u, 8u)) + ", " + gpr(ra) + ", " + simm_str(simm));
            return out;
        case 12u:
            finalize(out, PpcInsnCategory::Integer, "addic", gpr(rd) + ", " + gpr(ra) + ", " + simm_str(simm));
            return out;
        case 13u:
            finalize(out, PpcInsnCategory::Integer, "addic.", gpr(rd) + ", " + gpr(ra) + ", " + simm_str(simm));
            return out;
        case 14u:
            if (ra == 0u) {
                finalize(out, PpcInsnCategory::Integer, "li", gpr(rd) + ", " + simm_str(simm));
            } else {
                finalize(out, PpcInsnCategory::Integer, "addi", gpr(rd) + ", " + gpr(ra) + ", " + simm_str(simm));
            }
            return out;
        case 15u:
            if (ra == 0u) {
                finalize(out, PpcInsnCategory::Integer, "lis", gpr(rd) + ", " + simm_str(simm));
            } else {
                finalize(out, PpcInsnCategory::Integer, "addis", gpr(rd) + ", " + gpr(ra) + ", " + simm_str(simm));
            }
            return out;
        case 16u: {
            const uint32_t bo = bits(word, 6u, 10u);
            const uint32_t bi = bits(word, 11u, 15u);
            const int32_t bd = sign_extend(bits(word, 16u, 29u) << 2u, 16u);
            const bool aa = (word & 2u) != 0u;
            const bool lk = (word & 1u) != 0u;
            const uint32_t target = aa ? static_cast<uint32_t>(bd) : (pc + static_cast<uint32_t>(bd));
            out.is_branch = true;
            out.is_link = lk;
            out.branch_target = target;
            const std::string mnem = cond_branch_mnemonic("b", bo, bi, lk, aa);
            const uint32_t crf = bi >> 2u;
            std::string ops;
            if (mnem.rfind("bc", 0u) == 0u) {
                ops = std::to_string(bo) + ", " + std::to_string(bi) + ", " + hex32(target);
            } else if (crf != 0u && (bo & 0x10u) == 0u) {
                ops = "cr" + std::to_string(crf) + ", " + hex32(target);
            } else {
                ops = hex32(target);
            }
            finalize(out, PpcInsnCategory::Branch, mnem, ops);
            return out;
        }
        case 17u:
            finalize(out, PpcInsnCategory::System, "sc");
            return out;
        case 18u: {
            const int32_t li = sign_extend(bits(word, 6u, 29u) << 2u, 26u);
            const bool aa = (word & 2u) != 0u;
            const bool lk = (word & 1u) != 0u;
            const uint32_t target = aa ? static_cast<uint32_t>(li) : (pc + static_cast<uint32_t>(li));
            out.is_branch = true;
            out.is_link = lk;
            out.branch_target = target;
            std::string mnem = "b";
            if (lk) mnem.push_back('l');
            if (aa) mnem.push_back('a');
            finalize(out, PpcInsnCategory::Branch, mnem, hex32(target));
            return out;
        }
        case 19u:
            decode_primary_19(out, word);
            return out;
        case 20u:
        case 21u:
        case 23u: {
            const uint32_t sh_or_rb = bits(word, 16u, 20u);
            const uint32_t mb = bits(word, 21u, 25u);
            const uint32_t me = bits(word, 26u, 30u);
            const char* dot = (word & 1u) ? "." : "";
            const char* m = (op == 20u) ? "rlwimi" : ((op == 21u) ? "rlwinm" : "rlwnm");
            const std::string third = (op == 23u) ? gpr(sh_or_rb) : std::to_string(sh_or_rb);
            finalize(out, PpcInsnCategory::Integer, std::string(m) + dot,
                     gpr(ra) + ", " + gpr(rd) + ", " + third + ", " + std::to_string(mb) + ", " + std::to_string(me));
            return out;
        }
        case 24u:
            if (word == 0x60000000u) {
                finalize(out, PpcInsnCategory::Integer, "nop");
            } else {
                finalize(out, PpcInsnCategory::Integer, "ori", gpr(ra) + ", " + gpr(rd) + ", " + hex16(uimm));
            }
            return out;
        case 25u: finalize(out, PpcInsnCategory::Integer, "oris", gpr(ra) + ", " + gpr(rd) + ", " + hex16(uimm)); return out;
        case 26u: finalize(out, PpcInsnCategory::Integer, "xori", gpr(ra) + ", " + gpr(rd) + ", " + hex16(uimm)); return out;
        case 27u: finalize(out, PpcInsnCategory::Integer, "xoris", gpr(ra) + ", " + gpr(rd) + ", " + hex16(uimm)); return out;
        case 28u: finalize(out, PpcInsnCategory::Integer, "andi.", gpr(ra) + ", " + gpr(rd) + ", " + hex16(uimm)); return out;
        case 29u: finalize(out, PpcInsnCategory::Integer, "andis.", gpr(ra) + ", " + gpr(rd) + ", " + hex16(uimm)); return out;
        case 31u:
            decode_primary_31(out, word);
            return out;
        case 32u: finalize(out, PpcInsnCategory::LoadStore, "lwz",  gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 33u: finalize(out, PpcInsnCategory::LoadStore, "lwzu", gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 34u: finalize(out, PpcInsnCategory::LoadStore, "lbz",  gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 35u: finalize(out, PpcInsnCategory::LoadStore, "lbzu", gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 36u: finalize(out, PpcInsnCategory::LoadStore, "stw",  gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 37u: finalize(out, PpcInsnCategory::LoadStore, "stwu", gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 38u: finalize(out, PpcInsnCategory::LoadStore, "stb",  gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 39u: finalize(out, PpcInsnCategory::LoadStore, "stbu", gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 40u: finalize(out, PpcInsnCategory::LoadStore, "lhz",  gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 41u: finalize(out, PpcInsnCategory::LoadStore, "lhzu", gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 42u: finalize(out, PpcInsnCategory::LoadStore, "lha",  gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 43u: finalize(out, PpcInsnCategory::LoadStore, "lhau", gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 44u: finalize(out, PpcInsnCategory::LoadStore, "sth",  gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 45u: finalize(out, PpcInsnCategory::LoadStore, "sthu", gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 46u: finalize(out, PpcInsnCategory::LoadStore, "lmw",  gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 47u: finalize(out, PpcInsnCategory::LoadStore, "stmw", gpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 48u: finalize(out, PpcInsnCategory::LoadStore, "lfs",  fpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 49u: finalize(out, PpcInsnCategory::LoadStore, "lfsu", fpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 50u: finalize(out, PpcInsnCategory::LoadStore, "lfd",  fpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 51u: finalize(out, PpcInsnCategory::LoadStore, "lfdu", fpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 52u: finalize(out, PpcInsnCategory::LoadStore, "stfs", fpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 53u: finalize(out, PpcInsnCategory::LoadStore, "stfsu", fpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 54u: finalize(out, PpcInsnCategory::LoadStore, "stfd", fpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 55u: finalize(out, PpcInsnCategory::LoadStore, "stfdu", fpr(rd) + ", " + mem_disp(simm, ra)); return out;
        case 56u:
        case 57u:
        case 60u:
        case 61u: {
            const uint32_t wbit = bits(word, 16u, 16u);
            const uint32_t qr = bits(word, 17u, 19u);
            const int32_t d12 = sign_extend(bits(word, 20u, 31u), 12u);
            const char* mnem = "psq_l";
            if (op == 57u) mnem = "psq_lu";
            else if (op == 60u) mnem = "psq_st";
            else if (op == 61u) mnem = "psq_stu";
            finalize(out, PpcInsnCategory::PairedSingles, mnem,
                     fpr(rd) + ", " + mem_disp(d12, ra) + ", " +
                     std::to_string(wbit) + ", qr" + std::to_string(qr));
            return out;
        }
        case 59u:
            decode_primary_59_63(out, word, true);
            return out;
        case 63u:
            decode_primary_59_63(out, word, false);
            return out;
        default:
            finalize(out, PpcInsnCategory::Unknown, ".long", hex32(word));
            return out;
    }
}

std::string format_crash_trace_context(
    const CrashTraceContextOptions& opts,
    const ReadBe32Fn& read_be32
) {
    std::ostringstream oss;
    oss << "=== PPC Crash / Callsite Diagnostic Context ===\n";
    oss << "PC=" << hex32(opts.pc)
        << "  LR=" << hex32(opts.lr)
        << "  CTR=" << hex32(opts.ctr)
        << "  SP=" << hex32(opts.sp) << "\n";

    const uint32_t lr_callsite = (opts.lr >= 4u) ? ((opts.lr - 4u) & ~3u) : 0u;
    if (opts.pc == 0u) {
        oss << "[JUMP-TO-ZERO DETECTED] Execution branched to 0x00000000";
        if (lr_callsite != 0u) {
            uint32_t call_word = 0u;
            if (read_be32 && read_be32(lr_callsite, call_word)) {
                const DecodedPpcInsn call_insn = decode_ppc_insn(lr_callsite, call_word);
                oss << "; likely callsite at LR-4 (" << hex32(lr_callsite)
                    << "): " << call_insn.full_text;
            }
        }
        oss << "\n";
    }

    const uint32_t wb = std::min<uint32_t>(opts.words_before, 16u);
    const uint32_t wa = std::min<uint32_t>(opts.words_after, 16u);

    append_disasm_window(oss, "[PC Window]", opts.pc, wb, wa, read_be32, opts.pc, lr_callsite);
    if (opts.lr != 0u && (opts.pc == 0u || (opts.lr & ~3u) != (opts.pc & ~3u))) {
        append_disasm_window(oss, "[LR Callsite Window]", lr_callsite, wb, wa, read_be32, opts.pc, lr_callsite);
    }

    if (!opts.callstack_lrs.empty()) {
        oss << "[Callstack LRs]\n";
        for (size_t i = 0u; i < opts.callstack_lrs.size(); ++i) {
            const uint32_t frame_lr = opts.callstack_lrs[i];
            const uint32_t site = (frame_lr >= 4u) ? ((frame_lr - 4u) & ~3u) : 0u;
            oss << "  #" << i << " LR=" << hex32(frame_lr);
            uint32_t cw = 0u;
            if (site != 0u && read_be32 && read_be32(site, cw)) {
                oss << "  (LR-4 " << hex32(site) << ": " << decode_ppc_insn(site, cw).full_text << ")";
            }
            oss << "\n";
        }
    }

    return oss.str();
}

std::string format_crash_trace_context(
    const CrashTraceContextOptions& opts,
    uint32_t buffer_base_vaddr,
    const uint32_t* be_words,
    size_t word_count,
    bool words_are_host_endian
) {
    const ReadBe32Fn reader = [=](uint32_t vaddr, uint32_t& out_word) -> bool {
        if (be_words == nullptr || word_count == 0u || (vaddr & 3u) != 0u) {
            return false;
        }
        if (vaddr < buffer_base_vaddr) {
            return false;
        }
        const uint32_t byte_off = vaddr - buffer_base_vaddr;
        const size_t idx = static_cast<size_t>(byte_off >> 2u);
        if (idx >= word_count) {
            return false;
        }
        out_word = words_are_host_endian ? be_words[idx] : bswap32_local(be_words[idx]);
        return true;
    };
    return format_crash_trace_context(opts, reader);
}

} // namespace vj::runtime
