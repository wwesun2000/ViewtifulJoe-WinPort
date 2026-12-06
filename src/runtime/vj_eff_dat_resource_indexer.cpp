#include "vj_eff_dat_resource_indexer.hpp"

#include <algorithm>
#include <utility>

namespace vj::runtime {

void VjEffDatResourceIndexer::set_lzss_decoder_bridge(EffIdxLzssDecoderFn fn) {
    lzss_bridge_ = std::move(fn);
}

uint32_t VjEffDatResourceIndexer::read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

bool VjEffDatResourceIndexer::is_valid_fourcc_byte(uint8_t b) noexcept {
    return (b >= 0x20u && b <= 0x7Eu) || b == 0x00u;
}

bool VjEffDatResourceIndexer::is_sjis_lead(uint8_t b) noexcept {
    return (b >= 0x81u && b <= 0x9Fu) || (b >= 0xE0u && b <= 0xEFu);
}

bool VjEffDatResourceIndexer::is_sjis_trail(uint8_t b) noexcept {
    return (b >= 0x40u && b <= 0x7Eu) || (b >= 0x80u && b <= 0xFCu);
}

bool VjEffDatResourceIndexer::is_lzss10_header(std::span<const uint8_t> data) noexcept {
    if (data.size() < 4u || data[0] != kEffIdxLzss10MagicByte) {
        return false;
    }
    const uint32_t unpacked_size =
        static_cast<uint32_t>(data[1]) |
        (static_cast<uint32_t>(data[2]) << 8u) |
        (static_cast<uint32_t>(data[3]) << 16u);
    return unpacked_size > 0u;
}

EffIdxIndexReport VjEffDatResourceIndexer::index_container(
    std::span<const uint8_t> buffer,
    uint32_t required_alignment
) const {
    EffIdxIndexReport rep{};
    if (buffer.empty()) {
        rep.status        = EffIdxStatus::EmptyBuffer;
        rep.error_message = "Input container buffer is empty";
        return rep;
    }
    if (buffer.size() < 4u) {
        rep.status        = EffIdxStatus::TruncatedHeader;
        rep.error_message = "Container buffer smaller than 4-byte entry count header";
        return rep;
    }

    const uint32_t count = read_be32(buffer.data());
    if (count == 0u || count > kEffIdxMaxEntries) {
        rep.status        = EffIdxStatus::InvalidEntryCount;
        rep.error_message = "Entry count is zero or exceeds clean-room safety cap";
        return rep;
    }

    // Header layout: u32 count + count * u32 offsets + count * 4-byte FourCC tags
    const uint64_t table_size64 = 4ull + static_cast<uint64_t>(count) * 8ull;
    if (table_size64 > static_cast<uint64_t>(buffer.size())) {
        rep.status        = EffIdxStatus::TruncatedTable;
        rep.error_message = "Container buffer truncated inside offset/tag table";
        return rep;
    }

    const uint32_t table_bytes = static_cast<uint32_t>(table_size64);
    const size_t   tags_base   = 4u + static_cast<size_t>(count) * 4u;

    std::vector<uint32_t> offsets(count, 0u);
    for (uint32_t i = 0u; i < count; ++i) {
        const uint32_t off = read_be32(&buffer[4u + static_cast<size_t>(i) * 4u]);
        if (off < table_bytes || static_cast<size_t>(off) > buffer.size()) {
            rep.status        = EffIdxStatus::OffsetOutOfBounds;
            rep.error_message = "Sub-entry offset falls outside valid payload range";
            return rep;
        }
        if (i > 0u && off < offsets[i - 1u]) {
            rep.status        = EffIdxStatus::NonMonotonicOffsets;
            rep.error_message = "Sub-entry offsets are not monotonically non-decreasing";
            return rep;
        }
        offsets[i] = off;
    }

    rep.entries.reserve(count);
    bool has_eff_tag = false;
    uint32_t align_warnings = 0u;

    for (uint32_t i = 0u; i < count; ++i) {
        EffIdxChunkEntry e{};
        e.index  = i;
        e.offset = offsets[i];
        const uint32_t next_off = (i + 1u < count) ? offsets[i + 1u] : static_cast<uint32_t>(buffer.size());
        e.length = next_off - e.offset;
        e.aligned_32 = ((e.offset % 32u) == 0u);

        if (required_alignment > 1u && (e.offset % required_alignment) != 0u) {
            ++align_warnings;
        }

        const size_t tag_off = tags_base + static_cast<size_t>(i) * 4u;
        for (size_t k = 0u; k < 4u; ++k) {
            const uint8_t b = buffer[tag_off + k];
            e.fourcc[k] = is_valid_fourcc_byte(b) ? static_cast<char>(b) : '?';
        }
        e.fourcc[4] = '\0';

        if (e.fourcc[0] == 'E' && e.fourcc[1] == 'F' && e.fourcc[2] == 'F') {
            has_eff_tag = true;
        }

        if (e.length >= 4u) {
            const auto slice = buffer.subspan(e.offset, e.length);
            e.is_lzss10 = is_lzss10_header(slice);
        }

        rep.entries.push_back(e);
    }

    rep.ok                 = true;
    rep.status             = EffIdxStatus::Ok;
    rep.container_kind     = has_eff_tag ? EffIdxContainerKind::EffArchive : EffIdxContainerKind::DatTable;
    rep.entry_count        = count;
    rep.table_bytes        = table_bytes;
    rep.alignment_warnings = align_warnings;
    return rep;
}

EffIdxExtractResult VjEffDatResourceIndexer::extract_chunk_raw(
    std::span<const uint8_t> buffer,
    const EffIdxIndexReport& report,
    uint32_t entry_index
) const {
    EffIdxExtractResult res{};
    if (!report.ok || entry_index >= report.entries.size()) {
        res.status        = EffIdxStatus::InvalidEntryIndex;
        res.error_message = "Entry index out of range or index report invalid";
        return res;
    }
    const auto& e = report.entries[entry_index];
    if (static_cast<size_t>(e.offset) + static_cast<size_t>(e.length) > buffer.size()) {
        res.status        = EffIdxStatus::OffsetOutOfBounds;
        res.error_message = "Chunk slice exceeds buffer bounds";
        return res;
    }

    res.bytes.assign(
        buffer.begin() + static_cast<std::ptrdiff_t>(e.offset),
        buffer.begin() + static_cast<std::ptrdiff_t>(e.offset + e.length)
    );
    res.ok           = true;
    res.status       = EffIdxStatus::Ok;
    res.decompressed = false;
    return res;
}

EffIdxExtractResult VjEffDatResourceIndexer::extract_chunk_auto(
    std::span<const uint8_t> buffer,
    const EffIdxIndexReport& report,
    uint32_t entry_index,
    size_t max_output_bytes
) const {
    EffIdxExtractResult raw = extract_chunk_raw(buffer, report, entry_index);
    if (!raw.ok) {
        return raw;
    }

    const auto& e = report.entries[entry_index];
    if (!e.is_lzss10) {
        return raw;
    }

    std::vector<uint8_t> decoded;
    const bool ok = lzss_bridge_
                        ? lzss_bridge_(raw.bytes, max_output_bytes, decoded)
                        : decode_lzss10_clean(raw.bytes, max_output_bytes, decoded);
    if (!ok) {
        EffIdxExtractResult fail{};
        fail.status        = EffIdxStatus::DecompressionFailed;
        fail.error_message = "LZSS-0x10 decompression failed or exceeded output cap";
        return fail;
    }

    EffIdxExtractResult out{};
    out.ok           = true;
    out.status       = EffIdxStatus::Ok;
    out.decompressed = true;
    out.bytes        = std::move(decoded);
    return out;
}

std::vector<uint8_t> VjEffDatResourceIndexer::encode_lzss10_clean(std::span<const uint8_t> raw) {
    std::vector<uint8_t> out;
    const uint32_t sz = static_cast<uint32_t>(raw.size());
    out.push_back(kEffIdxLzss10MagicByte);
    out.push_back(static_cast<uint8_t>(sz & 0xFFu));
    out.push_back(static_cast<uint8_t>((sz >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((sz >> 16u) & 0xFFu));

    size_t pos = 0u;
    while (pos < raw.size()) {
        const size_t flag_idx = out.size();
        out.push_back(0u);
        uint8_t flags = 0u;

        for (uint8_t bit = 0u; bit < 8u && pos < raw.size(); ++bit) {
            size_t best_len  = 0u;
            size_t best_disp = 0u;
            const size_t win_start = (pos > 4096u) ? (pos - 4096u) : 0u;
            const size_t max_len   = std::min<size_t>(18u, raw.size() - pos);

            if (max_len >= 3u) {
                for (size_t cand = win_start; cand < pos; ++cand) {
                    size_t len = 0u;
                    while (len < max_len && raw[cand + len] == raw[pos + len]) {
                        ++len;
                    }
                    if (len >= 3u && len > best_len) {
                        best_len  = len;
                        best_disp = pos - cand;
                        if (best_len == max_len) {
                            break;
                        }
                    }
                }
            }

            if (best_len >= 3u) {
                flags = static_cast<uint8_t>(flags | static_cast<uint8_t>(0x80u >> bit));
                const uint16_t disp_m1 = static_cast<uint16_t>(best_disp - 1u);
                const uint16_t len_m3  = static_cast<uint16_t>(best_len - 3u);
                const uint8_t  b0      = static_cast<uint8_t>(((len_m3 & 0x0Fu) << 4u) | ((disp_m1 >> 8u) & 0x0Fu));
                const uint8_t  b1      = static_cast<uint8_t>(disp_m1 & 0xFFu);
                out.push_back(b0);
                out.push_back(b1);
                pos += best_len;
            } else {
                out.push_back(raw[pos]);
                ++pos;
            }
        }
        out[flag_idx] = flags;
    }

    return out;
}

bool VjEffDatResourceIndexer::decode_lzss10_clean(
    std::span<const uint8_t> encoded,
    size_t max_output_bytes,
    std::vector<uint8_t>& out_decoded
) {
    out_decoded.clear();
    if (encoded.size() < 4u || encoded[0] != kEffIdxLzss10MagicByte) {
        return false;
    }
    const size_t expected_size =
        static_cast<size_t>(encoded[1]) |
        (static_cast<size_t>(encoded[2]) << 8u) |
        (static_cast<size_t>(encoded[3]) << 16u);
    if (expected_size == 0u || expected_size > max_output_bytes) {
        return false;
    }

    out_decoded.reserve(expected_size);
    size_t in_pos = 4u;

    while (out_decoded.size() < expected_size) {
        if (in_pos >= encoded.size()) {
            out_decoded.clear();
            return false;
        }
        const uint8_t flags = encoded[in_pos++];
        for (uint8_t bit = 0u; bit < 8u && out_decoded.size() < expected_size; ++bit) {
            const bool compressed = ((flags & static_cast<uint8_t>(0x80u >> bit)) != 0u);
            if (!compressed) {
                if (in_pos >= encoded.size()) {
                    out_decoded.clear();
                    return false;
                }
                out_decoded.push_back(encoded[in_pos++]);
            } else {
                if (in_pos + 1u >= encoded.size()) {
                    out_decoded.clear();
                    return false;
                }
                const uint8_t  b0   = encoded[in_pos++];
                const uint8_t  b1   = encoded[in_pos++];
                const size_t   len  = static_cast<size_t>((b0 >> 4u) & 0x0Fu) + 3u;
                const size_t   disp = ((static_cast<size_t>(b0 & 0x0Fu) << 8u) | static_cast<size_t>(b1)) + 1u;
                if (disp == 0u || disp > out_decoded.size()) {
                    out_decoded.clear();
                    return false;
                }
                for (size_t k = 0u; k < len && out_decoded.size() < expected_size; ++k) {
                    const uint8_t byte_val = out_decoded[out_decoded.size() - disp];
                    out_decoded.push_back(byte_val);
                }
            }
        }
    }

    return out_decoded.size() == expected_size;
}

std::vector<EffIdxTextSlice> VjEffDatResourceIndexer::extract_sjis_text_slices(
    std::span<const uint8_t> chunk_bytes,
    uint32_t chunk_index,
    uint32_t min_slice_bytes
) {
    std::vector<EffIdxTextSlice> slices;
    size_t i = 0u;
    while (i < chunk_bytes.size()) {
        // Skip NUL padding
        if (chunk_bytes[i] == 0x00u) {
            ++i;
            continue;
        }

        const size_t start = i;
        bool has_ctrl      = false;
        bool valid_run     = true;

        while (i < chunk_bytes.size() && chunk_bytes[i] != 0x00u) {
            const uint8_t b = chunk_bytes[i];
            if (b >= 0x20u && b <= 0x7Eu) {
                ++i;
            } else if (b >= 0x01u && b <= 0x0Fu) {
                has_ctrl = true;
                ++i;
            } else if (is_sjis_lead(b) && (i + 1u < chunk_bytes.size()) && is_sjis_trail(chunk_bytes[i + 1u])) {
                i += 2u;
            } else {
                valid_run = false;
                break;
            }
        }

        const size_t len = i - start;
        if (valid_run && len >= static_cast<size_t>(min_slice_bytes)) {
            EffIdxTextSlice s{};
            s.chunk_index       = chunk_index;
            s.relative_offset   = static_cast<uint32_t>(start);
            s.byte_length       = static_cast<uint32_t>(len);
            s.has_control_codes = has_ctrl;
            s.raw_sjis_bytes.assign(
                chunk_bytes.begin() + static_cast<std::ptrdiff_t>(start),
                chunk_bytes.begin() + static_cast<std::ptrdiff_t>(i)
            );
            slices.push_back(std::move(s));
        }

        if (i == start) {
            ++i;
        }
    }
    return slices;
}

} // namespace vj::runtime
