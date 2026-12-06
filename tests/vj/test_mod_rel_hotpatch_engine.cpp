#include "runtime/vj_mod_rel_hotpatch_engine.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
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

uint32_t read_be32(const std::vector<uint8_t>& mem, uint32_t addr, uint32_t base) {
    const size_t o = addr - base;
    return (static_cast<uint32_t>(mem[o]) << 24u) |
           (static_cast<uint32_t>(mem[o + 1u]) << 16u) |
           (static_cast<uint32_t>(mem[o + 2u]) << 8u) |
           static_cast<uint32_t>(mem[o + 3u]);
}

void test_json_parse_apply_and_rollback() {
    using namespace vj::runtime;
    constexpr uint32_t kBase = 0x01000000u;
    std::vector<uint8_t> mem(256u, uint8_t{0x11u});
    const std::vector<uint8_t> initial_mem = mem;

    auto read_fn = [&](uint32_t addr, uint8_t* dst, size_t len) -> bool {
        if (addr < kBase || (addr - kBase) + len > mem.size()) return false;
        std::memcpy(dst, mem.data() + (addr - kBase), len);
        return true;
    };
    auto write_fn = [&](uint32_t addr, const uint8_t* src, size_t len) -> bool {
        if (addr < kBase || (addr - kBase) + len > mem.size()) return false;
        std::memcpy(mem.data() + (addr - kBase), src, len);
        return true;
    };

    VjModRelHotpatchEngine eng;
    eng.set_active_game_id("GVFJ08");
    eng.add_allowed_region(kBase, 256u, "data_table");
    CHECK(eng.is_range_allowed(kBase + 4u, 4u));
    CHECK(!eng.is_range_allowed(kBase + 254u, 4u));

    const std::string json_ok = R"({
      "patch_id": "vfx_meter_tune",
      "game_id": "GVFJ08",
      "writes": [
        {"addr": "0x01000000", "type": "u8",  "value": 99},
        {"addr": "0x01000004", "type": "u16", "value": "0x1234"},
        {"addr": "0x01000008", "type": "u32", "value": "0xCAFEBABE", "expected": "0x11111111"},
        {"addr": "0x01000010", "type": "f32", "value": 2.5}
      ]
    })";

    ModPatchBundle bundle{};
    CHECK(VjModRelHotpatchEngine::parse_patch_json(json_ok, bundle));
    CHECK(bundle.patch_id == "vfx_meter_tune");
    CHECK(bundle.game_id == "GVFJ08");
    CHECK(bundle.writes.size() == 4u);

    const auto r_ok = eng.apply_patch(bundle, read_fn, write_fn);
    CHECK(r_ok.status == ModPatchStatus::Ok);
    CHECK(r_ok.writes_applied == 4u);
    CHECK(!r_ok.rolled_back_on_error);
    CHECK(eng.is_patch_applied("vfx_meter_tune"));
    CHECK(mem[0] == 99u);
    CHECK(mem[4] == 0x12u && mem[5] == 0x34u);
    CHECK(read_be32(mem, kBase + 8u, kBase) == 0xCAFEBABEu);
    CHECK(std::fabs(std::bit_cast<float>(read_be32(mem, kBase + 16u, kBase)) - 2.5f) < 1e-6f);

    // Duplicate patch ID rejected
    CHECK(eng.apply_patch(bundle, read_fn, write_fn).status == ModPatchStatus::DuplicatePatchId);

    // Rollback restores exact original memory
    CHECK(eng.rollback_patch("vfx_meter_tune", write_fn));
    CHECK(!eng.is_patch_applied("vfx_meter_tune"));
    CHECK(mem == initial_mem);
}

void test_atomic_oob_rollback_and_game_id_skip() {
    using namespace vj::runtime;
    constexpr uint32_t kBase = 0x02000000u;
    std::vector<uint8_t> mem(64u, uint8_t{0x22u});
    const std::vector<uint8_t> initial_mem = mem;

    auto read_fn = [&](uint32_t addr, uint8_t* dst, size_t len) -> bool {
        if (addr < kBase || (addr - kBase) + len > mem.size()) return false;
        std::memcpy(dst, mem.data() + (addr - kBase), len);
        return true;
    };
    auto write_fn = [&](uint32_t addr, const uint8_t* src, size_t len) -> bool {
        if (addr < kBase || (addr - kBase) + len > mem.size()) return false;
        std::memcpy(mem.data() + (addr - kBase), src, len);
        return true;
    };

    VjModRelHotpatchEngine eng;
    eng.set_active_game_id("GVFE08");
    eng.add_allowed_region(kBase, 64u, "small_region");

    // 1. Game-ID mismatch cleanly skips without touching memory
    ModPatchBundle wrong_region{};
    wrong_region.patch_id = "jp_only_mod";
    wrong_region.game_id = "GVFJ08";
    wrong_region.writes.push_back(ModPatchWriteOp{kBase, ModPatchValueType::U8, 0xFFu, 0.0f, std::nullopt});
    const auto r_skip = eng.apply_patch(wrong_region, read_fn, write_fn);
    CHECK(r_skip.status == ModPatchStatus::GameIdSkipped);
    CHECK(r_skip.writes_applied == 0u);
    CHECK(mem == initial_mem);

    // 2. Atomic OOB rollback: 1st write succeeds, 2nd write is out-of-bounds -> 1st write MUST be rolled back!
    ModPatchBundle oob{};
    oob.patch_id = "bad_oob_patch";
    oob.game_id = "*";
    oob.writes.push_back(ModPatchWriteOp{kBase + 0u, ModPatchValueType::U32Be, 0xDEADBEEFu, 0.0f, std::nullopt});
    oob.writes.push_back(ModPatchWriteOp{kBase + 62u, ModPatchValueType::U32Be, 0x11223344u, 0.0f, std::nullopt});
    const auto r_oob = eng.apply_patch(oob, read_fn, write_fn);
    CHECK(r_oob.status == ModPatchStatus::OutOfBoundsRegion);
    CHECK(r_oob.writes_applied == 0u);
    CHECK(r_oob.rolled_back_on_error);
    CHECK(eng.applied_patch_count() == 0u);
    CHECK(mem == initial_mem);

    // 3. Expected-bytes mismatch rollback
    ModPatchBundle bad_exp{};
    bad_exp.patch_id = "bad_expected";
    bad_exp.game_id = "GVFE08";
    bad_exp.writes.push_back(ModPatchWriteOp{kBase + 0u, ModPatchValueType::U8, 0xAAu, 0.0f, std::nullopt});
    bad_exp.writes.push_back(ModPatchWriteOp{kBase + 4u, ModPatchValueType::U32Be, 0x12345678u, 0.0f, 0x99999999u});
    const auto r_exp = eng.apply_patch(bad_exp, read_fn, write_fn);
    CHECK(r_exp.status == ModPatchStatus::ExpectedBytesMismatch);
    CHECK(r_exp.rolled_back_on_error);
    CHECK(mem == initial_mem);
}

} // namespace

int main() {
    test_json_parse_apply_and_rollback();
    test_atomic_oob_rollback_and_game_id_skip();

    std::cout << "VjModRelHotpatchEngine tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
