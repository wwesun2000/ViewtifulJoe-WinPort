#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room PPC Basic-Block CFG & SSA Def-Use IR Builder
// Standalone C++20; uses distinct IrSsa* identifiers to coexist cleanly with
// vj_ppc_disasm.hpp and vj_ppc_block_cache.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "runtime/vj_ppc_block_cache.hpp"
#include "runtime/vj_ppc_disasm.hpp"

namespace vj::runtime {

enum class IrSsaRegKind : uint8_t {
    Gpr = 0u,
    CrField
};

struct IrSsaValue {
    IrSsaRegKind kind = IrSsaRegKind::Gpr;
    uint8_t reg_index = 0u;
    uint32_t version = 0u;

    [[nodiscard]] bool operator==(const IrSsaValue& other) const noexcept {
        return kind == other.kind && reg_index == other.reg_index && version == other.version;
    }
};

struct IrSsaPhiInput {
    uint32_t pred_block_id = 0u;
    IrSsaValue value{};
};

struct IrSsaPhiNode {
    IrSsaValue result{};
    std::vector<IrSsaPhiInput> inputs;
};

struct IrSsaOp {
    uint32_t pc = 0u;
    uint32_t raw_word = 0u;
    PredecodedOpKind kind = PredecodedOpKind::Unknown;
    bool writes_cr0_originally = false;
    bool pruned_dead_cr0 = false;
    bool is_terminator = false;
    std::optional<uint32_t> branch_target;
    std::vector<IrSsaValue> uses;
    std::vector<IrSsaValue> defs;
};

enum class IrSsaEdgeKind : uint8_t {
    Fallthrough = 0u,
    BranchTaken,
    DirectJump,
    IndirectExit
};

struct IrSsaEdge {
    uint32_t from_block_id = 0u;
    uint32_t to_block_id = 0u;
    IrSsaEdgeKind kind = IrSsaEdgeKind::Fallthrough;
};

struct IrSsaBasicBlock {
    uint32_t block_id = 0u;
    uint32_t start_pc = 0u;
    uint32_t end_pc = 0u;
    std::vector<uint32_t> predecessors;
    std::vector<uint32_t> successors;
    std::vector<IrSsaPhiNode> phis;
    std::vector<IrSsaOp> ops;

    uint32_t use_gpr_mask = 0u;
    uint32_t def_gpr_mask = 0u;
    uint32_t live_in_gpr_mask = 0u;
    uint32_t live_out_gpr_mask = 0u;

    uint8_t use_cr_mask = 0u;
    uint8_t def_cr_mask = 0u;
    uint8_t live_in_cr_mask = 0u;
    uint8_t live_out_cr_mask = 0u;
};

struct IrSsaBuildStats {
    size_t total_insns = 0u;
    size_t total_blocks = 0u;
    size_t total_edges = 0u;
    size_t total_phis = 0u;
    size_t dead_cr0_pruned = 0u;
    uint32_t max_ssa_version = 0u;
};

struct IrSsaFunction {
    uint32_t entry_pc = 0u;
    std::vector<IrSsaBasicBlock> blocks;
    std::vector<IrSsaEdge> edges;
    IrSsaBuildStats stats{};

    [[nodiscard]] const IrSsaBasicBlock* find_block_by_pc(uint32_t pc) const noexcept;
};

class VjPpcIrSsaBuilder {
public:
    // Clean-room pre-decoder for synthetic instruction words (standalone, no runtime link deps).
    [[nodiscard]] static PredecodedInsn decode_synthetic_word(uint32_t pc, uint32_t word) noexcept;

    // Builds CFG, iterative GPR/CR liveness, SSA def-use chains with Phi nodes, and dead-CR0 pruning.
    [[nodiscard]] IrSsaFunction build_from_predecoded(const std::vector<PredecodedInsn>& insns) const;

    // Convenience entry point building directly from a contiguous synthetic word sequence.
    [[nodiscard]] IrSsaFunction build_from_words(uint32_t base_pc, const std::vector<uint32_t>& words) const;

private:
    static void compute_liveness(IrSsaFunction& fn) noexcept;
    static void prune_dead_cr0(IrSsaFunction& fn) noexcept;
    static void assign_ssa_versions(IrSsaFunction& fn);
};

} // namespace vj::runtime
