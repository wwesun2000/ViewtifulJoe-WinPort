#include "runtime/vj_ppc_ir_ssa_builder.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <unordered_map>

namespace vj::runtime {

namespace {

[[nodiscard]] constexpr int32_t sign_ext_26(uint32_t v) noexcept {
    const uint32_t m = v & 0x03FFFFFFu;
    return (m & 0x02000000u) ? static_cast<int32_t>(m | 0xFC000000u) : static_cast<int32_t>(m);
}

[[nodiscard]] constexpr int32_t sign_ext_16(uint32_t v) noexcept {
    return static_cast<int32_t>(static_cast<int16_t>(v & 0xFFFFu));
}

[[nodiscard]] constexpr uint32_t bit_u32(uint32_t idx) noexcept {
    return uint32_t{1u} << (idx & 31u);
}

[[nodiscard]] constexpr uint8_t bit_u8(uint32_t idx) noexcept {
    return static_cast<uint8_t>(uint32_t{1u} << (idx & 7u));
}

} // namespace

const IrSsaBasicBlock* IrSsaFunction::find_block_by_pc(uint32_t pc) const noexcept {
    for (const auto& blk : blocks) {
        if (blk.start_pc == pc) {
            return &blk;
        }
    }
    return nullptr;
}

PredecodedInsn VjPpcIrSsaBuilder::decode_synthetic_word(uint32_t pc, uint32_t word) noexcept {
    PredecodedInsn out{};
    out.pc = pc;
    out.raw_word = word;
    const uint32_t op = (word >> 26) & 0x3Fu;
    const uint32_t rd = (word >> 21) & 0x1Fu;
    const uint32_t ra = (word >> 16) & 0x1Fu;
    const uint32_t rb = (word >> 11) & 0x1Fu;
    const bool rc = (word & 1u) != 0u;
    out.primary_op = static_cast<uint8_t>(op);

    switch (op) {
        case 14u: // addi
        case 15u: // addis
            out.kind = PredecodedOpKind::Integer;
            out.gpr_write_mask = bit_u32(rd);
            if (ra != 0u) {
                out.gpr_read_mask = bit_u32(ra);
            }
            break;
        case 12u: // addic
        case 13u: // addic.
            out.kind = PredecodedOpKind::Integer;
            out.gpr_read_mask = bit_u32(ra);
            out.gpr_write_mask = bit_u32(rd);
            if (op == 13u) {
                out.cr_write_mask = bit_u8(0u);
            }
            break;
        case 10u: // cmpli
        case 11u: // cmpi
            out.kind = PredecodedOpKind::Integer;
            out.gpr_read_mask = bit_u32(ra);
            out.cr_write_mask = bit_u8((word >> 23) & 7u);
            break;
        case 16u: { // bc
            out.kind = PredecodedOpKind::BranchConditional;
            out.terminates_block = true;
            const uint32_t bo = rd;
            const uint32_t bi = ra;
            if ((bo & 0x10u) == 0u) {
                out.cr_read_mask = bit_u8((bi >> 2) & 7u);
            }
            if ((bo & 0x04u) == 0u) {
                out.reads_ctr = true;
                out.writes_ctr = true;
            }
            if ((word & 1u) != 0u) {
                out.writes_lr = true;
            }
            const int32_t bd = sign_ext_16(word & 0xFFFCu);
            const bool aa = ((word >> 1) & 1u) != 0u;
            out.branch_target = aa ? static_cast<uint32_t>(bd)
                                   : static_cast<uint32_t>(pc + static_cast<uint32_t>(bd));
            break;
        }
        case 18u: { // b / bl
            out.kind = PredecodedOpKind::BranchDirect;
            out.terminates_block = true;
            if ((word & 1u) != 0u) {
                out.writes_lr = true;
            }
            const int32_t li = sign_ext_26(word & 0x03FFFFFCu);
            const bool aa = ((word >> 1) & 1u) != 0u;
            out.branch_target = aa ? static_cast<uint32_t>(li)
                                   : static_cast<uint32_t>(pc + static_cast<uint32_t>(li));
            break;
        }
        case 19u: {
            const uint32_t xo = (word >> 1) & 0x3FFu;
            out.extended_op = static_cast<uint16_t>(xo);
            if (xo == 16u || xo == 528u) {
                out.kind = PredecodedOpKind::BranchIndirect;
                out.terminates_block = true;
                const uint32_t bo = rd;
                const uint32_t bi = ra;
                if ((bo & 0x10u) == 0u) {
                    out.cr_read_mask = bit_u8((bi >> 2) & 7u);
                }
                if (xo == 16u) {
                    out.reads_lr = true;
                } else {
                    out.reads_ctr = true;
                }
                if ((word & 1u) != 0u) {
                    out.writes_lr = true;
                }
            }
            break;
        }
        case 20u: // rlwimi
        case 21u: // rlwinm
        case 24u: // ori
        case 28u: // andi.
            out.kind = PredecodedOpKind::Integer;
            out.gpr_read_mask = bit_u32(rd); // rS is encoded in bits 21..25
            if (op == 20u) {
                out.gpr_read_mask |= bit_u32(ra);
            }
            out.gpr_write_mask = bit_u32(ra);
            if (op == 28u || ((op == 20u || op == 21u) && rc)) {
                out.cr_write_mask = bit_u8(0u);
            }
            break;
        case 31u: {
            const uint32_t xo10 = (word >> 1) & 0x3FFu;
            const uint32_t xo9 = (word >> 1) & 0x1FFu;
            out.extended_op = static_cast<uint16_t>(xo10);
            out.kind = PredecodedOpKind::Integer;
            if (xo10 == 0u || xo10 == 32u) { // cmp / cmpl
                out.gpr_read_mask = bit_u32(ra) | bit_u32(rb);
                out.cr_write_mask = bit_u8((word >> 23) & 7u);
            } else if (xo10 == 444u || xo10 == 28u || xo10 == 316u) { // or / and / xor
                out.gpr_read_mask = bit_u32(rd) | bit_u32(rb);
                out.gpr_write_mask = bit_u32(ra);
                if (rc) {
                    out.cr_write_mask = bit_u8(0u);
                }
            } else if (xo9 == 266u || xo9 == 40u || xo9 == 235u) { // add / subf / mullw
                out.gpr_read_mask = bit_u32(ra) | bit_u32(rb);
                out.gpr_write_mask = bit_u32(rd);
                if (rc) {
                    out.cr_write_mask = bit_u8(0u);
                }
            }
            break;
        }
        default:
            out.kind = PredecodedOpKind::Unknown;
            break;
    }
    return out;
}

IrSsaFunction VjPpcIrSsaBuilder::build_from_words(
    uint32_t base_pc,
    const std::vector<uint32_t>& words
) const {
    std::vector<PredecodedInsn> pre;
    pre.reserve(words.size());
    for (size_t i = 0; i < words.size(); ++i) {
        const uint32_t pc = base_pc + static_cast<uint32_t>(i * 4u);
        pre.push_back(decode_synthetic_word(pc, words[i]));
    }
    return build_from_predecoded(pre);
}

IrSsaFunction VjPpcIrSsaBuilder::build_from_predecoded(const std::vector<PredecodedInsn>& insns) const {
    IrSsaFunction fn{};
    if (insns.empty()) {
        return fn;
    }

    fn.entry_pc = insns.front().pc;
    fn.stats.total_insns = insns.size();

    std::unordered_map<uint32_t, size_t> pc_to_index;
    pc_to_index.reserve(insns.size());
    for (size_t i = 0; i < insns.size(); ++i) {
        pc_to_index[insns[i].pc] = i;
    }

    // 1. Identify basic-block leader indices.
    std::set<size_t> leaders;
    leaders.insert(0u);
    for (size_t i = 0; i < insns.size(); ++i) {
        const auto& insn = insns[i];
        if (insn.terminates_block) {
            if (i + 1u < insns.size()) {
                leaders.insert(i + 1u);
            }
            if (insn.branch_target.has_value()) {
                const auto it = pc_to_index.find(*insn.branch_target);
                if (it != pc_to_index.end()) {
                    leaders.insert(it->second);
                }
            }
        }
    }

    std::vector<size_t> leader_list(leaders.begin(), leaders.end());
    std::unordered_map<uint32_t, uint32_t> pc_to_block;

    // 2. Partition instructions into IrSsaBasicBlocks.
    for (size_t b = 0; b < leader_list.size(); ++b) {
        const size_t start_idx = leader_list[b];
        const size_t end_idx = (b + 1u < leader_list.size()) ? leader_list[b + 1u] : insns.size();
        IrSsaBasicBlock blk{};
        blk.block_id = static_cast<uint32_t>(b);
        blk.start_pc = insns[start_idx].pc;
        blk.end_pc = insns[end_idx - 1u].pc + 4u;
        pc_to_block[blk.start_pc] = blk.block_id;

        uint32_t seen_def_gpr = 0u;
        uint8_t seen_def_cr = 0u;

        for (size_t i = start_idx; i < end_idx; ++i) {
            const auto& pi = insns[i];
            blk.use_gpr_mask |= (pi.gpr_read_mask & ~seen_def_gpr);
            blk.def_gpr_mask |= pi.gpr_write_mask;
            seen_def_gpr |= pi.gpr_write_mask;

            blk.use_cr_mask = static_cast<uint8_t>(blk.use_cr_mask | (pi.cr_read_mask & static_cast<uint8_t>(~seen_def_cr)));
            blk.def_cr_mask = static_cast<uint8_t>(blk.def_cr_mask | pi.cr_write_mask);
            seen_def_cr = static_cast<uint8_t>(seen_def_cr | pi.cr_write_mask);

            IrSsaOp op{};
            op.pc = pi.pc;
            op.raw_word = pi.raw_word;
            op.kind = pi.kind;
            op.writes_cr0_originally = (pi.cr_write_mask & 1u) != 0u;
            op.is_terminator = pi.terminates_block;
            op.branch_target = pi.branch_target;

            for (uint32_t r = 0u; r < 32u; ++r) {
                if ((pi.gpr_read_mask & bit_u32(r)) != 0u) {
                    op.uses.push_back(IrSsaValue{IrSsaRegKind::Gpr, static_cast<uint8_t>(r), 0u});
                }
            }
            for (uint32_t c = 0u; c < 8u; ++c) {
                if ((pi.cr_read_mask & bit_u8(c)) != 0u) {
                    op.uses.push_back(IrSsaValue{IrSsaRegKind::CrField, static_cast<uint8_t>(c), 0u});
                }
            }
            for (uint32_t r = 0u; r < 32u; ++r) {
                if ((pi.gpr_write_mask & bit_u32(r)) != 0u) {
                    op.defs.push_back(IrSsaValue{IrSsaRegKind::Gpr, static_cast<uint8_t>(r), 0u});
                }
            }
            for (uint32_t c = 0u; c < 8u; ++c) {
                if ((pi.cr_write_mask & bit_u8(c)) != 0u) {
                    op.defs.push_back(IrSsaValue{IrSsaRegKind::CrField, static_cast<uint8_t>(c), 0u});
                }
            }
            blk.ops.push_back(std::move(op));
        }
        fn.blocks.push_back(std::move(blk));
    }

    // 3. Connect CFG edges.
    auto add_edge = [&](uint32_t from_id, uint32_t to_id, IrSsaEdgeKind ekind) {
        auto& src = fn.blocks[from_id];
        auto& dst = fn.blocks[to_id];
        if (std::find(src.successors.begin(), src.successors.end(), to_id) == src.successors.end()) {
            src.successors.push_back(to_id);
        }
        if (std::find(dst.predecessors.begin(), dst.predecessors.end(), from_id) == dst.predecessors.end()) {
            dst.predecessors.push_back(from_id);
        }
        fn.edges.push_back(IrSsaEdge{from_id, to_id, ekind});
    };

    for (size_t b = 0; b < fn.blocks.size(); ++b) {
        const auto& last_op = fn.blocks[b].ops.back();
        const uint32_t from_id = fn.blocks[b].block_id;
        const bool has_next = (b + 1u < fn.blocks.size());

        if (!last_op.is_terminator) {
            if (has_next) {
                add_edge(from_id, static_cast<uint32_t>(b + 1u), IrSsaEdgeKind::Fallthrough);
            }
        } else if (last_op.kind == PredecodedOpKind::BranchDirect) {
            if (last_op.branch_target.has_value()) {
                const auto it = pc_to_block.find(*last_op.branch_target);
                if (it != pc_to_block.end()) {
                    add_edge(from_id, it->second, IrSsaEdgeKind::DirectJump);
                }
            }
        } else if (last_op.kind == PredecodedOpKind::BranchConditional) {
            if (last_op.branch_target.has_value()) {
                const auto it = pc_to_block.find(*last_op.branch_target);
                if (it != pc_to_block.end()) {
                    add_edge(from_id, it->second, IrSsaEdgeKind::BranchTaken);
                }
            }
            if (has_next) {
                add_edge(from_id, static_cast<uint32_t>(b + 1u), IrSsaEdgeKind::Fallthrough);
            }
        }
        // BranchIndirect (blr/bctr) terminates without an internal CFG successor.
    }

    compute_liveness(fn);
    prune_dead_cr0(fn);
    assign_ssa_versions(fn);

    fn.stats.total_blocks = fn.blocks.size();
    fn.stats.total_edges = fn.edges.size();
    return fn;
}

void VjPpcIrSsaBuilder::compute_liveness(IrSsaFunction& fn) noexcept {
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t i = fn.blocks.size(); i > 0u; --i) {
            auto& blk = fn.blocks[i - 1u];
            uint32_t out_gpr = 0u;
            uint8_t out_cr = 0u;
            for (const uint32_t succ_id : blk.successors) {
                out_gpr |= fn.blocks[succ_id].live_in_gpr_mask;
                out_cr = static_cast<uint8_t>(out_cr | fn.blocks[succ_id].live_in_cr_mask);
            }
            const uint32_t in_gpr = blk.use_gpr_mask | (out_gpr & ~blk.def_gpr_mask);
            const uint8_t in_cr = static_cast<uint8_t>(blk.use_cr_mask | (out_cr & static_cast<uint8_t>(~blk.def_cr_mask)));
            if (out_gpr != blk.live_out_gpr_mask || in_gpr != blk.live_in_gpr_mask ||
                out_cr != blk.live_out_cr_mask || in_cr != blk.live_in_cr_mask) {
                blk.live_out_gpr_mask = out_gpr;
                blk.live_in_gpr_mask = in_gpr;
                blk.live_out_cr_mask = out_cr;
                blk.live_in_cr_mask = in_cr;
                changed = true;
            }
        }
    }
}

