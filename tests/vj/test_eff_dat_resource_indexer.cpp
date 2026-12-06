#include "vj_eff_dat_resource_indexer.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

void push_be32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

std::vector<uint8_t> build_synthetic_container(
    const std::vector<std::pair<std::string, std::vector<uint8_t>>>& entries,
    uint32_t payload_align = 32u
) {
    const uint32_t count       = static_cast<uint32_t>(entries.size());
    const uint32_t table_bytes = 4u + count * 8u;
    std::vector<uint32_t> offsets;
    offsets.reserve(count);

    uint32_t cursor = (table_bytes + payload_align - 1u) & ~(payload_align - 1u);
    for (const auto& kv : entries) {
        offsets.push_back(cursor);
        cursor += static_cast<uint32_t>(kv.second.size());
        cursor = (cursor + payload_align - 1u) & ~(payload_align - 1u);
    }

    std::vector<uint8_t> out;
    out.reserve(cursor);
    push_be32(out, count);
    for (uint32_t off : offsets) {
        push_be32(out, off);
    }
    for (const auto& kv : entries) {
        for (size_t i = 0u; i < 4u; ++i) {
            out.push_back(i < kv.first.size() ? static_cast<uint8_t>(kv.first[i]) : uint8_t{' '});
        }
    }
    out.resize(cursor, uint8_t{0u});
    for (size_t i = 0u; i < entries.size(); ++i) {
        const auto& payload = entries[i].second;
        for (size_t j = 0u; j < payload.size(); ++j) {
            out[offsets[i] + j] = payload[j];
        }
    }
    return out;
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_synthetic_dat_eff_indexing_and_lzss_bridge() {
    vj::runtime::VjEffDatResourceIndexer indexer;

    // Chunk 0: uncompressed synthetic Shift-JIS + control code <04> dialogue buffer
    std::vector<uint8_t> txt_chunk = {
        'H', 'E', 'N', 'S', 'H', 'I', 'N', 0x04u, 'G', 'O', '!', 0x00u, 0x00u,
        0x83u, 0x57u, 0x83u, 0x87u, 0x81u, 0x5Bu, 0x00u // Shift-JIS "ジョー"
    };

    // Chunk 1: LZSS-0x10 compressed repeating pattern
    std::vector<uint8_t> raw_pattern;
    for (int i = 0; i < 32; ++i) {
        raw_pattern.push_back('V');
        raw_pattern.push_back('F');
        raw_pattern.push_back('X');
        raw_pattern.push_back('!');
    }
    const auto lzss_chunk = vj::runtime::VjEffDatResourceIndexer::encode_lzss10_clean(raw_pattern);
    VJ_EXPECT(lzss_chunk.size() < raw_pattern.size());
    VJ_EXPECT(vj::runtime::VjEffDatResourceIndexer::is_lzss10_header(lzss_chunk));

    // Chunk 2: EFF marker chunk
    std::vector<uint8_t> eff_chunk = {0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u, 0x77u, 0x88u};

    const auto archive = build_synthetic_container({
        {"TXT ", txt_chunk},
        {"LZS ", lzss_chunk},
        {"EFF ", eff_chunk}
    });

    const auto rep = indexer.index_container(archive, 32u);
    VJ_EXPECT(rep.ok);
    VJ_EXPECT(rep.status == vj::runtime::EffIdxStatus::Ok);
    VJ_EXPECT(rep.container_kind == vj::runtime::EffIdxContainerKind::EffArchive);
    VJ_EXPECT(rep.entry_count == 3u);
    VJ_EXPECT(rep.alignment_warnings == 0u);
    VJ_EXPECT(rep.entries[0].aligned_32);
    VJ_EXPECT(!rep.entries[0].is_lzss10);
    VJ_EXPECT(rep.entries[1].is_lzss10);
    VJ_EXPECT(std::string(rep.entries[2].fourcc.data()) == "EFF ");

    // Extract uncompressed chunk 0 and slice Shift-JIS text
    const auto ex0 = indexer.extract_chunk_auto(archive, rep, 0u);
    VJ_EXPECT(ex0.ok && !ex0.decompressed);
    const auto slices = vj::runtime::VjEffDatResourceIndexer::extract_sjis_text_slices(ex0.bytes, 0u, 4u);
    VJ_EXPECT(slices.size() == 2u);
    VJ_EXPECT(slices[0].has_control_codes);
    VJ_EXPECT(slices[0].byte_length == 11u);
    VJ_EXPECT(!slices[1].has_control_codes);
    VJ_EXPECT(slices[1].byte_length == 6u);

    // Extract compressed chunk 1 via built-in LZSS-0x10 decoder
    const auto ex1 = indexer.extract_chunk_auto(archive, rep, 1u);
    VJ_EXPECT(ex1.ok && ex1.decompressed);
    VJ_EXPECT(ex1.bytes == raw_pattern);

    // Test custom LZSS bridge callback delegation
    bool bridge_called = false;
    indexer.set_lzss_decoder_bridge([&](std::span<const uint8_t> enc, size_t max_out, std::vector<uint8_t>& out) {
        bridge_called = true;
        return vj::runtime::VjEffDatResourceIndexer::decode_lzss10_clean(enc, max_out, out);
    });
    const auto ex1_bridge = indexer.extract_chunk_auto(archive, rep, 1u);
    VJ_EXPECT(bridge_called);
    VJ_EXPECT(ex1_bridge.ok && ex1_bridge.bytes == raw_pattern);

    // Output limit exceeded rejected safely
    const auto ex1_oom = indexer.extract_chunk_auto(archive, rep, 1u, 16u);
    VJ_EXPECT(!ex1_oom.ok);
    VJ_EXPECT(ex1_oom.status == vj::runtime::EffIdxStatus::DecompressionFailed);
}

void test_malformed_and_truncated_tables_rejected() {
    vj::runtime::VjEffDatResourceIndexer indexer;

    // Empty buffer
    const std::vector<uint8_t> empty_buf;
    VJ_EXPECT(indexer.index_container(empty_buf).status == vj::runtime::EffIdxStatus::EmptyBuffer);

    // Truncated header (2 bytes)
    const std::vector<uint8_t> short_hdr = {0x00u, 0x01u};
    VJ_EXPECT(indexer.index_container(short_hdr).status == vj::runtime::EffIdxStatus::TruncatedHeader);

    // Zero entry count
    const std::vector<uint8_t> zero_cnt = {0x00u, 0x00u, 0x00u, 0x00u};
    VJ_EXPECT(indexer.index_container(zero_cnt).status == vj::runtime::EffIdxStatus::InvalidEntryCount);

    // Truncated table (claims 4 entries = 36 bytes, buffer is only 12 bytes)
    std::vector<uint8_t> trunc_tbl;
    push_be32(trunc_tbl, 4u);
    push_be32(trunc_tbl, 36u);
    push_be32(trunc_tbl, 48u);
    VJ_EXPECT(indexer.index_container(trunc_tbl).status == vj::runtime::EffIdxStatus::TruncatedTable);

    // Non-monotonic offsets rejected
    std::vector<uint8_t> non_mono;
    push_be32(non_mono, 2u);
    push_be32(non_mono, 40u);
    push_be32(non_mono, 24u); // < 40!
    non_mono.resize(64u, uint8_t{'A'});
    VJ_EXPECT(indexer.index_container(non_mono).status == vj::runtime::EffIdxStatus::NonMonotonicOffsets);

    // Offset out of bounds rejected
    std::vector<uint8_t> oob_tbl;
    push_be32(oob_tbl, 1u);
    push_be32(oob_tbl, 999u);
    oob_tbl.resize(32u, uint8_t{'B'});
    VJ_EXPECT(indexer.index_container(oob_tbl).status == vj::runtime::EffIdxStatus::OffsetOutOfBounds);

    // Invalid entry index extraction rejected
    vj::runtime::EffIdxIndexReport dummy{};
    VJ_EXPECT(!indexer.extract_chunk_raw(oob_tbl, dummy, 0u).ok);
}

} // namespace

int main() {
    test_synthetic_dat_eff_indexing_and_lzss_bridge();
    test_malformed_and_truncated_tables_rejected();

    std::cout << "test_eff_dat_resource_indexer: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
