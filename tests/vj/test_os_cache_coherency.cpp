#include "runtime/vj_os_cache_coherency.hpp"

#include <algorithm>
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

void test_cacheline_alignment_and_zero_range() {
    using namespace vj::runtime;

    // Unaligned range [0x1010, 0x1010 + 0x24 = 0x1034) expands to [0x1000, 0x1040) = 2 lines (64 B)
    const auto r1 = VjOsCacheCoherency::align_range_to_cachelines(0x00001010u, 0x24u);
    CHECK(r1.start == 0x00001000u);
    CHECK(r1.length == 64u);
    CHECK(r1.line_count == 2u);

    // Exact aligned 32B range stays 1 line
    const auto r2 = VjOsCacheCoherency::align_range_to_cachelines(0x00002020u, 32u);
    CHECK(r2.start == 0x00002020u && r2.length == 32u && r2.line_count == 1u);

    // Zero length
    const auto r0 = VjOsCacheCoherency::align_range_to_cachelines(0x00002015u, 0u);
    CHECK(r0.length == 0u && r0.line_count == 0u);

    // DCZeroRange zeroes full 32-byte aligned lines in backing memory
    std::vector<uint8_t> ram(256u, uint8_t{0xAAu});
    VjOsCacheCoherency cache;
    const bool zok = cache.dc_zero_range(36u, 10u, [&](uint32_t addr, uint32_t len) -> bool {
        if (addr + len > ram.size()) return false;
        std::fill(ram.begin() + addr, ram.begin() + addr + len, uint8_t{0u});
        return true;
    });
    CHECK(zok);
    CHECK(ram[31] == 0xAAu);
    CHECK(ram[32] == 0x00u && ram[63] == 0x00u);
    CHECK(ram[64] == 0xAAu);
    CHECK(cache.stats().dc_zero_bytes == 32ull);
}

void test_stale_code_invalidation_and_locked_l1() {
    using namespace vj::runtime;
    VjOsCacheCoherency cache;

    uint32_t cb_addr = 0u;
    uint32_t cb_len = 0u;
    cache.set_icache_invalidate_callback([&](uint32_t a, uint32_t l) {
        cb_addr = a;
        cb_len = l;
    });

    cache.register_code_block(0x00010000u, 64u);
    cache.register_code_block(0x00020000u, 32u);
    CHECK(cache.stale_code_block_count() == 0u);

    // Writing into 0x00010020 flags block 0x00010000 as stale, leaves 0x00020000 clean
    CHECK(cache.notify_memory_write(0x00010020u, 4u) == 1u);
    CHECK(cache.is_code_block_stale(0x00010000u));
    CHECK(!cache.is_code_block_stale(0x00020000u));
    CHECK(cache.stale_code_block_count() == 1u);

    // ICInvalidateRange clears stale flag and invokes callback with 32B-aligned range
    const auto icr = cache.ic_invalidate_range(0x00010018u, 16u);
    CHECK(icr.start == 0x00010000u && icr.length == 64u);
    CHECK(cb_addr == 0x00010000u && cb_len == 64u);
    CHECK(!cache.is_code_block_stale(0x00010000u));
    CHECK(cache.stale_code_block_count() == 0u);

    // Locked-L1 DMA roundtrip
    std::vector<uint8_t> mem(512u, uint8_t{0u});
    for (uint32_t i = 0u; i < 64u; ++i) {
        mem[64u + i] = static_cast<uint8_t>(0x30u + i);
    }

    auto read_fn = [&](uint32_t addr, uint8_t* dst, uint32_t len) -> bool {
        if (addr + len > mem.size()) return false;
        std::memcpy(dst, mem.data() + addr, len);
        return true;
    };
    auto write_fn = [&](uint32_t addr, const uint8_t* src, uint32_t len) -> bool {
        if (addr + len > mem.size()) return false;
        std::memcpy(mem.data() + addr, src, len);
        return true;
    };

    // Must fail while LC is disabled
    CHECK(!cache.lc_load_data(kOsCacheLcBase, 64u, 64u, read_fn));
    cache.lc_enable();
    CHECK(cache.is_lc_enabled());

    // Unaligned DMA rejected
    CHECK(!cache.lc_load_data(kOsCacheLcBase + 4u, 64u, 64u, read_fn));

    // Aligned 64-byte load into LC + store to mem[256]
    CHECK(cache.lc_load_data(kOsCacheLcBase, 64u, 64u, read_fn));
    CHECK(cache.is_lc_line_valid(0u) && cache.is_lc_line_valid(1u) && !cache.is_lc_line_valid(2u));
    CHECK(cache.lc_store_data(256u, kOsCacheLcBase, 64u, write_fn));
    CHECK(mem[256u] == 0x30u && mem[319u] == static_cast<uint8_t>(0x30u + 63u));
    CHECK(cache.stats().lc_dma_loads == 1ull && cache.stats().lc_dma_stores == 1ull);

    cache.lc_disable();
    CHECK(!cache.is_lc_enabled());
}

} // namespace

int main() {
    test_cacheline_alignment_and_zero_range();
    test_stale_code_invalidation_and_locked_l1();

    std::cout << "VjOsCacheCoherency tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
