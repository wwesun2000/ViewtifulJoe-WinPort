#include "runtime/vj_ppc_ir_ssa_builder.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

constexpr uint32_t enc_addi(uint32_t rd, uint32_t ra, int16_t imm) noexcept {
    return (14u << 26) | ((rd & 31u) << 21) | ((ra & 31u) << 16) | static_cast<uint16_t>(imm);
}

constexpr uint32_t enc_add(uint32_t rd, uint32_t ra, uint32_t rb, bool rc) noexcept {
    return (31u << 26) | ((rd & 31u) << 21) | ((ra & 31u) << 16) | ((rb & 31u) << 11) |
           (266u << 1) | (rc ? 1u : 0u);
}

constexpr uint32_t enc_cmpi(uint32_t crfd, uint32_t ra, int16_t imm) noexcept {
    return (11u << 26) | ((crfd & 7u) << 23) | ((ra & 31u) << 16) | static_cast<uint16_t>(imm);
}

constexpr uint32_t enc_bc(uint32_t bo, uint32_t bi, int16_t bd) noexcept {
    return (16u << 26) | ((bo & 31u) << 21) | ((bi & 31u) << 16) | (static_cast<uint16_t>(bd) & 0xFFFCu);
}

constexpr uint32_t enc_b(int32_t disp) noexcept {
    return (18u << 26) | (static_cast<uint32_t>(disp) & 0x03FFFFFCu);
}

constexpr uint32_t enc_blr() noexcept {
    return (19u << 26) | (20u << 21) | (16u << 1);
}

void test_diamond_cfg_phi_and_ssa_renaming() {
    using namespace vj::runtime;
    // Diamond CFG at 0x00001000:
    // B0 (0x1000): cmpi cr0, r3, 0; beq +12 (to B2 @ 0x1010)
    // B1 (0x1008): addi r4, r3, 10; b +8 (to B3 @ 0x1014)
    // B2 (0x1010): addi r4, r3, 20
    // B3 (0x1014): add r5, r4, r3; blr
    const std::vector<uint32_t> words = {
        enc_cmpi(0u, 3u, 0),    // 0x1000
        enc_bc(12u, 2u, 12),    // 0x1004 -> target 0x1010
        enc_addi(4u, 3u, 10),   // 0x1008
        enc_b(8),               // 0x100C -> target 0x1014
        enc_addi(4u, 3u, 20),   // 0x1010
        enc_add(5u, 4u, 3u, false), // 0x1014
        enc_blr()               // 0x1018
    };

    VjPpcIrSsaBuilder builder;
    const IrSsaFunction fn = builder.build_from_words(0x00001000u, words);

    CHECK(fn.entry_pc == 0x00001000u);
    CHECK(fn.stats.total_insns == 7u);
    CHECK(fn.blocks.size() == 4u);
    CHECK(fn.edges.size() == 4u);

    const auto* b0 = fn.find_block_by_pc(0x00001000u);
    const auto* b1 = fn.find_block_by_pc(0x00001008u);
    const auto* b2 = fn.find_block_by_pc(0x00001010u);
    const auto* b3 = fn.find_block_by_pc(0x00001014u);
    CHECK(b0 != nullptr && b1 != nullptr && b2 != nullptr && b3 != nullptr);

    // Verify diamond edges
    CHECK(b0->successors.size() == 2u);
    CHECK(b1->successors.size() == 1u && b1->successors[0] == b3->block_id);
    CHECK(b2->successors.size() == 1u && b2->successors[0] == b3->block_id);
    CHECK(b3->predecessors.size() == 2u);
    CHECK(b3->successors.empty());

    // Liveness: r3 is live-in to B0..B3; r4 is live-in to B3 only
    CHECK((b0->live_in_gpr_mask & (1u << 3u)) != 0u);
    CHECK((b3->live_in_gpr_mask & (1u << 4u)) != 0u);
    CHECK((b0->live_in_gpr_mask & (1u << 4u)) == 0u);

    // Phi node synthesized for r4 at merge block B3
    CHECK(b3->phis.size() == 1u);
    CHECK(b3->phis[0].result.kind == IrSsaRegKind::Gpr);
    CHECK(b3->phis[0].result.reg_index == 4u);
    CHECK(b3->phis[0].result.version == 3u);
    CHECK(b3->phis[0].inputs.size() == 2u);
    CHECK(b3->phis[0].inputs[0].value.version != b3->phis[0].inputs[1].value.version);

    // Consumer add r5, r4, r3 in B3 uses the Phi version of r4
    const auto& add_op = b3->ops[0];
    CHECK(add_op.uses.size() == 2u);
    bool found_r4_phi_use = false;
    for (const auto& u : add_op.uses) {
        if (u.kind == IrSsaRegKind::Gpr && u.reg_index == 4u && u.version == 3u) {
            found_r4_phi_use = true;
        }
    }
    CHECK(found_r4_phi_use);
    CHECK(add_op.defs.size() == 1u && add_op.defs[0].reg_index == 5u && add_op.defs[0].version == 1u);
}

