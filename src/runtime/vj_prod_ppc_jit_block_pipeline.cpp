#include "vj_prod_ppc_jit_block_pipeline.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>

namespace vj::runtime {

namespace {

constexpr uint32_t kFprfMask = 0x0001F000u;

int32_t sign_extend(uint32_t val, unsigned bits) noexcept {
    const unsigned shift = 32u - bits;
    return static_cast<int32_t>(val << shift) >> static_cast<int32_t>(shift);
}

uint8_t classify_fprf_code(double v) noexcept {
    if (std::isnan(v)) return 0x11u;
    if (std::isinf(v)) return std::signbit(v) ? 0x09u : 0x05u;
    if (v == 0.0) return std::signbit(v) ? 0x12u : 0x02u;
    return std::signbit(v) ? 0x08u : 0x04u;
}

} // namespace

void VjProdPpcJitBlockPipeline::reset() {
    block_cache_.clear();
}

// ---- Encoders ----
uint32_t VjProdPpcJitBlockPipeline::enc_addi(uint8_t rd, uint8_t ra, int16_t simm) noexcept {
    return (14u << 26u) | (static_cast<uint32_t>(rd & 31u) << 21u) |
           (static_cast<uint32_t>(ra & 31u) << 16u) | static_cast<uint16_t>(simm);
}

uint32_t VjProdPpcJitBlockPipeline::enc_ori(uint8_t ra, uint8_t rs, uint16_t uimm) noexcept {
    return (24u << 26u) | (static_cast<uint32_t>(rs & 31u) << 21u) |
           (static_cast<uint32_t>(ra & 31u) << 16u) | static_cast<uint32_t>(uimm);
}

uint32_t VjProdPpcJitBlockPipeline::enc_add(uint8_t rd, uint8_t ra, uint8_t rb, bool rc) noexcept {
    return (31u << 26u) | (static_cast<uint32_t>(rd & 31u) << 21u) |
           (static_cast<uint32_t>(ra & 31u) << 16u) | (static_cast<uint32_t>(rb & 31u) << 11u) |
           (266u << 1u) | (rc ? 1u : 0u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_addc(uint8_t rd, uint8_t ra, uint8_t rb, bool rc) noexcept {
    return (31u << 26u) | (static_cast<uint32_t>(rd & 31u) << 21u) |
           (static_cast<uint32_t>(ra & 31u) << 16u) | (static_cast<uint32_t>(rb & 31u) << 11u) |
           (10u << 1u) | (rc ? 1u : 0u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_adde(uint8_t rd, uint8_t ra, uint8_t rb, bool rc) noexcept {
    return (31u << 26u) | (static_cast<uint32_t>(rd & 31u) << 21u) |
           (static_cast<uint32_t>(ra & 31u) << 16u) | (static_cast<uint32_t>(rb & 31u) << 11u) |
           (138u << 1u) | (rc ? 1u : 0u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_subf(uint8_t rd, uint8_t ra, uint8_t rb, bool rc) noexcept {
    return (31u << 26u) | (static_cast<uint32_t>(rd & 31u) << 21u) |
           (static_cast<uint32_t>(ra & 31u) << 16u) | (static_cast<uint32_t>(rb & 31u) << 11u) |
           (40u << 1u) | (rc ? 1u : 0u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_mullw(uint8_t rd, uint8_t ra, uint8_t rb, bool rc) noexcept {
    return (31u << 26u) | (static_cast<uint32_t>(rd & 31u) << 21u) |
           (static_cast<uint32_t>(ra & 31u) << 16u) | (static_cast<uint32_t>(rb & 31u) << 11u) |
           (235u << 1u) | (rc ? 1u : 0u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_cmpwi(uint8_t crfd, uint8_t ra, int16_t simm) noexcept {
    return (11u << 26u) | (static_cast<uint32_t>(crfd & 7u) << 23u) |
           (static_cast<uint32_t>(ra & 31u) << 16u) | static_cast<uint16_t>(simm);
}

uint32_t VjProdPpcJitBlockPipeline::enc_bc(uint8_t bo, uint8_t bi, int16_t byte_disp, bool lk) noexcept {
    return (16u << 26u) | (static_cast<uint32_t>(bo & 31u) << 21u) |
           (static_cast<uint32_t>(bi & 31u) << 16u) |
           (static_cast<uint32_t>(static_cast<uint16_t>(byte_disp)) & 0xFFFCu) |
           (lk ? 1u : 0u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_b(int32_t byte_disp, bool lk) noexcept {
    return (18u << 26u) | (static_cast<uint32_t>(byte_disp) & 0x03FFFFFCu) | (lk ? 1u : 0u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_mtctr(uint8_t rs) noexcept {
    // mtspr CTR (SPR 9 -> encoded as 0x120)
    return (31u << 26u) | (static_cast<uint32_t>(rs & 31u) << 21u) | (9u << 16u) | (467u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_fadd(uint8_t fd, uint8_t fa, uint8_t fb) noexcept {
    return (63u << 26u) | (static_cast<uint32_t>(fd & 31u) << 21u) |
           (static_cast<uint32_t>(fa & 31u) << 16u) | (static_cast<uint32_t>(fb & 31u) << 11u) |
           (21u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_fsub(uint8_t fd, uint8_t fa, uint8_t fb) noexcept {
    return (63u << 26u) | (static_cast<uint32_t>(fd & 31u) << 21u) |
           (static_cast<uint32_t>(fa & 31u) << 16u) | (static_cast<uint32_t>(fb & 31u) << 11u) |
           (20u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_fmul(uint8_t fd, uint8_t fa, uint8_t fc) noexcept {
    return (63u << 26u) | (static_cast<uint32_t>(fd & 31u) << 21u) |
           (static_cast<uint32_t>(fa & 31u) << 16u) | (static_cast<uint32_t>(fc & 31u) << 6u) |
           (25u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_fmadd(uint8_t fd, uint8_t fa, uint8_t fc, uint8_t fb) noexcept {
    return (63u << 26u) | (static_cast<uint32_t>(fd & 31u) << 21u) |
           (static_cast<uint32_t>(fa & 31u) << 16u) | (static_cast<uint32_t>(fb & 31u) << 11u) |
           (static_cast<uint32_t>(fc & 31u) << 6u) | (29u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_ps_add(uint8_t fd, uint8_t fa, uint8_t fb) noexcept {
    return (4u << 26u) | (static_cast<uint32_t>(fd & 31u) << 21u) |
           (static_cast<uint32_t>(fa & 31u) << 16u) | (static_cast<uint32_t>(fb & 31u) << 11u) |
           (21u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_ps_madds0(uint8_t fd, uint8_t fa, uint8_t fc, uint8_t fb) noexcept {
    return (4u << 26u) | (static_cast<uint32_t>(fd & 31u) << 21u) |
           (static_cast<uint32_t>(fa & 31u) << 16u) | (static_cast<uint32_t>(fb & 31u) << 11u) |
           (static_cast<uint32_t>(fc & 31u) << 6u) | (14u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_ps_sum0(uint8_t fd, uint8_t fa, uint8_t fc, uint8_t fb) noexcept {
    return (4u << 26u) | (static_cast<uint32_t>(fd & 31u) << 21u) |
           (static_cast<uint32_t>(fa & 31u) << 16u) | (static_cast<uint32_t>(fb & 31u) << 11u) |
           (static_cast<uint32_t>(fc & 31u) << 6u) | (10u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_ps_merge00(uint8_t fd, uint8_t fa, uint8_t fb) noexcept {
    return (4u << 26u) | (static_cast<uint32_t>(fd & 31u) << 21u) |
           (static_cast<uint32_t>(fa & 31u) << 16u) | (static_cast<uint32_t>(fb & 31u) << 11u) |
           (528u << 1u);
}

uint32_t VjProdPpcJitBlockPipeline::enc_wgp_push32(uint8_t rs) noexcept {
    // Synthetic WGP burst write opcode (op=62 unused on 32-bit Gekko, subop=1)
    return (62u << 26u) | (static_cast<uint32_t>(rs & 31u) << 21u) | 1u;
}

// ---- Decoder ----
ProdPpcDecodedOp VjProdPpcJitBlockPipeline::decode_word(uint32_t pc, uint32_t word) noexcept {
    ProdPpcDecodedOp d{};
    d.pc       = pc;
    d.raw_word = word;

    const uint8_t op = static_cast<uint8_t>((word >> 26u) & 0x3Fu);
    const uint8_t a  = static_cast<uint8_t>((word >> 21u) & 0x1Fu);
    const uint8_t b  = static_cast<uint8_t>((word >> 16u) & 0x1Fu);
    const uint8_t c  = static_cast<uint8_t>((word >> 11u) & 0x1Fu);
    const uint8_t f  = static_cast<uint8_t>((word >> 6u) & 0x1Fu);
    const bool    rc = (word & 1u) != 0u;

    if (word == 0x60000000u) {
        d.op   = ProdPpcOp::Nop;
        d.kind = PredecodedOpKind::Integer;
        return d;
    }

    switch (op) {
        case 14u: // addi
            d.op         = ProdPpcOp::Addi;
            d.kind       = PredecodedOpKind::Integer;
            d.rd         = a;
            d.ra         = b;
            d.imm        = sign_extend(word & 0xFFFFu, 16u);
            d.gpr_writes = (uint32_t{1u} << d.rd);
            if (d.ra != 0u) d.gpr_reads = (uint32_t{1u} << d.ra);
            return d;
        case 24u: // ori
            d.op         = ProdPpcOp::Ori;
            d.kind       = PredecodedOpKind::Integer;
            d.rd         = b; // destination is rA
            d.ra         = a; // source is rS
            d.imm        = static_cast<int32_t>(word & 0xFFFFu);
            d.gpr_reads  = (uint32_t{1u} << d.ra);
            d.gpr_writes = (uint32_t{1u} << d.rd);
            return d;
        case 11u: // cmpwi
            d.op        = ProdPpcOp::Cmpwi;
            d.kind      = PredecodedOpKind::Integer;
            d.crfd      = static_cast<uint8_t>((word >> 23u) & 7u);
            d.ra        = b;
            d.imm       = sign_extend(word & 0xFFFFu, 16u);
            d.gpr_reads = (uint32_t{1u} << d.ra);
            d.cr_writes = static_cast<uint8_t>(1u << d.crfd);
            return d;
        case 16u: // bc
            d.op            = ProdPpcOp::Bc;
            d.kind          = PredecodedOpKind::BranchConditional;
            d.bo            = a;
            d.bi            = b;
            d.imm           = sign_extend(word & 0xFFFCu, 16u);
            d.link_lr       = rc;
            d.terminates    = true;
            if ((d.bo & 0x10u) == 0u) {
                d.cr_reads = static_cast<uint8_t>(1u << (d.bi >> 2u));
            }
            d.branch_target = pc + static_cast<uint32_t>(d.imm);
            return d;
        case 18u: // b
            d.op            = ProdPpcOp::B;
            d.kind          = PredecodedOpKind::BranchDirect;
            d.imm           = sign_extend(word & 0x03FFFFFCu, 26u);
            d.link_lr       = rc;
            d.terminates    = true;
            d.branch_target = pc + static_cast<uint32_t>(d.imm);
            return d;
        case 31u: {
            const uint16_t xo = static_cast<uint16_t>((word >> 1u) & 0x3FFu);
            d.rd         = a;
            d.ra         = b;
            d.rb         = c;
            d.record_cr0 = rc;
            d.kind       = PredecodedOpKind::Integer;
            if (xo == 467u && b == 9u) {
                d.op        = ProdPpcOp::MtsprCtr;
                d.kind      = PredecodedOpKind::Spr;
                d.gpr_reads = (uint32_t{1u} << a);
                return d;
            }
            if (xo == 266u)      d.op = ProdPpcOp::Add;
            else if (xo == 10u)  d.op = ProdPpcOp::Addc;
            else if (xo == 138u) d.op = ProdPpcOp::Adde;
            else if (xo == 40u)  d.op = ProdPpcOp::Subf;
            else if (xo == 235u) d.op = ProdPpcOp::Mullw;
            else return d;
            d.gpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rb);
            d.gpr_writes = (uint32_t{1u} << d.rd);
            if (rc) d.cr_writes = 0x01u;
            return d;
        }
        case 63u: {
            const uint16_t xo5 = static_cast<uint16_t>((word >> 1u) & 0x1Fu);
            d.rd     = a;
            d.ra     = b;
            d.rb     = c;
            d.rc_reg = f;
            d.kind   = PredecodedOpKind::Float;
            if (xo5 == 21u) {
                d.op         = ProdPpcOp::Fadd;
                d.fpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rb);
                d.fpr_writes = (uint32_t{1u} << d.rd);
            } else if (xo5 == 20u) {
                d.op         = ProdPpcOp::Fsub;
                d.fpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rb);
                d.fpr_writes = (uint32_t{1u} << d.rd);
            } else if (xo5 == 25u) {
                d.op         = ProdPpcOp::Fmul;
                d.fpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rc_reg);
                d.fpr_writes = (uint32_t{1u} << d.rd);
            } else if (xo5 == 29u) {
                d.op         = ProdPpcOp::Fmadd;
                d.fpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rb) | (uint32_t{1u} << d.rc_reg);
                d.fpr_writes = (uint32_t{1u} << d.rd);
            }
            return d;
        }
        case 4u: {
            const uint16_t xo5  = static_cast<uint16_t>((word >> 1u) & 0x1Fu);
            const uint16_t xo10 = static_cast<uint16_t>((word >> 1u) & 0x3FFu);
            d.rd     = a;
            d.ra     = b;
            d.rb     = c;
            d.rc_reg = f;
            d.kind   = PredecodedOpKind::PairedSingles;
            if (xo10 == 528u) {
                d.op         = ProdPpcOp::PsMerge00;
                d.fpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rb);
                d.fpr_writes = (uint32_t{1u} << d.rd);
            } else if (xo5 == 21u) {
                d.op         = ProdPpcOp::PsAdd;
                d.fpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rb);
                d.fpr_writes = (uint32_t{1u} << d.rd);
            } else if (xo5 == 14u) {
                d.op         = ProdPpcOp::PsMadds0;
                d.fpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rb) | (uint32_t{1u} << d.rc_reg);
                d.fpr_writes = (uint32_t{1u} << d.rd);
            } else if (xo5 == 10u) {
                d.op         = ProdPpcOp::PsSum0;
                d.fpr_reads  = (uint32_t{1u} << d.ra) | (uint32_t{1u} << d.rb) | (uint32_t{1u} << d.rc_reg);
                d.fpr_writes = (uint32_t{1u} << d.rd);
            }
            return d;
        }
        case 62u:
            if ((word & 0xFu) == 1u) {
                d.op        = ProdPpcOp::WgpPush32;
                d.kind      = PredecodedOpKind::Store;
                d.ra        = a;
                d.gpr_reads = (uint32_t{1u} << a);
            }
            return d;
        default:
            return d;
    }
}

void VjProdPpcJitBlockPipeline::allocate_win64_registers(ProdJitCompiledBlock& blk) {
    // Win64 available GPRs (excluding RSP=4, RCX=1, RDX=2): volatile {0,8,9,10,11}, non-volatile {3,5,6,7,12,13,14,15}
    constexpr uint8_t kGprPool[] = {0u, 8u, 9u, 10u, 11u, 3u, 5u, 6u, 7u, 12u, 13u, 14u, 15u};
    constexpr uint8_t kXmmPool[] = {0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u};

    auto build_intervals = [&](bool is_xmm) {
        std::vector<ProdJitRegBinding> intervals{};
        for (uint8_t r = 0u; r < 32u; ++r) {
            const uint32_t mask = (uint32_t{1u} << r);
            bool seen = false;
            uint32_t first_i = 0u;
            uint32_t last_i  = 0u;
            for (uint32_t idx = 0u; idx < static_cast<uint32_t>(blk.ssa_ops.size()); ++idx) {
                const auto& d = blk.ssa_ops[idx].decoded;
                const uint32_t rw = is_xmm ? (d.fpr_reads | d.fpr_writes) : (d.gpr_reads | d.gpr_writes);
                if ((rw & mask) != 0u) {
                    if (!seen) {
                        first_i = idx;
                        seen = true;
                    }
                    last_i = idx;
                }
            }
            if (seen) {
                ProdJitRegBinding b{};
                b.is_xmm    = is_xmm;
                b.ppc_reg   = r;
                b.start_idx = first_i;
                b.end_idx   = last_i;
                intervals.push_back(b);
            }
        }
        std::sort(intervals.begin(), intervals.end(), [](const ProdJitRegBinding& x, const ProdJitRegBinding& y) {
            return (x.start_idx != y.start_idx) ? (x.start_idx < y.start_idx) : (x.ppc_reg < y.ppc_reg);
        });
        return intervals;
    };

    int32_t next_spill = 32; // Win64 shadow space
    auto linear_scan = [&](std::vector<ProdJitRegBinding>& ivs, const uint8_t* pool, std::size_t pool_len, bool is_xmm) {
        std::vector<std::pair<uint32_t, uint8_t>> active{}; // (end_idx, host_reg)
        std::vector<bool> in_use(16u, false);
        for (auto& iv : ivs) {
            for (auto it = active.begin(); it != active.end();) {
                if (it->first < iv.start_idx) {
                    in_use[it->second] = false;
                    it = active.erase(it);
                } else {
                    ++it;
                }
            }
            bool assigned = false;
            for (std::size_t p = 0u; p < pool_len; ++p) {
                const uint8_t hr = pool[p];
                if (!in_use[hr]) {
                    in_use[hr]  = true;
                    iv.host_reg = hr;
                    active.emplace_back(iv.end_idx, hr);
                    assigned = true;
                    if (is_xmm) {
                        if (hr <= 5u) blk.used_volatile_xmm |= static_cast<uint16_t>(1u << hr);
                        else          blk.used_nonvol_xmm   |= static_cast<uint16_t>(1u << hr);
                    } else {
                        if (hr == 0u || (hr >= 8u && hr <= 11u)) blk.used_volatile_gpr |= static_cast<uint16_t>(1u << hr);
                        else                                     blk.used_nonvol_gpr   |= static_cast<uint16_t>(1u << hr);
                    }
                    break;
                }
            }
            if (!assigned) {
                iv.is_spilled   = true;
                iv.spill_offset = next_spill;
                next_spill += is_xmm ? 16 : 8;
                if (is_xmm) ++blk.xmm_spills;
                else        ++blk.gpr_spills;
            }
            blk.reg_bindings.push_back(iv);
        }
    };

    auto gpr_ivs = build_intervals(false);
    auto xmm_ivs = build_intervals(true);
    linear_scan(gpr_ivs, kGprPool, sizeof(kGprPool), false);
    linear_scan(xmm_ivs, kXmmPool, sizeof(kXmmPool), true);

    // 16-byte aligned Win64 stack frame
    blk.stack_frame_bytes = static_cast<uint32_t>((next_spill + 15) & ~15);
}

ProdJitCompiledBlock VjProdPpcJitBlockPipeline::compile_block(
    uint32_t start_pc,
    const std::unordered_map<uint32_t, uint32_t>& code_mem,
    uint32_t max_insns
) const {
    ProdJitCompiledBlock blk{};
    blk.start_pc = start_pc;
    uint32_t pc  = start_pc;
    uint32_t ssa_ver = 0u;
    uint32_t defined_gprs = 0u;
    uint32_t defined_fprs = 0u;
    uint8_t  defined_crs  = 0u;

    for (uint32_t count = 0u; count < max_insns; ++count) {
        const auto it = code_mem.find(pc);
        if (it == code_mem.end()) {
            break;
        }
        const ProdPpcDecodedOp d = decode_word(pc, it->second);
        if (d.op == ProdPpcOp::Unknown) {
            break;
        }

        blk.live_in_gpr_mask |= (d.gpr_reads & ~defined_gprs);
        blk.live_in_fpr_mask |= (d.fpr_reads & ~defined_fprs);
        blk.live_in_cr_mask  |= static_cast<uint8_t>(d.cr_reads & static_cast<uint8_t>(~defined_crs));

        defined_gprs |= d.gpr_writes;
        defined_fprs |= d.fpr_writes;
        defined_crs  |= d.cr_writes;

        ProdJitSsaOp ssa{};
        ssa.decoded = d;
        if (d.gpr_writes != 0u || d.fpr_writes != 0u || d.cr_writes != 0u) {
            ssa.ssa_def_version = ++ssa_ver;
        }
        blk.ssa_ops.push_back(ssa);
        pc += 4u;
        if (d.terminates) {
            break;
        }
    }

    blk.end_pc          = pc;
    blk.max_ssa_version = ssa_ver;

    // Backward intra-block dead-CR0 pruning pass:
    // If an op writes CR0 via Rc=1 and a subsequent op in the same basic block overwrites CR0
    // before any op reads CR0, mark the earlier CR0 write as pruned.
    bool cr0_overwritten_before_read = false;
    for (std::size_t idx = blk.ssa_ops.size(); idx > 0u; --idx) {
        auto& ssa = blk.ssa_ops[idx - 1u];
        const auto& d = ssa.decoded;
        if ((d.cr_writes & 0x01u) != 0u && d.record_cr0 && cr0_overwritten_before_read) {
            ssa.pruned_dead_cr0 = true;
            ++blk.dead_cr0_pruned;
        } else if ((d.cr_writes & 0x01u) != 0u) {
            cr0_overwritten_before_read = true;
        }
        if ((d.cr_reads & 0x01u) != 0u) {
            cr0_overwritten_before_read = false;
        }
    }

    allocate_win64_registers(blk);
    return blk;
}

void VjProdPpcJitBlockPipeline::update_cr0(ProdPpcState& st, uint32_t value) noexcept {
    const int32_t sv = static_cast<int32_t>(value);
    uint32_t field = 0u;
    if (sv < 0)      field |= 0x8u;
    else if (sv > 0) field |= 0x4u;
    else             field |= 0x2u;
    if ((st.xer & kProdPpcXerSo) != 0u) {
        field |= 0x1u;
    }
    st.cr = (st.cr & 0x0FFFFFFFu) | (field << 28u);
}

void VjProdPpcJitBlockPipeline::update_cr_field_signed(
    ProdPpcState& st,
    uint8_t crfd,
    int32_t lhs,
    int32_t rhs
) noexcept {
    uint32_t field = 0u;
    if (lhs < rhs)      field |= 0x8u;
    else if (lhs > rhs) field |= 0x4u;
    else                field |= 0x2u;
    if ((st.xer & kProdPpcXerSo) != 0u) {
        field |= 0x1u;
    }
    const unsigned shift = static_cast<unsigned>((7u - (crfd & 7u)) * 4u);
    st.cr = (st.cr & ~(0xFu << shift)) | (field << shift);
}

void VjProdPpcJitBlockPipeline::update_fpscr_fprf(ProdPpcState& st, double v) noexcept {
    const uint32_t code = static_cast<uint32_t>(classify_fprf_code(v));
    st.fpscr = (st.fpscr & ~kFprfMask) | ((code & 0x1Fu) << 12u);
}

void VjProdPpcJitBlockPipeline::push_wgp_be32(ProdPpcState& st, uint32_t val) {
    st.wgp_pending.push_back(static_cast<uint8_t>((val >> 24u) & 0xFFu));
    st.wgp_pending.push_back(static_cast<uint8_t>((val >> 16u) & 0xFFu));
    st.wgp_pending.push_back(static_cast<uint8_t>((val >> 8u) & 0xFFu));
    st.wgp_pending.push_back(static_cast<uint8_t>(val & 0xFFu));
    while (st.wgp_pending.size() >= kPsSemWgpBurstBytes) {
        PsSemWgpBurstRecord rec{};
        rec.burst_index = static_cast<uint64_t>(st.wgp_bursts.size());
        rec.wpar_addr   = 0x0C008000u;
        for (std::size_t i = 0u; i < kPsSemWgpBurstBytes; ++i) {
            rec.bytes[i] = st.wgp_pending[i];
        }
        st.wgp_pending.erase(
            st.wgp_pending.begin(),
            st.wgp_pending.begin() + static_cast<std::ptrdiff_t>(kPsSemWgpBurstBytes)
        );
        st.wgp_bursts.push_back(rec);
    }
}

bool VjProdPpcJitBlockPipeline::execute_decoded_op(
    ProdPpcState& st,
    const ProdPpcDecodedOp& d,
    bool skip_cr0
) noexcept {
    const uint32_t next_pc = st.pc + 4u;
    switch (d.op) {
        case ProdPpcOp::Nop:
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Addi: {
            const uint32_t base = (d.ra == 0u) ? 0u : st.gpr[d.ra];
            st.gpr[d.rd] = base + static_cast<uint32_t>(d.imm);
            st.pc = next_pc;
            return true;
        }
        case ProdPpcOp::Ori:
            st.gpr[d.rd] = st.gpr[d.ra] | static_cast<uint32_t>(d.imm);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Add:
            st.gpr[d.rd] = st.gpr[d.ra] + st.gpr[d.rb];
            if (d.record_cr0 && !skip_cr0) update_cr0(st, st.gpr[d.rd]);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Addc: {
            const uint64_t sum = static_cast<uint64_t>(st.gpr[d.ra]) + static_cast<uint64_t>(st.gpr[d.rb]);
            st.gpr[d.rd] = static_cast<uint32_t>(sum & 0xFFFFFFFFull);
            if ((sum >> 32u) != 0ull) st.xer |= kProdPpcXerCa;
            else                      st.xer &= ~kProdPpcXerCa;
            if (d.record_cr0 && !skip_cr0) update_cr0(st, st.gpr[d.rd]);
            st.pc = next_pc;
            return true;
        }
        case ProdPpcOp::Adde: {
            const uint64_t ca  = ((st.xer & kProdPpcXerCa) != 0u) ? 1ull : 0ull;
            const uint64_t sum = static_cast<uint64_t>(st.gpr[d.ra]) + static_cast<uint64_t>(st.gpr[d.rb]) + ca;
            st.gpr[d.rd] = static_cast<uint32_t>(sum & 0xFFFFFFFFull);
            if ((sum >> 32u) != 0ull) st.xer |= kProdPpcXerCa;
            else                      st.xer &= ~kProdPpcXerCa;
            if (d.record_cr0 && !skip_cr0) update_cr0(st, st.gpr[d.rd]);
            st.pc = next_pc;
            return true;
        }
        case ProdPpcOp::Subf:
            st.gpr[d.rd] = st.gpr[d.rb] - st.gpr[d.ra];
            if (d.record_cr0 && !skip_cr0) update_cr0(st, st.gpr[d.rd]);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Mullw:
            st.gpr[d.rd] = static_cast<uint32_t>(
                static_cast<int32_t>(st.gpr[d.ra]) * static_cast<int32_t>(st.gpr[d.rb])
            );
            if (d.record_cr0 && !skip_cr0) update_cr0(st, st.gpr[d.rd]);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Cmpwi:
            update_cr_field_signed(st, d.crfd, static_cast<int32_t>(st.gpr[d.ra]), d.imm);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::MtsprCtr:
            st.ctr = st.gpr[d.rd];
            st.pc  = next_pc;
            return true;
        case ProdPpcOp::Bc: {
            bool ctr_ok = true;
            if ((d.bo & 0x04u) == 0u) {
                --st.ctr;
                const bool want_zero = (d.bo & 0x02u) != 0u;
                ctr_ok = want_zero ? (st.ctr == 0u) : (st.ctr != 0u);
            }
            bool cond_ok = true;
            if ((d.bo & 0x10u) == 0u) {
                const bool cr_bit = ((st.cr >> (31u - (d.bi & 31u))) & 1u) != 0u;
                const bool want_set = (d.bo & 0x08u) != 0u;
                cond_ok = (cr_bit == want_set);
            }
            if (d.link_lr) st.lr = next_pc;
            st.pc = (ctr_ok && cond_ok) ? (st.pc + static_cast<uint32_t>(d.imm)) : next_pc;
            return true;
        }
        case ProdPpcOp::B:
            if (d.link_lr) st.lr = next_pc;
            st.pc = st.pc + static_cast<uint32_t>(d.imm);
            return true;
        case ProdPpcOp::Fadd:
            st.fpr[d.rd] = st.fpr[d.ra] + st.fpr[d.rb];
            update_fpscr_fprf(st, st.fpr[d.rd]);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Fsub:
            st.fpr[d.rd] = st.fpr[d.ra] - st.fpr[d.rb];
            update_fpscr_fprf(st, st.fpr[d.rd]);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Fmul:
            st.fpr[d.rd] = st.fpr[d.ra] * st.fpr[d.rc_reg];
            update_fpscr_fprf(st, st.fpr[d.rd]);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Fmadd:
            st.fpr[d.rd] = std::fma(st.fpr[d.ra], st.fpr[d.rc_reg], st.fpr[d.rb]);
            update_fpscr_fprf(st, st.fpr[d.rd]);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::PsAdd:
            st.ps[d.rd].ps0 = st.ps[d.ra].ps0 + st.ps[d.rb].ps0;
            st.ps[d.rd].ps1 = st.ps[d.ra].ps1 + st.ps[d.rb].ps1;
            st.pc = next_pc;
            return true;
        case ProdPpcOp::PsMadds0: {
            const float s0 = st.ps[d.rc_reg].ps0;
            st.ps[d.rd].ps0 = std::fma(st.ps[d.ra].ps0, s0, st.ps[d.rb].ps0);
            st.ps[d.rd].ps1 = std::fma(st.ps[d.ra].ps1, s0, st.ps[d.rb].ps1);
            st.pc = next_pc;
            return true;
        }
        case ProdPpcOp::PsSum0:
            st.ps[d.rd].ps0 = st.ps[d.ra].ps0 + st.ps[d.rb].ps1;
            st.ps[d.rd].ps1 = st.ps[d.rc_reg].ps1;
            st.pc = next_pc;
            return true;
        case ProdPpcOp::PsMerge00:
            st.ps[d.rd].ps0 = st.ps[d.ra].ps0;
            st.ps[d.rd].ps1 = st.ps[d.rb].ps0;
            st.pc = next_pc;
            return true;
        case ProdPpcOp::WgpPush32:
            push_wgp_be32(st, st.gpr[d.ra]);
            st.pc = next_pc;
            return true;
        case ProdPpcOp::Unknown:
            return false;
    }
    return false;
}

bool VjProdPpcJitBlockPipeline::step_interpreter(ProdPpcState& state, uint32_t word) noexcept {
    const ProdPpcDecodedOp d = decode_word(state.pc, word);
    return execute_decoded_op(state, d, false);
}

ProdLockstepDiff VjProdPpcJitBlockPipeline::compare_states(
    const ProdPpcState& a,
    const ProdPpcState& b
) {
    ProdLockstepDiff diff{};
    if (a.pc != b.pc) {
        diff.exact_match = false;
        diff.first_mismatch = "PC mismatch";
        return diff;
    }
    if (a.lr != b.lr || a.ctr != b.ctr || a.cr != b.cr || a.xer != b.xer || a.fpscr != b.fpscr) {
        diff.exact_match = false;
        diff.first_mismatch = "SPR/CR/XER/FPSCR mismatch";
        return diff;
    }
    for (std::size_t i = 0u; i < 32u; ++i) {
        if (a.gpr[i] != b.gpr[i]) {
            diff.exact_match = false;
            diff.first_mismatch = "GPR mismatch at r" + std::to_string(i);
            return diff;
        }
        if (std::bit_cast<uint64_t>(a.fpr[i]) != std::bit_cast<uint64_t>(b.fpr[i])) {
            diff.exact_match = false;
            diff.first_mismatch = "FPR bit mismatch at f" + std::to_string(i);
            return diff;
        }
        if (std::bit_cast<uint32_t>(a.ps[i].ps0) != std::bit_cast<uint32_t>(b.ps[i].ps0) ||
            std::bit_cast<uint32_t>(a.ps[i].ps1) != std::bit_cast<uint32_t>(b.ps[i].ps1)) {
            diff.exact_match = false;
            diff.first_mismatch = "Paired-Single bit mismatch at ps" + std::to_string(i);
            return diff;
        }
    }
    if (a.wgp_pending != b.wgp_pending || a.wgp_bursts.size() != b.wgp_bursts.size()) {
        diff.exact_match = false;
        diff.first_mismatch = "WGP state/burst count mismatch";
        return diff;
    }
    for (std::size_t i = 0u; i < a.wgp_bursts.size(); ++i) {
        if (a.wgp_bursts[i].bytes != b.wgp_bursts[i].bytes) {
            diff.exact_match = false;
            diff.first_mismatch = "WGP burst payload mismatch at burst " + std::to_string(i);
            return diff;
        }
    }
    return diff;
}

ProdLockstepReport VjProdPpcJitBlockPipeline::run_lockstep(
    uint32_t entry_pc,
    const std::vector<uint32_t>& program_words,
    const ProdPpcState& initial_state,
    uint32_t max_steps
) {
    ProdLockstepReport rep{};
    std::unordered_map<uint32_t, uint32_t> code_mem{};
    for (std::size_t i = 0u; i < program_words.size(); ++i) {
        code_mem[entry_pc + static_cast<uint32_t>(i * 4u)] = program_words[i];
    }

    ProdPpcState jit_st    = initial_state;
    ProdPpcState interp_st = initial_state;
    jit_st.pc              = entry_pc;
    interp_st.pc           = entry_pc;

    uint32_t steps = 0u;
    while (steps < max_steps) {
        const auto mem_it = code_mem.find(jit_st.pc);
        if (mem_it == code_mem.end()) {
            break;
        }

        auto cache_it = block_cache_.find(jit_st.pc);
        if (cache_it == block_cache_.end()) {
            ProdJitCompiledBlock compiled = compile_block(jit_st.pc, code_mem);
            if (compiled.ssa_ops.empty()) {
                break;
            }
            rep.total_dead_cr0_pruned += compiled.dead_cr0_pruned;
            auto [inserted_it, ok] = block_cache_.emplace(jit_st.pc, std::move(compiled));
            (void)ok;
            cache_it = inserted_it;
            ++rep.blocks_compiled;
        } else {
            ++rep.cache_hits;
        }

        const ProdJitCompiledBlock& blk = cache_it->second;
        for (const auto& ssa : blk.ssa_ops) {
            if (steps >= max_steps) {
                break;
            }
            if (!execute_decoded_op(jit_st, ssa.decoded, ssa.pruned_dead_cr0)) {
                rep.ok = false;
                return rep;
            }
            const auto i_it = code_mem.find(interp_st.pc);
            if (i_it == code_mem.end() || !step_interpreter(interp_st, i_it->second)) {
                rep.ok = false;
                return rep;
            }
            ++steps;
        }

        // Verify block-boundary bit-exact lockstep
        const ProdLockstepDiff block_diff = compare_states(jit_st, interp_st);
        if (!block_diff.exact_match) {
            rep.ok                 = false;
            rep.bit_exact_match    = false;
            rep.steps_executed     = steps;
            rep.jit_final_state    = jit_st;
            rep.interp_final_state = interp_st;
            rep.diff               = block_diff;
            return rep;
        }
    }

    rep.steps_executed     = steps;
    rep.wgp_bursts_emitted = static_cast<uint32_t>(jit_st.wgp_bursts.size());
    rep.jit_final_state    = jit_st;
    rep.interp_final_state = interp_st;
    rep.diff               = compare_states(jit_st, interp_st);
    rep.bit_exact_match    = rep.diff.exact_match;
    rep.ok                 = rep.bit_exact_match && steps > 0u;
    return rep;
}

} // namespace vj::runtime
