#include "vj_aram_dma_engine.hpp"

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
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

void test_aram_allocator_and_oob_clamp() {
    using namespace vj::runtime;

    VjAramDmaEngine engine;
    const auto init_stats = engine.allocator_stats();
    VJ_CHECK(init_stats.total_bytes == kAramTotalBytes);
    VJ_CHECK(init_stats.active_blocks == 0u);
    VJ_CHECK(init_stats.free_segments == 1u);

    // 32-byte alignment rounding + coalescing
    const uint32_t a1 = engine.ar_alloc(50u);   // rounds to 64
    const uint32_t a2 = engine.ar_alloc(128u);  // 128
    const uint32_t a3 = engine.ar_alloc(256u);  // 256
    VJ_CHECK(a1 == kAramOsReservedBytes);
    VJ_CHECK(a2 == a1 + 64u);
    VJ_CHECK(a3 == a2 + 128u);
    VJ_CHECK(engine.allocator_stats().allocated_bytes == 64u + 128u + 256u);

    // Free middle then first -> must coalesce cleanly
    VJ_CHECK(engine.ar_free(a2) == 128u);
    VJ_CHECK(engine.ar_free(a2) == 0u); // double-free rejected
    VJ_CHECK(engine.ar_free(a1) == 64u);
    VJ_CHECK(engine.ar_free(a3) == 256u);
    VJ_CHECK(engine.allocator_stats().allocated_bytes == 0u);
    VJ_CHECK(engine.allocator_stats().free_segments == 1u);

    // OOB-clamped write & read near top of 16 MiB ARAM
    const std::vector<uint8_t> payload = { 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u };
    const size_t written = engine.write_aram(kAramTotalBytes - 4u, payload);
    VJ_CHECK(written == 4u);

    std::vector<uint8_t> readback(8u, 0xFFu);
    const size_t nread = engine.read_aram(kAramTotalBytes - 4u, readback);
    VJ_CHECK(nread == 4u);
    VJ_CHECK(readback[0] == 1u && readback[3] == 4u && readback[4] == 0u && readback[7] == 0u);
}

void test_arq_priority_preemption_and_adpcm_lookahead() {
    using namespace vj::runtime;

    VjAramDmaEngine engine;
    engine.set_chunk_size(64u);

    // Synthetic MRAM backing buffer (16 KiB)
    std::vector<uint8_t> mram(16384u, 0u);
    for (uint32_t i = 0u; i < 256u; ++i) {
        mram[0x0100u + i] = static_cast<uint8_t>(i & 0xFFu);
        mram[0x0400u + i] = static_cast<uint8_t>((0xF0u + i) & 0xFFu);
    }

    engine.set_mram_callbacks(
        [&](uint32_t addr, std::span<uint8_t> dst) -> bool {
            if (static_cast<size_t>(addr) + dst.size() > mram.size()) { return false; }
            std::memcpy(dst.data(), mram.data() + addr, dst.size());
            return true;
        },
        [&](uint32_t addr, std::span<const uint8_t> src) -> bool {
            if (static_cast<size_t>(addr) + src.size() > mram.size()) { return false; }
            std::memcpy(mram.data() + addr, src.data(), src.size());
            return true;
        }
    );

    const uint32_t aram_low  = engine.ar_alloc(128u);
    const uint32_t aram_high = engine.ar_alloc(64u);
    VJ_CHECK(aram_low != 0u && aram_high != 0u);

    std::vector<uint32_t> completion_owners;

    // Post a 128-byte LOW priority transfer (2 chunks of 64 bytes)
    engine.arq_post_request(101u, ArqDirection::MramToAram, ArqPriority::Low, 0x0100u, aram_low, 128u,
        [&](const ArqRequestResult& r) {
            VJ_CHECK(r.succeeded && r.bytes_transferred == 128u);
            completion_owners.push_back(r.owner);
        });

    // Advance 1 chunk of LOW (64 bytes done, 64 remaining)
    VJ_CHECK(engine.arq_process_one_chunk());
    VJ_CHECK(completion_owners.empty());

    // Now a HIGH priority 64-byte transfer arrives -> must preempt LOW and complete FIRST!
    engine.arq_post_request(202u, ArqDirection::MramToAram, ArqPriority::High, 0x0400u, aram_high, 64u,
        [&](const ArqRequestResult& r) {
            VJ_CHECK(r.succeeded && r.bytes_transferred == 64u);
            completion_owners.push_back(r.owner);
        });

    const uint32_t flushed = engine.arq_flush_all();
    VJ_CHECK(flushed == 2u);
    VJ_CHECK(completion_owners.size() == 2u);
    VJ_CHECK(completion_owners[0] == 202u && completion_owners[1] == 101u);

    // Roundtrip ARAM -> MRAM readback verification
    engine.arq_post_request(303u, ArqDirection::AramToMram, ArqPriority::High, 0x0800u, aram_low, 128u, nullptr);
    VJ_CHECK(engine.arq_flush_all() == 1u);
    VJ_CHECK(mram[0x0800u] == 0x00u && mram[0x087Fu] == 0x7Fu);

    // Unaligned transfer must fail cleanly without corrupting queue
    bool unaligned_failed = false;
    engine.arq_post_request(404u, ArqDirection::MramToAram, ArqPriority::Low, 0x0104u, aram_low, 64u,
        [&](const ArqRequestResult& r) {
            unaligned_failed = !r.succeeded;
        });
    VJ_CHECK(engine.arq_flush_all() == 1u);
    VJ_CHECK(unaligned_failed);

    // DSP-ADPCM lookahead slice with loop wraparound across [aram_low, aram_low + 16)
    std::vector<uint8_t> slice;
    const size_t got = engine.read_adpcm_lookahead_slice(aram_low + 12u, 8u, slice, true, aram_low, aram_low + 16u);
    VJ_CHECK(got == 8u);
    VJ_CHECK(slice[0] == 12u && slice[3] == 15u && slice[4] == 0u && slice[7] == 3u);
}

} // namespace

int main() {
    test_aram_allocator_and_oob_clamp();
    test_arq_priority_preemption_and_adpcm_lookahead();

    std::cout << "test_aram_dma_engine: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
