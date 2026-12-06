#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production Host Wiring:
// Gekko PowerPC SSA-IR -> Win64 x64 Emit Planner & Reference Interpreter
// Bit-Exact Lockstep Verification Pipeline (GPR/CR/XER/FPR/PS/WGP)
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "vj_ppc_block_cache.hpp"
#include "vj_ppc_ps_semantics.hpp"

namespace vj::runtime {

inline constexpr uint32_t kProdPpcXerSo = (uint32_t{1u} << 31u);
inline constexpr uint32_t kProdPpcXerOv = (uint32_t{1u} << 30u);
inline constexpr uint32_t kProdPpcXerCa = (uint32_t{1u} << 29u);

// Supported synthetic Gekko instruction opcodes in the SSA-IR / Lockstep pipeline.
enum class ProdPpcOp : uint8_t {
    Nop = 0u,
    Addi,       // rD = (rA==0 ? 0 : rA) + simm
    Add,        // rD = rA + rB (optional Rc)
    Addc,       // rD = rA + rB; XER.CA = carry (optional Rc)
    Adde,       // rD = rA + rB + XER.CA; XER.CA = carry (optional Rc)
    Subf,       // rD = rB - rA (optional Rc)
    Mullw,      // rD = rA * rB (optional Rc)
    Ori,        // rA = rS | uimm
    Cmpwi,      // CR[crfd] = compare_signed(rA, simm)
    Bc,         // conditional branch (BO, BI, BD, LK)
    B,          // unconditional branch (LI, LK)
    MtsprCtr,   // CTR = rS
    Fadd,       // fD = fA + fB (double IEEE-754, updates FPSCR FPRF)
    Fsub,       // fD = fA - fB
    Fmul,       // fD = fA * fC
    Fmadd,      // fD = fA * fC + fB
    PsAdd,      // psD = psA + psB (paired-singles float32x2)
    PsMadds0,   // psD = psA * psC.ps0 + psB
    PsSum0,     // psD = {psA.ps0 + psB.ps1, psC.ps1}
    PsMerge00,  // psD = {psA.ps0, psB.ps0}
    WgpPush32,  // custom synthetic WGP write: pushes rS (BE32) to 32-byte Write-Gather Pipe
    Unknown
};

struct ProdPpcDecodedOp {
    uint32_t         pc          = 0u;
    uint32_t         raw_word    = 0u;
    ProdPpcOp        op          = ProdPpcOp::Unknown;
    PredecodedOpKind kind        = PredecodedOpKind::Unknown;
    uint8_t          rd          = 0u;
    uint8_t          ra          = 0u;
    uint8_t          rb          = 0u;
    uint8_t          rc_reg      = 0u; // fC for fmadd/ps_madds0/ps_sum0
    uint8_t          crfd        = 0u;
    uint8_t          bo          = 0u;
    uint8_t          bi          = 0u;
    int32_t          imm         = 0;
    bool             record_cr0  = false;
    bool             link_lr     = false;
    bool             terminates  = false;
    uint32_t         gpr_reads   = 0u;
    uint32_t         gpr_writes  = 0u;
    uint32_t         fpr_reads   = 0u;
    uint32_t         fpr_writes  = 0u;
    uint8_t          cr_reads    = 0u;
    uint8_t          cr_writes   = 0u;
    std::optional<uint32_t> branch_target{};
};

struct ProdJitSsaOp {
    ProdPpcDecodedOp decoded{};
    uint32_t         ssa_def_version = 0u;
    bool             pruned_dead_cr0 = false;
};

struct ProdJitRegBinding {
    bool     is_xmm       = false;
    uint8_t  ppc_reg      = 0u;
    uint32_t start_idx    = 0u;
    uint32_t end_idx      = 0u;
    bool     is_spilled   = false;
    uint8_t  host_reg     = 0xFFu;
    int32_t  spill_offset = -1;
};

struct ProdJitCompiledBlock {
    uint32_t                       start_pc            = 0u;
    uint32_t                       end_pc              = 0u;
    uint32_t                       live_in_gpr_mask    = 0u;
    uint32_t                       live_in_fpr_mask    = 0u;
    uint8_t                        live_in_cr_mask     = 0u;
    std::size_t                    dead_cr0_pruned     = 0u;
    uint32_t                       max_ssa_version     = 0u;
    uint16_t                       used_volatile_gpr   = 0u;
    uint16_t                       used_nonvol_gpr     = 0u;
    uint16_t                       used_volatile_xmm   = 0u;
    uint16_t                       used_nonvol_xmm     = 0u;
    uint32_t                       gpr_spills          = 0u;
    uint32_t                       xmm_spills          = 0u;
    uint32_t                       stack_frame_bytes   = 0u;
    std::vector<ProdJitSsaOp>      ssa_ops{};
    std::vector<ProdJitRegBinding> reg_bindings{};
};

struct ProdPpcState {
    uint32_t                             pc    = 0u;
    uint32_t                             lr    = 0u;
    uint32_t                             ctr   = 0u;
    uint32_t                             cr    = 0u;
    uint32_t                             xer   = 0u;
    uint32_t                             fpscr = 0u;
    std::array<uint32_t, 32>             gpr{};
    std::array<double, 32>               fpr{};
    std::array<PsSemPair, 32>            ps{};
    std::vector<uint8_t>                 wgp_pending{};
    std::vector<PsSemWgpBurstRecord>     wgp_bursts{};
};

struct ProdLockstepDiff {
    bool        exact_match = true;
    std::string first_mismatch{};
};

struct ProdLockstepReport {
    bool             ok                     = false;
    bool             bit_exact_match        = false;
    uint32_t         steps_executed         = 0u;
    uint32_t         blocks_compiled        = 0u;
    uint32_t         cache_hits             = 0u;
    std::size_t      total_dead_cr0_pruned  = 0u;
    uint32_t         wgp_bursts_emitted     = 0u;
    ProdPpcState     jit_final_state{};
    ProdPpcState     interp_final_state{};
    ProdLockstepDiff diff{};
};

class VjProdPpcJitBlockPipeline {
public:
    VjProdPpcJitBlockPipeline() = default;

