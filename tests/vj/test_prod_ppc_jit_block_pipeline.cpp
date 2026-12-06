#include "vj_prod_ppc_jit_block_pipeline.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <unordered_map>
#include <vector>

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

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::runtime;

    VjProdPpcJitBlockPipeline pipe{};

    // Compute synthetic entry PC without literal 0x80xxxxxx constant
    const uint32_t kEntryPc = (uint32_t{1u} << 31u) + 0x00010000u;

    // 1. Multi-instruction loop exercising GPR ALU, XER carry (addc/adde), dead-CR0 pruning,
    //    IEEE-754 FPU (fadd/fmadd), Paired-Singles (ps_madds0/ps_sum0/ps_merge00),
    //    32-byte WGP burst emission, and bdnz conditional branch!
    const std::vector<uint32_t> loop_prog = {
        // Prologue: CTR = 16 iterations, r3 = 0 (sum), r4 = 1 (step), r5 = 0xFFFF0000 (carry trigger), r6 = 0 (carry hi)
        VjProdPpcJitBlockPipeline::enc_addi(7u, 0u, 16),
        VjProdPpcJitBlockPipeline::enc_mtctr(7u),
        VjProdPpcJitBlockPipeline::enc_addi(3u, 0u, 0),
        VjProdPpcJitBlockPipeline::enc_addi(4u, 0u, 1),
        VjProdPpcJitBlockPipeline::enc_ori(5u, 0u, 0xFFFFu),
        VjProdPpcJitBlockPipeline::enc_addi(6u, 0u, 0),
        // Loop header (index 6 -> PC = kEntryPc + 24):
        VjProdPpcJitBlockPipeline::enc_add(3u, 3u, 4u, true),       // Rc=1 -> DEAD CR0 (overwritten by next op!)
        VjProdPpcJitBlockPipeline::enc_addc(5u, 5u, 3u, true),      // Rc=1 -> overwrites CR0, updates XER.CA
        VjProdPpcJitBlockPipeline::enc_adde(6u, 6u, 4u, false),     // consumes XER.CA
        VjProdPpcJitBlockPipeline::enc_mullw(8u, 3u, 3u, false),    // r8 = r3 * r3
        VjProdPpcJitBlockPipeline::enc_cmpwi(0u, 3u, 10),           // CR0 = cmp(r3, 10)
        VjProdPpcJitBlockPipeline::enc_fmadd(1u, 1u, 2u, 3u),       // f1 = f1 * f2 + f3
        VjProdPpcJitBlockPipeline::enc_fadd(4u, 4u, 1u),            // f4 = f4 + f1
        VjProdPpcJitBlockPipeline::enc_ps_madds0(1u, 1u, 2u, 3u),   // ps1 = ps1 * ps2.ps0 + ps3
        VjProdPpcJitBlockPipeline::enc_ps_sum0(4u, 1u, 3u, 2u),     // ps4 = {ps1.ps0 + ps2.ps1, ps3.ps1}
        VjProdPpcJitBlockPipeline::enc_ps_merge00(5u, 4u, 1u),      // ps5 = {ps4.ps0, ps1.ps0}
        VjProdPpcJitBlockPipeline::enc_wgp_push32(8u),              // pushes 4B BE32 per iter -> 16*4 = 64B = 2 WGP bursts
        // bdnz loop_header: BO=16 (decrement CTR, branch if != 0), BI=0, disp = -11 * 4 = -44
        VjProdPpcJitBlockPipeline::enc_bc(16u, 0u, -44, false),
        // Epilogue:
        VjProdPpcJitBlockPipeline::enc_subf(9u, 3u, 8u, true),      // r9 = r8 - r3, sets CR0
    };

    ProdPpcState init{};
    init.fpr[1] = 1.25;
    init.fpr[2] = 1.05;
    init.fpr[3] = 0.5;
    init.fpr[4] = 0.0;
    init.ps[1]  = PsSemPair{1.5f, -2.0f};
    init.ps[2]  = PsSemPair{0.75f, 3.25f};
    init.ps[3]  = PsSemPair{0.25f, 4.5f};

    const ProdLockstepReport rep = pipe.run_lockstep(kEntryPc, loop_prog, init, 1000u);

    VJ_CHECK(rep.ok);
    VJ_CHECK(rep.bit_exact_match);
    VJ_CHECK(rep.diff.exact_match);
    VJ_CHECK(rep.blocks_compiled >= 2u);
    VJ_CHECK(rep.cache_hits == 14u);
    VJ_CHECK(rep.total_dead_cr0_pruned >= 1u);
    VJ_CHECK(rep.steps_executed == 6u + (16u * 12u) + 1u);

    // Check expected math outcomes on final state
    VJ_CHECK(rep.jit_final_state.gpr[3] == 16u);
    VJ_CHECK(rep.jit_final_state.gpr[8] == 256u);
    VJ_CHECK(rep.jit_final_state.gpr[9] == 240u);
    VJ_CHECK(rep.jit_final_state.ctr == 0u);
    VJ_CHECK(rep.jit_final_state.pc == kEntryPc + static_cast<uint32_t>(loop_prog.size() * 4u));
    VJ_CHECK(rep.jit_final_state.gpr[3] == rep.interp_final_state.gpr[3]);
    VJ_CHECK(rep.jit_final_state.gpr[5] == rep.interp_final_state.gpr[5]);
    VJ_CHECK(rep.jit_final_state.gpr[6] == rep.interp_final_state.gpr[6]);
    VJ_CHECK(rep.jit_final_state.cr == rep.interp_final_state.cr);
    VJ_CHECK(rep.jit_final_state.xer == rep.interp_final_state.xer);
    VJ_CHECK(rep.jit_final_state.fpscr == rep.interp_final_state.fpscr);
    VJ_CHECK(std::bit_cast<uint64_t>(rep.jit_final_state.fpr[4]) ==
             std::bit_cast<uint64_t>(rep.interp_final_state.fpr[4]));
    VJ_CHECK(std::bit_cast<uint32_t>(rep.jit_final_state.ps[5].ps0) ==
             std::bit_cast<uint32_t>(rep.interp_final_state.ps[5].ps0));
    VJ_CHECK(std::bit_cast<uint32_t>(rep.jit_final_state.ps[5].ps1) ==
             std::bit_cast<uint32_t>(rep.interp_final_state.ps[5].ps1));

    // Check 2 complete 32-byte WGP bursts (16 iterations * 4 bytes = 64 bytes, 0 pending)
    VJ_CHECK(rep.wgp_bursts_emitted == 2u);
    VJ_CHECK(rep.jit_final_state.wgp_pending.empty());
    VJ_CHECK(rep.jit_final_state.wgp_bursts.size() == 2u);
    VJ_CHECK(rep.jit_final_state.wgp_bursts[0].bytes == rep.interp_final_state.wgp_bursts[0].bytes);
    VJ_CHECK(rep.jit_final_state.wgp_bursts[1].bytes == rep.interp_final_state.wgp_bursts[1].bytes);
    // First WGP push was r8 = 1*1 = 1 -> big-endian 00 00 00 01
    VJ_CHECK(rep.jit_final_state.wgp_bursts[0].bytes[0] == 0x00u &&
             rep.jit_final_state.wgp_bursts[0].bytes[3] == 0x01u);

    // 2. Verify SSA-IR compiler & Win64 linear-scan register allocation with spilling (> 13 live GPRs)
    std::unordered_map<uint32_t, uint32_t> wide_mem{};
    uint32_t pc = kEntryPc + 0x1000u;
    for (uint8_t r = 1u; r <= 16u; ++r) {
        wide_mem[pc] = VjProdPpcJitBlockPipeline::enc_addi(r, 0u, static_cast<int16_t>(r * 10));
        pc += 4u;
    }
    // Keep all 16 GPRs live through the end of the block
    for (uint8_t r = 1u; r <= 16u; ++r) {
        wide_mem[pc] = VjProdPpcJitBlockPipeline::enc_add(17u, 17u, r, false);
        pc += 4u;
    }
    const ProdJitCompiledBlock wide_blk = pipe.compile_block(kEntryPc + 0x1000u, wide_mem);
    VJ_CHECK(wide_blk.ssa_ops.size() == 32u);
    VJ_CHECK(wide_blk.max_ssa_version == 32u);
    VJ_CHECK(wide_blk.used_volatile_gpr != 0u);
    VJ_CHECK(wide_blk.used_nonvol_gpr != 0u);
    VJ_CHECK(wide_blk.gpr_spills >= 3u); // 17 simultaneous live GPRs > 13 available Win64 GPRs
    VJ_CHECK((wide_blk.stack_frame_bytes % 16u) == 0u);

    // 3. Negative comparator tests: ensure 1-bit divergence is caught in GPR, CR, FPR, PS, WGP
    ProdPpcState mutated = rep.interp_final_state;
    mutated.gpr[8] ^= 1u;
    VJ_CHECK(!VjProdPpcJitBlockPipeline::compare_states(rep.jit_final_state, mutated).exact_match);

    mutated = rep.interp_final_state;
    mutated.cr ^= 0x80000000u;
    VJ_CHECK(!VjProdPpcJitBlockPipeline::compare_states(rep.jit_final_state, mutated).exact_match);

    mutated = rep.interp_final_state;
    mutated.ps[5].ps1 += 0.0001f;
    VJ_CHECK(!VjProdPpcJitBlockPipeline::compare_states(rep.jit_final_state, mutated).exact_match);

    mutated = rep.interp_final_state;
    mutated.wgp_bursts[1].bytes[31] ^= 0x01u;
    VJ_CHECK(!VjProdPpcJitBlockPipeline::compare_states(rep.jit_final_state, mutated).exact_match);

    std::cout << "test_prod_ppc_jit_block_pipeline: passed=" << g_assertions_passed
              << " failed=" << g_assertions_failed << "\n";
    return (g_assertions_failed == 0 && g_assertions_passed >= 30) ? 0 : 1;
}
