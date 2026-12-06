#include "vj_prod_vfs_mod_hotpatch_host.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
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

    VjProdVfsModHotpatchHost host{};

    // 1. Path normalization & path traversal / unsafe path rejection
    std::string canon{};
    VJ_CHECK(VjProdVfsModHotpatchHost::validate_and_normalize_vpath("core/st000mes.eff", canon));
    VJ_CHECK(canon == "/core/st000mes.eff");
    VJ_CHECK(VjProdVfsModHotpatchHost::validate_and_normalize_vpath("///core//st000mes.eff", canon));
    VJ_CHECK(canon == "/core/st000mes.eff");

    VJ_CHECK(!VjProdVfsModHotpatchHost::validate_and_normalize_vpath("", canon));
    VJ_CHECK(!VjProdVfsModHotpatchHost::validate_and_normalize_vpath("../secret.bin", canon));
    VJ_CHECK(!VjProdVfsModHotpatchHost::validate_and_normalize_vpath("/core/../data/st000.dat", canon));
    VJ_CHECK(!VjProdVfsModHotpatchHost::validate_and_normalize_vpath("data\\st000.dat", canon));
    VJ_CHECK(!VjProdVfsModHotpatchHost::validate_and_normalize_vpath("C:\\Windows\\system.ini", canon)); // ngc-audit: allow-drive-path
    VJ_CHECK(!VjProdVfsModHotpatchHost::validate_and_normalize_vpath("/core/./st000mes.eff", canon));

    const ProdVfsLookupResult bad_lookup = host.resolve_path("../../etc/passwd");
    VJ_CHECK(!bad_lookup.found && bad_lookup.rejected_unsafe);

    // 2. Base FST registration & priority mod override resolution (with leading '/' normalization)
    const std::vector<uint8_t> base_msg = {0x10u, 0x20u, 0x30u, 0x40u};
    const std::vector<uint8_t> low_mod  = {0xAAu, 0xBBu, 0xCCu};
    const std::vector<uint8_t> high_mod = {0xDEu, 0xADu, 0xBEu, 0xEFu, 0x42u};

    VJ_CHECK(host.register_base_fst_file("/core/st000mes.eff", base_msg));
    VJ_CHECK(host.register_base_fst_file("data/st000.dat", std::vector<uint8_t>(64u, 0x11u)));

    // Lookup without leading slash resolves base FST
    const ProdVfsLookupResult base_hit = host.resolve_path("core/st000mes.eff");
    VJ_CHECK(base_hit.found && !base_hit.from_override && base_hit.size_bytes == 4u);

    // Wrong GameID mod is ignored
    VJ_CHECK(!host.register_mod_override("other_game_mod", "GALE01", "/core/st000mes.eff", low_mod, 99));

    // Register lower-priority and higher-priority overrides
    VJ_CHECK(host.register_mod_override("mod_cn_base", "GVFJ08", "core/st000mes.eff", low_mod, 10));
    VJ_CHECK(host.register_mod_override("mod_cn_hd", "*", "/core/st000mes.eff", high_mod, 50));

    const ProdVfsLookupResult mod_hit = host.resolve_path("core/st000mes.eff");
    VJ_CHECK(mod_hit.found && mod_hit.from_override);
    VJ_CHECK(mod_hit.priority == 50 && mod_hit.mod_id == "mod_cn_hd");
    VJ_CHECK(mod_hit.size_bytes == 5u);

    const ProdVfsReadResult slice = host.read_file("/core/st000mes.eff", 1u, 3u);
    VJ_CHECK(slice.ok && slice.from_override && slice.data.size() == 3u);
    VJ_CHECK(slice.data[0] == 0xADu && slice.data[1] == 0xBEu && slice.data[2] == 0xEFu);

    // 3. Bounds-checked MEM1 hotpatches & strict .text block
    constexpr uint32_t kMemBase = 0x80000000u;
    constexpr std::size_t kMemSize = 0x00400000u; // 4 MiB synthetic MEM1 slice
    std::vector<uint8_t> mem1(kMemSize, 0x00u);

    auto read_mem = [&](uint32_t addr, uint8_t* dst, std::size_t len) -> bool {
        if (addr < kMemBase) return false;
        const std::size_t off = static_cast<std::size_t>(addr - kMemBase);
        if (off + len > mem1.size()) return false;
        std::memcpy(dst, mem1.data() + off, len);
        return true;
    };
    auto write_mem = [&](uint32_t addr, const uint8_t* src, std::size_t len) -> bool {
        if (addr < kMemBase) return false;
        const std::size_t off = static_cast<std::size_t>(addr - kMemBase);
        if (off + len > mem1.size()) return false;
        std::memcpy(mem1.data() + off, src, len);
        return true;
    };

    // Attempting to allow a region inside .text MUST fail
    VJ_CHECK(!host.allow_hotpatch_region(kProdGvfj08TextBase, 0x1000u, "illegal_text"));
    VJ_CHECK(!host.allow_hotpatch_region(kProdGvfj08TextEnd - 4u, 8u, "straddle_text"));
    VJ_CHECK(!host.is_hotpatch_range_allowed(0x80003100u, 4u));
    VJ_CHECK(!host.is_hotpatch_range_allowed(0x801F675Cu, 4u));
    VJ_CHECK(host.is_hotpatch_range_allowed(kProdGvfj08PatchBase, 4u));

    // Patch targeting .text MUST be blocked
    ModPatchBundle text_patch{};
    text_patch.patch_id = "bad_text_patch";
    text_patch.game_id  = "GVFJ08";
    text_patch.writes.push_back(ModPatchWriteOp{0x80010000u, ModPatchValueType::U32Be, 0x60000000u, 0.0f, std::nullopt});
    const ModPatchApplyResult text_res = host.apply_hotpatch_bundle(text_patch, read_mem, write_mem);
    VJ_CHECK(text_res.status == ModPatchStatus::OutOfBoundsRegion);
    VJ_CHECK(host.applied_hotpatch_count() == 0u);

    // Seed original bytes in allowed data region 0x80200000
    const uint32_t data_addr = 0x80200000u;
    const uint8_t orig_be[4] = {0x12u, 0x34u, 0x56u, 0x78u};
    VJ_CHECK(write_mem(data_addr, orig_be, 4u));

    // Bundle with second write failing expected_u32 MUST atomically roll back first write
    ModPatchBundle atomic_fail{};
    atomic_fail.patch_id = "atomic_rollback_test";
    atomic_fail.game_id  = "GVFJ08";
    atomic_fail.writes.push_back(ModPatchWriteOp{data_addr, ModPatchValueType::U32Be, 0xCAFEBABEu, 0.0f, 0x12345678u});
    atomic_fail.writes.push_back(ModPatchWriteOp{data_addr + 4u, ModPatchValueType::U32Be, 0x11111111u, 0.0f, 0x99999999u});
    const ModPatchApplyResult fail_res = host.apply_hotpatch_bundle(atomic_fail, read_mem, write_mem);
    VJ_CHECK(fail_res.status == ModPatchStatus::ExpectedBytesMismatch);
    VJ_CHECK(fail_res.rolled_back_on_error);
    uint8_t after_rollback[4] = {};
    VJ_CHECK(read_mem(data_addr, after_rollback, 4u));
    VJ_CHECK(std::memcmp(after_rollback, orig_be, 4u) == 0);

    // Valid hotpatch apply + duplicate rejection + clean rollback
    ModPatchBundle valid_patch{};
    valid_patch.patch_id = "vfx_balance_v1";
    valid_patch.game_id  = "GVFJ08";
    valid_patch.writes.push_back(ModPatchWriteOp{data_addr, ModPatchValueType::U32Be, 0x00001234u, 0.0f, 0x12345678u});
    const ModPatchApplyResult ok_res = host.apply_hotpatch_bundle(valid_patch, read_mem, write_mem);
    VJ_CHECK(ok_res.status == ModPatchStatus::Ok && ok_res.writes_applied == 1u);
    VJ_CHECK(host.is_hotpatch_applied("vfx_balance_v1"));
    VJ_CHECK(host.apply_hotpatch_bundle(valid_patch, read_mem, write_mem).status == ModPatchStatus::DuplicatePatchId);

    VJ_CHECK(host.rollback_hotpatch("vfx_balance_v1", write_mem));
    VJ_CHECK(!host.is_hotpatch_applied("vfx_balance_v1"));
    VJ_CHECK(read_mem(data_addr, after_rollback, 4u));
    VJ_CHECK(std::memcmp(after_rollback, orig_be, 4u) == 0);

    // 4. Episode 1..7 FST resource preload sets
    VJ_CHECK(!host.plan_episode_preload(0u).valid_episode);
    VJ_CHECK(!host.plan_episode_preload(8u).valid_episode);

    for (uint8_t ep = 1u; ep <= 7u; ++ep) {
        const ProdEpisodePreloadPlan plan_no_stream = host.plan_episode_preload(ep, false);
        const ProdEpisodePreloadPlan plan_with_stream = host.plan_episode_preload(ep, true);
        VJ_CHECK(plan_no_stream.valid_episode && !plan_no_stream.items.empty());
        VJ_CHECK(plan_with_stream.items.size() == plan_no_stream.items.size() + 1u);
        VJ_CHECK(plan_with_stream.total_expected_bytes > plan_no_stream.total_expected_bytes);
    }

    // Episode 1 plan must detect our base FST (/data/st000.dat) and mod override (/core/st000mes.eff)
    const ProdEpisodePreloadPlan ep1 = host.plan_episode_preload(1u, false);
    VJ_CHECK(ep1.resolved_count == 2u);
    VJ_CHECK(ep1.overridden_count == 1u);
    VJ_CHECK(host.vfs_stats().rejected_unsafe >= 1ull);

    std::cout << "test_prod_vfs_mod_hotpatch_host: passed=" << g_assertions_passed
              << " failed=" << g_assertions_failed << "\n";
    return (g_assertions_failed == 0 && g_assertions_passed >= 28) ? 0 : 1;
}