    void reset();

    // ---- Synthetic Gekko PowerPC 32-bit Instruction Encoders (for tests & clean-room blocks) ----
    [[nodiscard]] static uint32_t enc_addi(uint8_t rd, uint8_t ra, int16_t simm) noexcept;
    [[nodiscard]] static uint32_t enc_ori(uint8_t ra, uint8_t rs, uint16_t uimm) noexcept;
    [[nodiscard]] static uint32_t enc_add(uint8_t rd, uint8_t ra, uint8_t rb, bool rc = false) noexcept;
    [[nodiscard]] static uint32_t enc_addc(uint8_t rd, uint8_t ra, uint8_t rb, bool rc = false) noexcept;
    [[nodiscard]] static uint32_t enc_adde(uint8_t rd, uint8_t ra, uint8_t rb, bool rc = false) noexcept;
    [[nodiscard]] static uint32_t enc_subf(uint8_t rd, uint8_t ra, uint8_t rb, bool rc = false) noexcept;
    [[nodiscard]] static uint32_t enc_mullw(uint8_t rd, uint8_t ra, uint8_t rb, bool rc = false) noexcept;
    [[nodiscard]] static uint32_t enc_cmpwi(uint8_t crfd, uint8_t ra, int16_t simm) noexcept;
    [[nodiscard]] static uint32_t enc_bc(uint8_t bo, uint8_t bi, int16_t byte_disp, bool lk = false) noexcept;
    [[nodiscard]] static uint32_t enc_b(int32_t byte_disp, bool lk = false) noexcept;
    [[nodiscard]] static uint32_t enc_mtctr(uint8_t rs) noexcept;
    [[nodiscard]] static uint32_t enc_fadd(uint8_t fd, uint8_t fa, uint8_t fb) noexcept;
    [[nodiscard]] static uint32_t enc_fsub(uint8_t fd, uint8_t fa, uint8_t fb) noexcept;
    [[nodiscard]] static uint32_t enc_fmul(uint8_t fd, uint8_t fa, uint8_t fc) noexcept;
    [[nodiscard]] static uint32_t enc_fmadd(uint8_t fd, uint8_t fa, uint8_t fc, uint8_t fb) noexcept;
    [[nodiscard]] static uint32_t enc_ps_add(uint8_t fd, uint8_t fa, uint8_t fb) noexcept;
    [[nodiscard]] static uint32_t enc_ps_madds0(uint8_t fd, uint8_t fa, uint8_t fc, uint8_t fb) noexcept;
    [[nodiscard]] static uint32_t enc_ps_sum0(uint8_t fd, uint8_t fa, uint8_t fc, uint8_t fb) noexcept;
    [[nodiscard]] static uint32_t enc_ps_merge00(uint8_t fd, uint8_t fa, uint8_t fb) noexcept;
    [[nodiscard]] static uint32_t enc_wgp_push32(uint8_t rs) noexcept;

    // ---- Decoder, SSA-IR Compiler & Register Allocator ----
    [[nodiscard]] static ProdPpcDecodedOp decode_word(uint32_t pc, uint32_t word) noexcept;
    [[nodiscard]] ProdJitCompiledBlock compile_block(
        uint32_t start_pc,
        const std::unordered_map<uint32_t, uint32_t>& code_mem,
        uint32_t max_insns = 64u
    ) const;

    // ---- Reference Interpreter & Bit-Exact State Comparator ----
    [[nodiscard]] static bool step_interpreter(ProdPpcState& state, uint32_t word) noexcept;
    [[nodiscard]] static ProdLockstepDiff compare_states(
        const ProdPpcState& a,
        const ProdPpcState& b
    );

    // ---- Lockstep Execution Driver (Compiled SSA-IR Pipeline vs Reference Interpreter) ----
    [[nodiscard]] ProdLockstepReport run_lockstep(
        uint32_t entry_pc,
        const std::vector<uint32_t>& program_words,
        const ProdPpcState& initial_state,
        uint32_t max_steps = 4096u
    );

    [[nodiscard]] std::size_t compiled_cache_size() const noexcept { return block_cache_.size(); }

private:
    static void update_cr0(ProdPpcState& st, uint32_t value) noexcept;
    static void update_cr_field_signed(ProdPpcState& st, uint8_t crfd, int32_t lhs, int32_t rhs) noexcept;
    static void update_fpscr_fprf(ProdPpcState& st, double v) noexcept;
    static void push_wgp_be32(ProdPpcState& st, uint32_t val);
    static bool execute_decoded_op(ProdPpcState& st, const ProdPpcDecodedOp& d, bool skip_cr0) noexcept;
    static void allocate_win64_registers(ProdJitCompiledBlock& blk);

    std::unordered_map<uint32_t, ProdJitCompiledBlock> block_cache_{};
};

} // namespace vj::runtime
