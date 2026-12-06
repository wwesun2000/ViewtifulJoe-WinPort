#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Gekko PowerPC Integer ALU, CR/XER Carry
// & Branch Prediction Interpreter
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

#include "runtime/vj_ppc_runtime.hpp"

namespace vj::runtime {

constexpr uint32_t kPpcXerSoBit = 0x80000000u;
constexpr uint32_t kPpcXerOvBit = 0x40000000u;
constexpr uint32_t kPpcXerCaBit = 0x20000000u;

enum class AluBranchExecStatus : uint8_t {
    Executed = 0u,
    UnsupportedInstruction
};

struct AluBranchPrediction {
    bool is_branch = false;
    bool is_conditional = false;
    bool is_indirect = false;
    bool static_predicted_taken = false;
    bool dynamic_predicted_taken = false;
    bool actual_taken = false;
    bool static_correct = true;
    bool dynamic_correct = true;
};

struct AluBranchExecResult {
    AluBranchExecStatus status = AluBranchExecStatus::UnsupportedInstruction;
    uint32_t pc_before = 0u;
    uint32_t pc_after = 0u;
    uint32_t raw_word = 0u;
    bool wrote_cr = false;
    bool wrote_xer = false;
    bool overflow_occurred = false;
    AluBranchPrediction branch{};
};

struct AluBranchPredictorStats {
    uint64_t total_executed = 0u;
    uint64_t total_branches = 0u;
    uint64_t conditional_branches = 0u;
    uint64_t branches_taken = 0u;
    uint64_t static_correct = 0u;
    uint64_t static_mispredicts = 0u;
    uint64_t dynamic_correct = 0u;
    uint64_t dynamic_mispredicts = 0u;
};

class VjPpcAluBranchInterp {
public:
    static constexpr size_t kBhtSize = 256u;

    VjPpcAluBranchInterp() noexcept;

    void reset_predictor() noexcept;

    [[nodiscard]] AluBranchExecResult execute(PPCContext& ctx, uint32_t word) noexcept;

    [[nodiscard]] const AluBranchPredictorStats& stats() const noexcept { return stats_; }

    // PowerPC bit-field mask generator (big-endian bit numbering: 0 = MSB, 31 = LSB).
    [[nodiscard]] static constexpr uint32_t make_ppc_mask(uint32_t mb, uint32_t me) noexcept {
        const uint32_t b = mb & 31u;
        const uint32_t e = me & 31u;
        const uint32_t begin = 0xFFFFFFFFu >> b;
        const uint32_t end = 0xFFFFFFFFu << (31u - e);
        return (b <= e) ? (begin & end) : (begin | end);
    }

    // PowerPC 32-bit static branch prediction hint (MPC750 / Gekko rules).
    [[nodiscard]] static bool predict_static_branch(
        uint32_t bo,
        int32_t displacement,
        bool is_indirect
    ) noexcept;

    // XER OV/SO helper (sets OV to `overflow`; latches SO if `overflow` is true).
    static void set_xer_ov(PPCContext& ctx, bool overflow) noexcept;

    [[nodiscard]] static bool get_xer_ov(const PPCContext& ctx) noexcept {
        return (ctx.xer & kPpcXerOvBit) != 0u;
    }

private:
    bool execute_branch_b(PPCContext& ctx, uint32_t word, AluBranchExecResult& out) noexcept;
    bool execute_branch_bc(PPCContext& ctx, uint32_t word, AluBranchExecResult& out) noexcept;
    bool execute_op19(PPCContext& ctx, uint32_t word, AluBranchExecResult& out) noexcept;
    bool execute_op31(PPCContext& ctx, uint32_t word, AluBranchExecResult& out) noexcept;

    void record_branch_outcome(
        uint32_t pc,
        bool is_conditional,
        bool is_indirect,
        bool static_pred,
        bool actual_taken,
        AluBranchExecResult& out
    ) noexcept;

    std::array<uint8_t, kBhtSize> bht_{};
    AluBranchPredictorStats stats_{};
};

} // namespace vj::runtime
