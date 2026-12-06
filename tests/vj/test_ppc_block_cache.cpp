#include "vj_ppc_block_cache.hpp"

#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <vector>

using namespace vj::runtime;

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", name);
    }
}

constexpr uint32_t enc_addi(uint32_t rd, uint32_t ra, int16_t imm) noexcept {
    return (14u << 26u) | ((rd & 31u) << 21u) | ((ra & 31u) << 16u) | (static_cast<uint16_t>(imm));
}

constexpr uint32_t enc_add(uint32_t rd, uint32_t ra, uint32_t rb, bool rc = false) noexcept {
    return (31u << 26u) | ((rd & 31u) << 21u) | ((ra & 31u) << 16u) |
           ((rb & 31u) << 11u) | (266u << 1u) | (rc ? 1u : 0u);
}

constexpr uint32_t enc_lwz(uint32_t rd, uint32_t ra, int16_t disp) noexcept {
    return (32u << 26u) | ((rd & 31u) << 21u) | ((ra & 31u) << 16u) | (static_cast<uint16_t>(disp));
}

constexpr uint32_t enc_stw(uint32_t rs, uint32_t ra, int16_t disp) noexcept {
    return (36u << 26u) | ((rs & 31u) << 21u) | ((ra & 31u) << 16u) | (static_cast<uint16_t>(disp));
}

constexpr uint32_t enc_psq_l(uint32_t frd, uint32_t ra, uint32_t w, uint32_t qr, int16_t d12) noexcept {
    return (56u << 26u) | ((frd & 31u) << 21u) | ((ra & 31u) << 16u) |
           ((w & 1u) << 15u) | ((qr & 7u) << 12u) | (static_cast<uint32_t>(d12) & 0xFFFu);
}

constexpr uint32_t enc_ps_madd(uint32_t fd, uint32_t fa, uint32_t fb, uint32_t fc) noexcept {
    return (4u << 26u) | ((fd & 31u) << 21u) | ((fa & 31u) << 16u) |
           ((fb & 31u) << 11u) | ((fc & 31u) << 6u) | (29u << 1u);
}

constexpr uint32_t enc_spr(uint32_t xo, uint32_t r, uint32_t spr) noexcept {
    return (31u << 26u) | ((r & 31u) << 21u) | ((spr & 31u) << 16u) |
           (((spr >> 5u) & 31u) << 11u) | (xo << 1u);
}

constexpr uint32_t enc_bl(int32_t offset) noexcept {
    return (18u << 26u) | (static_cast<uint32_t>(offset) & 0x03FFFFFCu) | 1u;
}

constexpr uint32_t kInsnBlr = 0x4E800020u;
constexpr uint32_t kInsnNop = 0x60000000u;

} // namespace