void test_dead_cr0_pruning_and_live_cr0_retention() {
    using namespace vj::runtime;
    // Block 0 (0x2000):
    // 0: add. r6, r3, r4   -> writes CR0, overwritten immediately by #1 (DEAD CR0!)
    // 1: add. r7, r6, r4   -> writes CR0, consumed by #2 beq (LIVE CR0!)
    // 2: bc 12, 2, +8      -> reads CR0.EQ, branches to B2 (0x2010)
    // Block 1 (0x200C):
    // 3: add. r8, r7, r3   -> writes CR0, never read before blr (DEAD CR0!)
    // Block 2 (0x2010):
    // 4: blr
    const std::vector<uint32_t> words = {
        enc_add(6u, 3u, 4u, true),  // 0x2000 (dead CR0)
        enc_add(7u, 6u, 4u, true),  // 0x2004 (live CR0)
        enc_bc(12u, 2u, 8),         // 0x2008 -> 0x2010
        enc_add(8u, 7u, 3u, true),  // 0x200C (dead CR0)
        enc_blr()                   // 0x2010
    };

    VjPpcIrSsaBuilder builder;
    const IrSsaFunction fn = builder.build_from_words(0x00002000u, words);

    CHECK(fn.blocks.size() == 3u);
    CHECK(fn.stats.dead_cr0_pruned == 2u);

    const auto* b0 = fn.find_block_by_pc(0x00002000u);
    const auto* b1 = fn.find_block_by_pc(0x0000200Cu);
    CHECK(b0 != nullptr && b1 != nullptr);

    // Instruction 0 had its dead CR0 write pruned
    CHECK(b0->ops[0].writes_cr0_originally);
    CHECK(b0->ops[0].pruned_dead_cr0);
    CHECK(b0->ops[0].defs.size() == 1u); // only GPR r6 remains

    // Instruction 1 retained its live CR0 write
    CHECK(b0->ops[1].writes_cr0_originally);
    CHECK(!b0->ops[1].pruned_dead_cr0);
    CHECK(b0->ops[1].defs.size() == 2u); // GPR r7 + CR0

    // Branch consumes the exact SSA version of CR0 defined by Instruction 1
    CHECK(b0->ops[2].uses.size() == 1u);
    CHECK(b0->ops[2].uses[0].kind == IrSsaRegKind::CrField);
    CHECK(b0->ops[2].uses[0].reg_index == 0u);
    CHECK(b0->ops[2].uses[0].version == 1u);

    // Instruction 3 in B1 had its dead CR0 write pruned
    CHECK(b1->ops[0].pruned_dead_cr0);
    CHECK(b1->ops[0].defs.size() == 1u);
}

void test_empty_input() {
    using namespace vj::runtime;
    VjPpcIrSsaBuilder builder;
    const IrSsaFunction fn = builder.build_from_words(0x00003000u, {});
    CHECK(fn.blocks.empty());
    CHECK(fn.edges.empty());
    CHECK(fn.stats.total_insns == 0u);
}

} // namespace

int main() {
    test_diamond_cfg_phi_and_ssa_renaming();
    test_dead_cr0_pruning_and_live_cr0_retention();
    test_empty_input();

    std::cout << "VjPpcIrSsaBuilder tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
