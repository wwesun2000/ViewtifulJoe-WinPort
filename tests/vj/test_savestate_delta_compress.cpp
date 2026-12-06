#include "runtime/vj_savestate_delta_compress.hpp"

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

void test_xor_rle_codec_and_sparse_compression() {
    using namespace vj::runtime;

    std::vector<uint8_t> a(kSvDeltaPageSize, uint8_t{0x33u});
    std::vector<uint8_t> b = a;
    // Mutate only 8 bytes in the middle of a 4096-byte page
    for (size_t i = 0u; i < 8u; ++i) {
        b[1500u + i] = static_cast<uint8_t>(0xA0u + i);
    }

    const auto enc = VjSavestateDeltaCompress::encode_xor_rle(a, b);
    CHECK(enc.size() < 32u); // 4096B sparse diff compressed to < 32 bytes!

    // Forward apply: a -> b
    std::vector<uint8_t> fwd = a;
    CHECK(VjSavestateDeltaCompress::apply_xor_rle_inplace(fwd, enc));
    CHECK(fwd == b);

    // Reverse apply (self-inverse): b -> a
    CHECK(VjSavestateDeltaCompress::apply_xor_rle_inplace(fwd, enc));
    CHECK(fwd == a);
}

void test_multistep_forward_and_deterministic_rewind() {
    using namespace vj::runtime;
    constexpr size_t kMemSize = kSvDeltaPageSize * 8u; // 32 KB (8 pages)
    VjSavestateDeltaCompress eng(kMemSize);

    std::vector<uint8_t> mem(kMemSize);
    for (size_t i = 0u; i < kMemSize; ++i) {
        mem[i] = static_cast<uint8_t>((i * 13u + 5u) & 0xFFu);
    }
    const std::vector<uint8_t> f0_ref = mem;
    CHECK(eng.capture_keyframe(100ull, mem));
    CHECK(eng.keyframe_index() == 100ull);
    CHECK(eng.current_frame() == 100ull);

    // Frame 101: touch page 1 (offset 4200, 16 bytes)
    for (size_t i = 0u; i < 16u; ++i) mem[4200u + i] ^= 0x5Au;
    eng.mark_dirty_range(4200u, 16u);
    CHECK(eng.dirty_page_count() == 1u);
    const std::vector<uint8_t> f1_ref = mem;
    CHECK(eng.capture_delta(101ull, mem));
    CHECK(eng.dirty_page_count() == 0u);
    CHECK(eng.history().back().dirty_pages == 1u);
    CHECK(eng.history().back().compressed_bytes < 40u);

    // Frame 102: touch pages 3 and 4 across boundary (offset 16380, 12 bytes)
    for (size_t i = 0u; i < 12u; ++i) mem[16380u + i] = static_cast<uint8_t>(0xC0u + i);
    eng.mark_dirty_range(16380u, 12u);
    CHECK(eng.dirty_page_count() == 2u);
    const std::vector<uint8_t> f2_ref = mem;
    CHECK(eng.capture_delta(102ull, mem));
    CHECK(eng.history().back().dirty_pages == 2u);

    // Frame 103: touch page 7 using scan_all_pages=true without manual dirty mark
    mem[kMemSize - 4u] = 0xDEu;
    mem[kMemSize - 3u] = 0xADu;
    const std::vector<uint8_t> f3_ref = mem;
    CHECK(eng.capture_delta(103ull, mem, true));
    CHECK(eng.current_frame() == 103ull);
    CHECK(eng.stats().snapshot_count == 3u);
    CHECK(eng.stats().avg_compression_ratio < 0.01); // < 1% of full memory size!

    // Step-by-step rewind: 103 -> 102 -> 101 -> 100
    uint64_t restored = 0ull;
    CHECK(eng.rewind_one_step(mem, &restored));
    CHECK(restored == 102ull);
    CHECK(mem == f2_ref);

    CHECK(eng.rewind_one_step(mem, &restored));
    CHECK(restored == 101ull);
    CHECK(mem == f1_ref);

    CHECK(eng.rewind_one_step(mem, &restored));
    CHECK(restored == 100ull);
    CHECK(mem == f0_ref);

    // Cannot rewind past keyframe
    CHECK(!eng.rewind_one_step(mem, &restored));

    // Re-capture two frames and test direct rewind_to_frame(100)
    mem = f1_ref;
    CHECK(eng.capture_delta(101ull, mem, true));
    mem = f2_ref;
    CHECK(eng.capture_delta(102ull, mem, true));
    CHECK(eng.rewind_to_frame(100ull, mem));
    CHECK(eng.current_frame() == 100ull);
    CHECK(mem == f0_ref);
}

} // namespace

int main() {
    test_xor_rle_codec_and_sparse_compression();
    test_multistep_forward_and_deterministic_rewind();

    std::cout << "VjSavestateDeltaCompress tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
