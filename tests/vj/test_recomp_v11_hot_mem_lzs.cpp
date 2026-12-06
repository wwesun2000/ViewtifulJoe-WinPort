#include "../../src/decompiled/vj_recomp_v11_hot_mem_lzs.hpp"

#include <cassert>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

void test_entry_table_symbol_json() {
    vj::VjV11HotMemEntryTable tbl;
    const char* json = R"([
        {"address":"0x80003100","name":"memcpy"},
        {"address":"0x80003200","name":"DCZeroRange"},
        {"address":"0x80003301","name":"memset"},
        {"address":"0x80003400","name":"LZS_Decompress"}
    ])";
    // 0x80003301 is unaligned -> rejected; 3 valid entries registered.
    assert(tbl.load_from_symbol_json(json) == 3u);
    assert(tbl.lookup(0x80003100u) == vj::VjV11HotMemOp::Memcpy);
    assert(tbl.lookup(0x80003200u) == vj::VjV11HotMemOp::DcZeroRange);
    assert(tbl.lookup(0x80003301u) == vj::VjV11HotMemOp::None);
    assert(tbl.lookup(0x80003400u) == vj::VjV11HotMemOp::LzsDecompress);
}

void test_memcpy_memmove_memset_dczero_wordcopy() {
    std::vector<uint8_t> mem(65536u, 0xAAu);
    vj::VjV11HotMemStats stats{};

    // Fill source region with deterministic pattern
    for (uint32_t i = 0u; i < 257u; ++i) {
        mem[0x1000u + i] = static_cast<uint8_t>((i * 37u + 11u) & 0xFFu);
    }

    // Unaligned memcpy
    assert(vj::vj_v11_hot_memcpy(mem.data(), mem.size(), 0x80002003u, 0x80001000u, 257u, &stats));
    for (uint32_t i = 0u; i < 257u; ++i) {
        assert(mem[0x2003u + i] == mem[0x1000u + i]);
    }

    // Zero-length edge case
    assert(vj::vj_v11_hot_memcpy(mem.data(), mem.size(), 0x80002003u, 0x80001000u, 0u, &stats));

    // Overlapping forward memmove
    std::vector<uint8_t> ref = mem;
    for (int i = 127; i >= 0; --i) {
        ref[0x1010u + static_cast<size_t>(i)] = ref[0x1000u + static_cast<size_t>(i)];
    }
    assert(vj::vj_v11_hot_memmove(mem.data(), mem.size(), 0x80001010u, 0x80001000u, 128u, &stats));
    for (uint32_t i = 0u; i < 160u; ++i) {
        assert(mem[0x1000u + i] == ref[0x1000u + i]);
    }

    // Memset
    assert(vj::vj_v11_hot_memset(mem.data(), mem.size(), 0x80003005u, 0x5Au, 73u, &stats));
    for (uint32_t i = 0u; i < 73u; ++i) {
        assert(mem[0x3005u + i] == 0x5Au);
    }

    // DCZeroRange rounds down to 32-byte boundary and zeroes covering cache lines
    assert(vj::vj_v11_hot_dc_zero_range(mem.data(), mem.size(), 0x80003005u, 40u, &stats));
    for (uint32_t i = 0x3000u; i < 0x3040u; ++i) {
        assert(mem[i] == 0u);
    }
    assert(mem[0x3040u] == 0x5Au);

    // Word-aligned copy + unaligned rejection
    assert(!vj::vj_v11_hot_word_aligned_copy(mem.data(), mem.size(), 0x80004002u, 0x80001000u, 8u));
    assert(vj::vj_v11_hot_word_aligned_copy(mem.data(), mem.size(), 0x80004000u, 0x80001000u, 16u, &stats));
    for (uint32_t i = 0u; i < 64u; ++i) {
        assert(mem[0x4000u + i] == mem[0x1000u + i]);
    }

    // Bounds rejection
    assert(!vj::vj_v11_hot_memcpy(mem.data(), mem.size(), 0x8000FFF0u, 0x80001000u, 32u));
    assert(stats.calls_memcpy == 2u);
}

void test_lzs_and_rle() {
    std::vector<uint8_t> mem(65536u, 0u);
    vj::VjV11HotMemStats stats{};

    // LZS stream: flag 0x0F (4 literals 'A','B','C','D', then backreference at 0xFEE len 4 -> 'A','B','C','D')
    const uint8_t lzs_stream[] = {
        0x0Fu, 'A', 'B', 'C', 'D',
        0xEEu, 0xF1u // offset = 0xFEE, len = (1 + 3) = 4
    };
    for (size_t i = 0u; i < sizeof(lzs_stream); ++i) {
        mem[0x5000u + i] = lzs_stream[i];
    }
    uint32_t written = 0u;
    assert(vj::vj_v11_hot_lzs_decompress(
        mem.data(), mem.size(), 0x80006000u, 64u, 0x80005000u, static_cast<uint32_t>(sizeof(lzs_stream)), written, &stats));
    assert(written == 8u);
    const char expected_lzs[] = "ABCDABCD";
    for (uint32_t i = 0u; i < 8u; ++i) {
        assert(mem[0x6000u + i] == static_cast<uint8_t>(expected_lzs[i]));
    }

    // RLE stream: 3 literals 'V','J','!', then repeat 'X' 5 times (0x80 | 2)
    const uint8_t rle_stream[] = {0x02u, 'V', 'J', '!', 0x82u, 'X'};
    for (size_t i = 0u; i < sizeof(rle_stream); ++i) {
        mem[0x7000u + i] = rle_stream[i];
    }
    assert(vj::vj_v11_hot_rle_unpack(
        mem.data(), mem.size(), 0x80007800u, 64u, 0x80007000u, static_cast<uint32_t>(sizeof(rle_stream)), written, &stats));
    assert(written == 8u);
    const char expected_rle[] = "VJ!XXXXX";
    for (uint32_t i = 0u; i < 8u; ++i) {
        assert(mem[0x7800u + i] == static_cast<uint8_t>(expected_rle[i]));
    }
}

void test_throughput_benchmark() {
    std::vector<uint8_t> mem(2u * 1024u * 1024u, 0x33u);
    const auto t0 = std::chrono::steady_clock::now();
    for (int iter = 0; iter < 64; ++iter) {
        assert(vj::vj_v11_hot_memcpy(mem.data(), mem.size(), 0x80100000u, 0x80000000u, 1024u * 1024u));
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    // 64 MiB copy must finish well under 2 seconds in native C++20
    assert(ms < 2000.0);
}

} // namespace

int main() {
    test_entry_table_symbol_json();
    test_memcpy_memmove_memset_dczero_wordcopy();
    test_lzs_and_rle();
    test_throughput_benchmark();
    std::cout << "[PASS] test_recomp_v11_hot_mem_lzs (all 4 suites passed)\n";
    return 0;
}