int main() {
    std::unordered_map<uint32_t, uint32_t> mem;
    auto reader = [&mem](uint32_t addr, uint32_t& out) -> bool {
        auto it = mem.find(addr);
        if (it == mem.end()) return false;
        out = it->second;
        return true;
    };

    // 1. Basic block decode, branch termination & GPR/FPR/CR liveness masks
    {
        constexpr uint32_t kPc = 0x00001000u;
        mem[kPc + 0u]  = enc_addi(3u, 0u, 10);         // li r3, 10 (writes r3)
        mem[kPc + 4u]  = enc_add(5u, 3u, 4u, true);    // add. r5, r3, r4 (reads r3[def], r4[live-in]; writes r5, cr0)
        mem[kPc + 8u]  = enc_lwz(6u, 5u, 0x10);        // lwz r6, 0x10(r5)
        mem[kPc + 12u] = enc_psq_l(1u, 6u, 0u, 0u, 0); // psq_l f1, 0(r6) (writes f1)
        mem[kPc + 16u] = enc_ps_madd(3u, 1u, 2u, 4u);  // ps_madd f3, f1[def], f4[live-in], f2[live-in]
        mem[kPc + 20u] = enc_stw(6u, 1u, 0x20);        // stw r6, 0x20(r1) (reads r6, r1[live-in])
        mem[kPc + 24u] = kInsnBlr;                     // blr (reads lr, terminates)
        mem[kPc + 28u] = kInsnNop;                     // should NOT be included

        VjPpcBlockCache cache(16u, 64u);
        const DecodedBasicBlock* blk = cache.get_or_decode(kPc, reader);
        check(blk != nullptr, "block1_decoded");
        check(blk->insns.size() == 7u, "block1_stops_at_blr");
        check(blk->start_pc == kPc && blk->end_pc == kPc + 28u, "block1_bounds");
        check(blk->ended_by_branch && !blk->truncated_by_cap, "block1_ended_by_branch");
        check(blk->reads_memory && blk->writes_memory, "block1_mem_flags");
        check(blk->reads_lr && !blk->writes_lr, "block1_lr_flags");
        check((blk->cr_write_mask & 1u) != 0u, "block1_cr0_written");

        // Live-in GPRs: r4 (used before def), r1 (stack pointer in stw); r3/r5/r6 were defined before use
        check((blk->live_in_gpr_mask & (1u << 4u)) != 0u, "block1_r4_live_in");
        check((blk->live_in_gpr_mask & (1u << 1u)) != 0u, "block1_r1_live_in");
        check((blk->live_in_gpr_mask & (1u << 3u)) == 0u, "block1_r3_not_live_in");
        check((blk->live_in_gpr_mask & (1u << 5u)) == 0u, "block1_r5_not_live_in");

        // Live-in FPRs: f2 and f4 (f1 was loaded by psq_l first)
        check((blk->live_in_fpr_mask & (1u << 1u)) == 0u, "block1_f1_not_live_in");
        check((blk->live_in_fpr_mask & (1u << 2u)) != 0u, "block1_f2_live_in");
        check((blk->live_in_fpr_mask & (1u << 4u)) != 0u, "block1_f4_live_in");
        check((blk->fpr_write_mask & (1u << 3u)) != 0u, "block1_f3_written");

        // Fast-path cache hit
        const DecodedBasicBlock* hit = cache.get_or_decode(kPc, reader);
        check(hit == blk, "block1_cache_hit_same_ptr");
        const auto st = cache.stats();
        check(st.hits == 1u && st.misses == 1u && st.blocks_decoded == 1u, "block1_stats_1hit_1miss");
    }

    // 2. Max block length boundary split (cap = 4 insns)
    {
        constexpr uint32_t kPc = 0x00002000u;
        for (uint32_t i = 0u; i < 10u; ++i) {
            mem[kPc + i * 4u] = kInsnNop;
        }
        VjPpcBlockCache cache(8u, 4u);
        const DecodedBasicBlock* b0 = cache.get_or_decode(kPc, reader);
        check(b0 != nullptr && b0->insns.size() == 4u && b0->truncated_by_cap && !b0->ended_by_branch,
              "cap_split_first_block");
        const DecodedBasicBlock* b1 = cache.get_or_decode(b0->end_pc, reader);
        check(b1 != nullptr && b1->start_pc == kPc + 16u && b1->insns.size() == 4u,
              "cap_split_second_block");
    }

    // 3. Self-modifying code write invalidation (exact overlap & non-overlapping preservation)
    {
        constexpr uint32_t kA = 0x00003000u;
        constexpr uint32_t kB = 0x00003100u;
        mem[kA + 0u] = enc_spr(339u, 0u, 8u); // mflr r0
        mem[kA + 4u] = enc_bl(0x20);          // bl +0x20
        mem[kB + 0u] = kInsnNop;
        mem[kB + 4u] = kInsnBlr;

        VjPpcBlockCache cache(16u, 64u);
        const auto* blkA = cache.get_or_decode(kA, reader);
        const auto* blkB = cache.get_or_decode(kB, reader);
        check(blkA != nullptr && blkA->reads_lr && blkA->writes_lr, "spr_and_bl_lr_flags");
        check(blkB != nullptr && cache.size() == 2u, "two_blocks_cached");

        // Writing inside block A invalidates only A, leaving B hot
        const size_t inv1 = cache.invalidate_range(kA + 4u, 4u);
        check(inv1 == 1u && cache.size() == 1u, "invalidate_range_evicts_only_overlapping");
        check(cache.find_cached(kA) == nullptr, "blockA_evicted");
        check(cache.find_cached(kB) == blkB, "blockB_still_cached");

        // Mutate word in memory and verify fresh re-decode reflects new instruction
        mem[kA + 4u] = kInsnBlr;
        const auto* blkA2 = cache.get_or_decode(kA, reader);
        check(blkA2 != nullptr && blkA2->insns.back().raw_word == kInsnBlr && !blkA2->writes_lr,
              "redecoded_block_reflects_smc_write");
        check(blkA2->generation > blkB->generation, "generation_bumped_on_invalidation");
    }

    // 4. LRU eviction ordering & unaligned PC rejection
    {
        VjPpcBlockCache cache(2u, 64u);
        mem[0x4000u] = kInsnBlr;
        mem[0x4100u] = kInsnBlr;
        mem[0x4200u] = kInsnBlr;

        check(cache.get_or_decode(0x4002u, reader) == nullptr, "unaligned_pc_rejected");
        check(cache.get_or_decode(0x4000u, reader) != nullptr, "lru_insert_4000");
        check(cache.get_or_decode(0x4100u, reader) != nullptr, "lru_insert_4100");
        // Touch 0x4000 so 0x4100 becomes LRU victim
        check(cache.find_cached(0x4000u) != nullptr, "lru_touch_4000");
        check(cache.get_or_decode(0x4200u, reader) != nullptr, "lru_insert_4200_evicts_4100");
        check(cache.stats().evictions == 1u, "lru_eviction_count_1");
        check(cache.find_cached(0x4100u) == nullptr, "lru_4100_evicted");
        check(cache.find_cached(0x4000u) != nullptr, "lru_4000_retained");
        check(cache.find_cached(0x4200u) != nullptr, "lru_4200_retained");

        cache.invalidate_all();
        check(cache.size() == 0u, "invalidate_all_empties_cache");
    }

    std::printf("[test_ppc_block_cache] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