void VjPpcIrSsaBuilder::prune_dead_cr0(IrSsaFunction& fn) noexcept {
    for (auto& blk : fn.blocks) {
        bool cr0_live = (blk.live_out_cr_mask & 1u) != 0u;
        for (size_t i = blk.ops.size(); i > 0u; --i) {
            auto& op = blk.ops[i - 1u];
            if (op.writes_cr0_originally) {
                if (!cr0_live) {
                    op.pruned_dead_cr0 = true;
                    op.defs.erase(
                        std::remove_if(
                            op.defs.begin(),
                            op.defs.end(),
                            [](const IrSsaValue& v) {
                                return v.kind == IrSsaRegKind::CrField && v.reg_index == 0u;
                            }
                        ),
                        op.defs.end()
                    );
                    fn.stats.dead_cr0_pruned += 1u;
                } else {
                    cr0_live = false;
                }
            }
            for (const auto& u : op.uses) {
                if (u.kind == IrSsaRegKind::CrField && u.reg_index == 0u) {
                    cr0_live = true;
                }
            }
        }
    }
}

void VjPpcIrSsaBuilder::assign_ssa_versions(IrSsaFunction& fn) {
    struct BlockExitVersions {
        std::array<uint32_t, 32u> gpr{};
        std::array<uint32_t, 8u> cr{};
    };

    std::vector<BlockExitVersions> exit_ver(fn.blocks.size());
    std::array<uint32_t, 32u> next_gpr_ver{};
    std::array<uint32_t, 8u> next_cr_ver{};
    next_gpr_ver.fill(1u);
    next_cr_ver.fill(1u);
    uint32_t max_ver = 0u;

    for (size_t b = 0; b < fn.blocks.size(); ++b) {
        auto& blk = fn.blocks[b];
        BlockExitVersions cur{};

        if (blk.predecessors.size() == 1u) {
            const uint32_t p = blk.predecessors[0];
            if (p < b) {
                cur = exit_ver[p];
            }
        } else if (blk.predecessors.size() >= 2u) {
            // Merge block: synthesize Phi nodes for live-in registers with differing predecessor versions.
            for (uint32_t r = 0u; r < 32u; ++r) {
                if ((blk.live_in_gpr_mask & bit_u32(r)) == 0u) {
                    continue;
                }
                uint32_t first_v = exit_ver[blk.predecessors[0]].gpr[r];
                bool differs = false;
                for (size_t pi = 1u; pi < blk.predecessors.size(); ++pi) {
                    if (exit_ver[blk.predecessors[pi]].gpr[r] != first_v) {
                        differs = true;
                        break;
                    }
                }
                if (differs) {
                    const uint32_t ver = next_gpr_ver[r]++;
                    if (ver > max_ver) max_ver = ver;
                    IrSsaPhiNode phi{};
                    phi.result = IrSsaValue{IrSsaRegKind::Gpr, static_cast<uint8_t>(r), ver};
                    for (const uint32_t p : blk.predecessors) {
                        phi.inputs.push_back(IrSsaPhiInput{
                            p,
                            IrSsaValue{IrSsaRegKind::Gpr, static_cast<uint8_t>(r), exit_ver[p].gpr[r]}
                        });
                    }
                    blk.phis.push_back(std::move(phi));
                    fn.stats.total_phis += 1u;
                    cur.gpr[r] = ver;
                } else {
                    cur.gpr[r] = first_v;
                }
            }
            for (uint32_t c = 0u; c < 8u; ++c) {
                if ((blk.live_in_cr_mask & bit_u8(c)) == 0u) {
                    continue;
                }
                uint32_t first_v = exit_ver[blk.predecessors[0]].cr[c];
                bool differs = false;
                for (size_t pi = 1u; pi < blk.predecessors.size(); ++pi) {
                    if (exit_ver[blk.predecessors[pi]].cr[c] != first_v) {
                        differs = true;
                        break;
                    }
                }
                if (differs) {
                    const uint32_t ver = next_cr_ver[c]++;
                    if (ver > max_ver) max_ver = ver;
                    IrSsaPhiNode phi{};
                    phi.result = IrSsaValue{IrSsaRegKind::CrField, static_cast<uint8_t>(c), ver};
                    for (const uint32_t p : blk.predecessors) {
                        phi.inputs.push_back(IrSsaPhiInput{
                            p,
                            IrSsaValue{IrSsaRegKind::CrField, static_cast<uint8_t>(c), exit_ver[p].cr[c]}
                        });
                    }
                    blk.phis.push_back(std::move(phi));
                    fn.stats.total_phis += 1u;
                    cur.cr[c] = ver;
                } else {
                    cur.cr[c] = first_v;
                }
            }
        }

        for (auto& op : blk.ops) {
            for (auto& u : op.uses) {
                if (u.kind == IrSsaRegKind::Gpr) {
                    u.version = cur.gpr[u.reg_index];
                } else {
                    u.version = cur.cr[u.reg_index];
                }
            }
            for (auto& d : op.defs) {
                if (d.kind == IrSsaRegKind::Gpr) {
                    const uint32_t ver = next_gpr_ver[d.reg_index]++;
                    if (ver > max_ver) max_ver = ver;
                    d.version = ver;
                    cur.gpr[d.reg_index] = ver;
                } else {
                    const uint32_t ver = next_cr_ver[d.reg_index]++;
                    if (ver > max_ver) max_ver = ver;
                    d.version = ver;
                    cur.cr[d.reg_index] = ver;
                }
            }
        }

        exit_ver[b] = cur;
    }

    fn.stats.max_ssa_version = max_ver;
}

} // namespace vj::runtime
