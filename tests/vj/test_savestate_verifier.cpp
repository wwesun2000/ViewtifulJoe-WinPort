#include "vj_savestate_verifier.hpp"

#include <cstdint>
#include <iostream>
#include <string>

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

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::runtime;

    Memory mem{};
    PPCContext ctx{};
    ctx.r[3]    = 0x12345678u;
    ctx.r[12]   = 0xCAFEBABEu;
    ctx.f[0]    = 3.14159265;
    ctx.ps0[1]  = 1.5f;
    ctx.ps1[1]  = 2.5f;
    ctx.gqr[0]  = PPCContext::encode_gqr(0, 4u, 0, 4u);
    ctx.fpscr   = 0x00000004u;
    ctx.cr[0]   = 0x02u;
    ctx.pc      = kGcRamBase | 0x00004000u;

    // 1. Bit-exact determinism across repeated captures
    const SavestateCheckpoint cp1 = VjSavestateVerifier::capture_checkpoint(100ull, ctx, mem);
    const SavestateCheckpoint cp2 = VjSavestateVerifier::capture_checkpoint(100ull, ctx, mem);
    VJ_CHECK(cp1.combined_fnv1a == cp2.combined_fnv1a);
    VJ_CHECK(cp1.combined_crc32 == cp2.combined_crc32);
    VJ_CHECK(cp1.mem1_crc32 == cp2.mem1_crc32);
    VJ_CHECK(cp1.aram_crc32 == cp2.aram_crc32);
    VJ_CHECK(cp1.ppc_crc32 == cp2.ppc_crc32);

    const SavestateDesyncReport eq_rep = VjSavestateVerifier::compare_checkpoints(cp1, cp2);
    VJ_CHECK(eq_rep.identical);
    VJ_CHECK(eq_rep.mismatched_subsystems.empty());
    const std::string eq_json = VjSavestateVerifier::format_desync_report_json(eq_rep);
    VJ_CHECK(eq_json.find("\"identical\":true") != std::string::npos);

    // 2. Single-byte MEM1 mutation detection + localized offset range
    mem.raw_ram()[0x00020005u] ^= uint8_t{0x01u};
    const SavestateCheckpoint cp_mem1 = VjSavestateVerifier::capture_checkpoint(100ull, ctx, mem);
    const SavestateDesyncReport mem1_rep = VjSavestateVerifier::compare_checkpoints(cp1, cp_mem1);
    VJ_CHECK(!mem1_rep.identical);
    VJ_CHECK(mem1_rep.mem1_mismatch);
    VJ_CHECK(!mem1_rep.aram_mismatch);
    VJ_CHECK(!mem1_rep.gpr_mismatch);
    VJ_CHECK(mem1_rep.range_mismatches.size() == 1u);
    VJ_CHECK(mem1_rep.range_mismatches[0].region == "MEM1");
    VJ_CHECK(mem1_rep.range_mismatches[0].start_offset == 0x00020000u);
    mem.raw_ram()[0x00020005u] ^= uint8_t{0x01u}; // restore

    // 3. Single-byte ARAM mutation detection
    mem.raw_aram()[0x00010007u] ^= uint8_t{0x80u};
    const SavestateCheckpoint cp_aram = VjSavestateVerifier::capture_checkpoint(100ull, ctx, mem);
    const SavestateDesyncReport aram_rep = VjSavestateVerifier::compare_checkpoints(cp1, cp_aram);
    VJ_CHECK(!aram_rep.identical);
    VJ_CHECK(aram_rep.aram_mismatch);
    VJ_CHECK(!aram_rep.mem1_mismatch);
    VJ_CHECK(aram_rep.range_mismatches.size() == 1u);
    VJ_CHECK(aram_rep.range_mismatches[0].region == "ARAM");
    mem.raw_aram()[0x00010007u] ^= uint8_t{0x80u}; // restore

    // 4. FPR & GPR mutation detection + JSON report formatting
    ctx.f[0]  = 2.71828182;
    ctx.r[12] = 0xDEADBEEFu;
    const SavestateCheckpoint cp_reg = VjSavestateVerifier::capture_checkpoint(100ull, ctx, mem);
    const SavestateDesyncReport reg_rep = VjSavestateVerifier::compare_checkpoints(cp1, cp_reg);
    VJ_CHECK(!reg_rep.identical);
    VJ_CHECK(reg_rep.fpr_mismatch);
    VJ_CHECK(reg_rep.gpr_mismatch);
    VJ_CHECK(reg_rep.gpr_mismatches.size() == 1u);
    VJ_CHECK(reg_rep.gpr_mismatches[0].reg_index == 12u);

    const std::string reg_json = VjSavestateVerifier::format_desync_report_json(reg_rep);
    VJ_CHECK(reg_json.find("\"identical\":false") != std::string::npos);
    VJ_CHECK(reg_json.find("\"PPC_GPR\"") != std::string::npos);
    VJ_CHECK(reg_json.find("\"PPC_FPR\"") != std::string::npos);
    VJ_CHECK(reg_json.find("0xDEADBEEF") != std::string::npos);

    std::cout << "test_savestate_verifier: passed=" << g_passed << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
