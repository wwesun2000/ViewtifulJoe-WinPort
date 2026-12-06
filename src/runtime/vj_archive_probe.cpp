#include "vj_archive_probe.hpp"
#include "vj_capcom_audio_bank.hpp"
#include "vj_dat_eff_parser.hpp"
#include "vj_h4m_demux.hpp"
#include "vj_iso_reader.hpp"

#include <algorithm>
#include <cstring>
#include <span>

namespace vj::runtime {

namespace {

inline uint32_t read_be32_raw(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

} // namespace

const char* ArchiveProbe::format_name(ArchiveFormatKind kind) noexcept {
    switch (kind) {
        case ArchiveFormatKind::CloverDatTable:      return "clover_dat_table";
        case ArchiveFormatKind::TplTexture:          return "tpl_texture";
        case ArchiveFormatKind::LzsCompressed:       return "lzs_compressed";
        case ArchiveFormatKind::Yaz0Compressed:      return "yaz0_compressed";
        case ArchiveFormatKind::OpeningBanner:       return "opening_banner";
        case ArchiveFormatKind::H4mMovie:            return "h4m_movie";
        case ArchiveFormatKind::Gvfj08DatTwoSegment: return "gvfj08_dat_two_segment";
        case ArchiveFormatKind::CardTexRaw:          return "cardtex_raw_rgb5a3";
        case ArchiveFormatKind::EffSpriteBank:       return "eff_sprite_bank";
        case ArchiveFormatKind::BkrAudioBank:        return "bkr_audio_bank";
        case ArchiveFormatKind::BlkSeBank:           return "blk_se_bank";
        case ArchiveFormatKind::BinEntityPack:       return "gvfj08_bin_pack";
        case ArchiveFormatKind::Mt2MotionTable:      return "gvfj08_mt2_motion_table";
        default:                                     return "unknown";
    }
}

bool ArchiveProbe::parse_clover_dat(const uint8_t* data, size_t size, std::vector<DatSubEntry>& out_entries) {
    out_entries.clear();
    if (!data || size < 16u) return false;

    const uint32_t count = read_be32_raw(data);
    if (count == 0u || count > 4096u) return false;
    const size_t header_bytes = 4u + static_cast<size_t>(count) * 8u;
    if (header_bytes > size) return false;

    std::vector<uint32_t> offsets(count, 0);
    for (uint32_t i = 0; i < count; ++i) {
        offsets[i] = read_be32_raw(data + 4u + static_cast<size_t>(i) * 4u);
        if (offsets[i] > size) return false;
        if (i == 0u && offsets[i] < header_bytes && offsets[i] != 0u) return false;
    }

    const uint8_t* tags_base = data + 4u + static_cast<size_t>(count) * 4u;
    size_t printable = 0;
    for (size_t i = 0; i < static_cast<size_t>(count) * 4u; ++i) {
        const uint8_t b = tags_base[i];
        if (b == 0u || (b >= 0x20u && b <= 0x7Eu)) {
            ++printable;
        }
    }
    if (printable * 100u < static_cast<size_t>(count) * 4u * 85u) {
        return false;
    }

    std::vector<uint32_t> sorted_offs = offsets;
    sorted_offs.push_back(static_cast<uint32_t>(size));
    std::sort(sorted_offs.begin(), sorted_offs.end());
    sorted_offs.erase(std::unique(sorted_offs.begin(), sorted_offs.end()), sorted_offs.end());

    out_entries.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        DatSubEntry entry{};
        entry.index  = i;
        entry.offset = offsets[i];
        auto it = std::upper_bound(sorted_offs.begin(), sorted_offs.end(), offsets[i]);
        entry.size = (it != sorted_offs.end() && *it >= offsets[i]) ? (*it - offsets[i]) : 0u;
        const uint8_t* t = tags_base + static_cast<size_t>(i) * 4u;
        for (int k = 0; k < 4; ++k) {
            if (t[k] == 0u) break;
            if (t[k] >= 0x20u && t[k] <= 0x7Eu) entry.tag.push_back(static_cast<char>(t[k]));
        }
        out_entries.push_back(std::move(entry));
    }
    return true;
}

ArchiveProbeResult ArchiveProbe::probe_buffer(const uint8_t* data, size_t size) {
    ArchiveProbeResult res{};
    res.total_bytes = static_cast<uint32_t>(size);
    if (!data || size < 4u) {
        res.format_name = format_name(res.format);
        return res;
    }

    const std::span<const uint8_t> buf(data, size);
    const uint32_t w0 = read_be32_raw(data);

    if (size >= 16u && std::memcmp(data, "Yaz0", 4) == 0) {
        res.format = ArchiveFormatKind::Yaz0Compressed;
        res.declared_uncompressed_size = read_be32_raw(data + 4);
    } else if (w0 == vj::formats::kTplMagic) {
        res.format = ArchiveFormatKind::TplTexture;
        if (auto tpl = vj::formats::parse_tpl_metadata(buf); tpl.has_value()) {
            res.tpl_valid       = true;
            res.tpl_image_count = tpl->num_images;
            if (!tpl->images.empty()) {
                res.tpl_primary_width  = tpl->images[0].width;
                res.tpl_primary_height = tpl->images[0].height;
                res.tpl_primary_format = tpl->images[0].format;
                res.has_ci4_message_strip =
                    (tpl->images[0].format == static_cast<uint32_t>(vj::formats::GxTexFormat::CI4) &&
                     tpl->images[0].width == 44u && tpl->images[0].height == 368u);
            }
        }
    } else if (size >= 4u && (std::memcmp(data, "BNR1", 4) == 0 || std::memcmp(data, "BNR2", 4) == 0)) {
        res.format = ArchiveFormatKind::OpeningBanner;
    } else if (size >= 4u && std::memcmp(data, "HVQM", 4) == 0) {
        res.format = ArchiveFormatKind::H4mMovie;
        if (auto h4m = vj::media::parse_h4m_header(buf); h4m.has_value()) {
            res.tpl_primary_width  = h4m->width;
            res.tpl_primary_height = h4m->height;
        }
    } else if (vj::formats::is_raw_cardtex_blob(buf)) {
        res.format = ArchiveFormatKind::CardTexRaw;
        res.tpl_image_count    = 2u; // 96x32 Banner + 32x32 Icon
        res.tpl_primary_width  = 96u;
        res.tpl_primary_height = 32u;
        res.tpl_primary_format = static_cast<uint32_t>(vj::formats::GxTexFormat::RGB5A3);
    } else if (auto dat = vj::formats::parse_gvfj08_dat(buf); dat.has_value()) {
        res.format = ArchiveFormatKind::Gvfj08DatTwoSegment;
        res.declared_uncompressed_size = dat->outer.total_file_size;
        res.mram_segment_size = dat->outer.mram_segment_size;
        res.mram_entry_count  = dat->inner_mram_count;
        res.aram_segment_size = dat->outer.aram_segment_size;
        res.aram_entry_count  = dat->inner_aram_count;
        res.entries.reserve(dat->slots.size());
        for (const auto& s : dat->slots) {
            DatSubEntry e{};
            e.index  = s.index;
            e.offset = s.file_offset;
            e.size   = s.size;
            e.tag    = s.is_aram ? "ARAM" : "MRAM";
            res.entries.push_back(std::move(e));
        }
    } else if (auto eff = vj::formats::parse_eff_bank(buf); eff.has_value()) {
        res.format = ArchiveFormatKind::EffSpriteBank;
        res.eff_entry_count = static_cast<uint32_t>(eff->entries.size());
        res.entries.reserve(eff->entries.size());
        for (const auto& ee : eff->entries) {
            DatSubEntry sub{};
            sub.index  = ee.sprite_id;
            sub.offset = ee.tpl_offset;
            sub.size   = ee.tpl.has_value() && !ee.tpl->images.empty() ? ee.tpl->images[0].data_bytes : 0u;
            sub.tag    = "EFF";
            if (ee.tpl.has_value() && !ee.tpl->images.empty()) {
                const auto& im = ee.tpl->images[0];
                if (res.tpl_image_count == 0u) {
                    res.tpl_primary_width  = im.width;
                    res.tpl_primary_height = im.height;
                    res.tpl_primary_format = im.format;
                }
                res.tpl_image_count += ee.tpl->num_images;
                if (im.format == static_cast<uint32_t>(vj::formats::GxTexFormat::CI4) &&
                    im.width == 44u && im.height == 368u) {
                    res.has_ci4_message_strip = true;
                }
            }
            res.entries.push_back(std::move(sub));
        }
    } else if (auto binp = vj::formats::parse_gvfj08_bin_pack(buf); binp.has_value()) {
        res.format          = ArchiveFormatKind::BinEntityPack;
        res.bin_entry_count = binp->entry_count;
        res.entries.reserve(binp->entries.size());
        for (const auto& be : binp->entries) {
            res.entries.push_back(DatSubEntry{be.index, be.offset, be.size, "BIN"});
        }
    } else if (auto bkr = vj::audio::parse_bkr_bank(buf); bkr.has_value()) {
        res.format = ArchiveFormatKind::BkrAudioBank;
        res.entries.reserve(bkr->entries.size());
        for (uint32_t i = 0u; i < static_cast<uint32_t>(bkr->entries.size()); ++i) {
            DatSubEntry sub{};
            sub.index = i;
            sub.size  = bkr->entries[i].stream_bytes;
            sub.tag   = "BKR";
            res.entries.push_back(std::move(sub));
        }
    } else if (auto blk = vj::audio::parse_blk_bank(buf); blk.has_value()) {
        res.format = ArchiveFormatKind::BlkSeBank;
        res.entries.reserve(blk->waves.size());
        for (uint32_t i = 0u; i < static_cast<uint32_t>(blk->waves.size()); ++i) {
            DatSubEntry sub{};
            sub.index  = i;
            sub.offset = blk->waves[i].pcm_byte_offset();
            sub.size   = blk->waves[i].pcm_byte_length();
            sub.tag    = "BLK";
            res.entries.push_back(std::move(sub));
        }
    } else if (parse_clover_dat(data, size, res.entries)) {
        res.format = ArchiveFormatKind::CloverDatTable;
    } else if (auto mt2 = vj::formats::parse_gvfj08_mt2_table(buf); mt2.has_value()) {
        res.format           = ArchiveFormatKind::Mt2MotionTable;
        res.mt2_motion_count = mt2->motion_count;
        res.entries.reserve(mt2->motions.size());
        for (const auto& me : mt2->motions) {
            res.entries.push_back(DatSubEntry{me.index, me.data_offset, me.data_size, "MT2"});
        }
    } else if (size >= 16u) {
        const uint32_t w1 = read_be32_raw(data + 4);
        const uint32_t w2 = read_be32_raw(data + 8);
        // Guard against misclassifying uncompressed two-segment .dat headers (where w0 == size)
        if (w0 != static_cast<uint32_t>(size) && w2 == 0u &&
            w0 >= 16u && w0 <= 0x02000000u && w1 >= 1u && (12u + static_cast<size_t>(w1)) < size) {
            res.format = ArchiveFormatKind::LzsCompressed;
            res.declared_uncompressed_size = w0;
        }
    }

    // Text density heuristics over up to first 64 KB
    const size_t scan_len = (std::min)(size, static_cast<size_t>(65536u));
    size_t run = 0;
    for (size_t i = 0; i < scan_len; ++i) {
        const uint8_t c = data[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == ' ' || c == ',' || c == '.' || c == '!' || c == '?' || c == '-' || c == ':') {
            ++run;
        } else {
            if (run >= 8u) res.ascii_run_count += 1u;
            run = 0;
        }
    }
    if (run >= 8u) res.ascii_run_count += 1u;

    for (size_t i = 0; i + 1u < scan_len; ) {
        const uint8_t b0 = data[i];
        const uint8_t b1 = data[i + 1u];
        const bool lead  = (b0 >= 0x81u && b0 <= 0x9Fu) || (b0 >= 0xE0u && b0 <= 0xEFu);
        const bool trail = (b1 >= 0x40u && b1 <= 0x7Eu) || (b1 >= 0x80u && b1 <= 0xFCu);
        if (lead && trail) {
            res.shift_jis_pair_count += 1u;
            i += 2u;
        } else {
            i += 1u;
        }
    }

    res.format_name = format_name(res.format);
    return res;
}

ArchiveProbeResult ArchiveProbe::probe_fst_asset(
    const IsoStreamReader& iso,
    const std::string& fst_path,
    size_t max_bytes
) {
    ArchiveProbeResult empty_res{};
    empty_res.format_name = format_name(ArchiveFormatKind::Unknown);
    if (!iso.is_open() || fst_path.empty()) {
        return empty_res;
    }
    const int32_t entrynum = iso.find_entrynum(fst_path);
    if (entrynum < 0) {
        return empty_res;
    }
    const IsoFileEntry* fe = iso.get_file_by_entrynum(entrynum);
    if (!fe || fe->size_bytes == 0u) {
        return empty_res;
    }
    const size_t read_len = (std::min)(static_cast<size_t>(fe->size_bytes), max_bytes);
    const std::vector<uint8_t> buf = iso.read_file_slice(entrynum, 0u, static_cast<uint32_t>(read_len));
    if (buf.empty()) {
        return empty_res;
    }
    ArchiveProbeResult res = probe_buffer(buf.data(), buf.size());
    res.total_bytes = fe->size_bytes;
    return res;
}

std::vector<uint8_t> ArchiveProbe::lzs_decode(const uint8_t* src, size_t src_len) {
    if (!src || src_len < 13u) return {};
    const uint32_t decomp_size    = read_be32_raw(src);
    const uint32_t bitstream_size = read_be32_raw(src + 4);
    if (12u + static_cast<size_t>(bitstream_size) > src_len || decomp_size > 0x02000000u) {
        return {};
    }

    std::vector<uint8_t> out;
    out.reserve(decomp_size);

    size_t bit_ptr  = 12u;
    size_t data_ptr = 12u + static_cast<size_t>(bitstream_size);
    uint8_t cur_bits = src[bit_ptr];
    int bit_idx = 7;

    auto get_bit = [&]() -> int {
        int b = 0;
        if (bit_idx == 0) {
            b = static_cast<int>(cur_bits & 1u);
            bit_idx = 7;
            ++bit_ptr;
            cur_bits = (bit_ptr < src_len) ? src[bit_ptr] : 0u;
        } else {
            b = static_cast<int>((cur_bits >> bit_idx) & 1u);
            --bit_idx;
        }
        return b;
    };

    while (out.size() < decomp_size && data_ptr < src_len) {
        if (get_bit() == 1) {
            out.push_back(src[data_ptr++]);
        } else {
            int32_t neg_offset = 0;
            uint32_t match_len = 0;
            if (get_bit() == 1) {
                if (data_ptr + 1u >= src_len) break;
                const uint8_t b0 = src[data_ptr];
                const uint8_t b1 = src[data_ptr + 1u];
                data_ptr += 2u;
                const uint32_t off13 = ((static_cast<uint32_t>(b0) << 5) & 0x1FE0u) | (static_cast<uint32_t>(b1) >> 3);
                neg_offset = static_cast<int32_t>(off13 | 0xFFFFE000u);
                uint32_t len3 = b1 & 7u;
                if (len3 != 0u) {
                    match_len = len3 + 2u;
                } else {
                    if (data_ptr >= src_len) break;
                    const uint8_t ext_len = src[data_ptr++];
                    if (ext_len == 0u) break;
                    match_len = static_cast<uint32_t>(ext_len) + 9u;
                }
            } else {
                const int bit_c = get_bit();
                const int bit_d = get_bit();
                if (data_ptr >= src_len) break;
                const uint8_t off8 = src[data_ptr++];
                neg_offset = static_cast<int32_t>(static_cast<uint32_t>(off8) | 0xFFFFFF00u);
                match_len = static_cast<uint32_t>((bit_c << 1) | bit_d) + 2u;
            }

            int64_t copy_pos = static_cast<int64_t>(out.size()) + neg_offset;
            for (uint32_t k = 0; k < match_len && out.size() < decomp_size; ++k) {
                if (copy_pos >= 0 && static_cast<size_t>(copy_pos) < out.size()) {
                    out.push_back(out[static_cast<size_t>(copy_pos)]);
                } else {
                    out.push_back(0u);
                }
                ++copy_pos;
            }
        }
    }
    return out;
}

std::vector<uint8_t> ArchiveProbe::lzs_encode_literal(const uint8_t* raw, size_t raw_len) {
    std::vector<uint8_t> bits_buf;
    std::vector<uint8_t> data_buf;
    uint8_t cur_byte = 0;
    int bit_idx = 7;

    auto put_bit = [&](int b) {
        if (b != 0) cur_byte = static_cast<uint8_t>(cur_byte | (1u << bit_idx));
        if (bit_idx == 0) {
            bits_buf.push_back(cur_byte);
            cur_byte = 0;
            bit_idx = 7;
        } else {
            --bit_idx;
        }
    };

    for (size_t i = 0; i < raw_len; ++i) {
        put_bit(1);
        data_buf.push_back(raw[i]);
    }
    // End marker (0, 1, 0x00, 0x00, 0x00)
    put_bit(0);
    put_bit(1);
    data_buf.push_back(0u);
    data_buf.push_back(0u);
    data_buf.push_back(0u);
    if (bit_idx != 7) {
        bits_buf.push_back(cur_byte);
    }

    const uint32_t dec_sz = static_cast<uint32_t>(raw_len);
    const uint32_t bit_sz = static_cast<uint32_t>(bits_buf.size());
    std::vector<uint8_t> packet(12u + bits_buf.size() + data_buf.size(), 0u);
    packet[0] = static_cast<uint8_t>((dec_sz >> 24) & 0xFFu);
    packet[1] = static_cast<uint8_t>((dec_sz >> 16) & 0xFFu);
    packet[2] = static_cast<uint8_t>((dec_sz >> 8) & 0xFFu);
    packet[3] = static_cast<uint8_t>(dec_sz & 0xFFu);
    packet[4] = static_cast<uint8_t>((bit_sz >> 24) & 0xFFu);
    packet[5] = static_cast<uint8_t>((bit_sz >> 16) & 0xFFu);
    packet[6] = static_cast<uint8_t>((bit_sz >> 8) & 0xFFu);
    packet[7] = static_cast<uint8_t>(bit_sz & 0xFFu);
    if (!bits_buf.empty()) std::memcpy(packet.data() + 12u, bits_buf.data(), bits_buf.size());
    if (!data_buf.empty()) std::memcpy(packet.data() + 12u + bits_buf.size(), data_buf.data(), data_buf.size());
    return packet;
}

std::vector<uint8_t> ArchiveProbe::yaz0_decode(const uint8_t* src, size_t src_len) {
    if (!src || src_len < 16u || std::memcmp(src, "Yaz0", 4) != 0) return {};
    const uint32_t decomp_size = read_be32_raw(src + 4);
    if (decomp_size > 0x04000000u) return {};

    std::vector<uint8_t> out;
    out.reserve(decomp_size);

    size_t sp = 16u;
    uint8_t code_byte = 0;
    uint32_t valid_bits = 0;

    while (out.size() < decomp_size && sp < src_len) {
        if (valid_bits == 0u) {
            code_byte = src[sp++];
            valid_bits = 8u;
            if (sp >= src_len) break;
        }
        if ((code_byte & 0x80u) != 0u) {
            out.push_back(src[sp++]);
        } else {
            if (sp + 1u >= src_len) break;
            const uint8_t b1 = src[sp++];
            const uint8_t b2 = src[sp++];
            const uint32_t dist = ((static_cast<uint32_t>(b1 & 0x0Fu) << 8) | static_cast<uint32_t>(b2)) + 1u;
            uint32_t count = static_cast<uint32_t>(b1 >> 4);
            if (count == 0u) {
                if (sp >= src_len) break;
                count = static_cast<uint32_t>(src[sp++]) + 0x12u;
            } else {
                count += 2u;
            }
            for (uint32_t k = 0; k < count && out.size() < decomp_size; ++k) {
                if (dist <= out.size()) {
                    out.push_back(out[out.size() - dist]);
                } else {
                    out.push_back(0u);
                }
            }
        }
        code_byte = static_cast<uint8_t>(code_byte << 1);
        --valid_bits;
    }
    return out;
}

} // namespace vj::runtime
