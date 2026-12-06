#include "vj_archive_probe.hpp"
#include "vj_capcom_audio_bank.hpp"
#include "vj_dat_eff_parser.hpp"
#include "vj_h4m_demux.hpp"
#include "vj_iso_reader.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failures = 0;

void check_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check_true((expr), #expr, __LINE__)

void put_be16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
    buf[off + 0u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
}

void put_be32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    buf[off + 2u] = static_cast<uint8_t>((v >> 8u)  & 0xFFu);
    buf[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
}

std::vector<uint8_t> build_synthetic_tpl(uint16_t width, uint16_t height, uint32_t fmt) {
    // 12B TPL header + 8B table + 36B image header + tiled payload
    const uint32_t payload_bytes = vj::formats::gx_tiled_texture_bytes(width, height, fmt);
    const size_t total = 64u + payload_bytes;
    std::vector<uint8_t> tpl(total, 0u);
    put_be32(tpl, 0u, vj::formats::kTplMagic);
    put_be32(tpl, 4u, 1u);
    put_be32(tpl, 8u, 12u);
    put_be32(tpl, 12u, 20u); // image header offset
    put_be32(tpl, 16u, 0u);  // no palette

    put_be16(tpl, 20u, height);
    put_be16(tpl, 22u, width);
    put_be32(tpl, 24u, fmt);
    put_be32(tpl, 28u, 64u);
    return tpl;
}

void test_gvfj08_dat_and_cardtex_probe() {
    // Construct a synthetic GVFJ08 two-segment .dat (2 MRAM slots + 1 ARAM slot)
    // Outer header = 0x20 bytes; MRAM inner TOC = 8 + 3*8 = 32 bytes + 64B payloads = 96B; ARAM = 32B
    const uint32_t mram_sz = 96u;
    const uint32_t aram_sz = 32u;
    const uint32_t total_sz = 0x20u + mram_sz + aram_sz;
    std::vector<uint8_t> dat(total_sz, 0u);
    put_be32(dat, 0x00u, total_sz);
    put_be32(dat, 0x04u, 3u);
    put_be32(dat, 0x08u, mram_sz);
    put_be32(dat, 0x0Cu, 2u);
    put_be32(dat, 0x10u, aram_sz);
    put_be32(dat, 0x14u, 1u);

    // Inner TOC at 0x20
    put_be32(dat, 0x20u, 2u); // inner mram_count
    put_be32(dat, 0x24u, 1u); // inner aram_count
    // Slot 0 (MRAM): seg_off=32, size=32
    put_be32(dat, 0x28u, 32u); put_be32(dat, 0x2Cu, 32u);
    // Slot 1 (MRAM): seg_off=64, size=32
    put_be32(dat, 0x30u, 64u); put_be32(dat, 0x34u, 32u);
    // Slot 2 (ARAM): seg_off=0, size=32
    put_be32(dat, 0x38u, 0u);  put_be32(dat, 0x3Cu, 32u);

    const auto res = vj::runtime::ArchiveProbe::probe_buffer(dat.data(), dat.size());
    CHECK(res.format == vj::runtime::ArchiveFormatKind::Gvfj08DatTwoSegment);
    CHECK(res.mram_entry_count == 2u);
    CHECK(res.aram_entry_count == 1u);
    CHECK(res.mram_segment_size == mram_sz);
    CHECK(res.aram_segment_size == aram_sz);
    CHECK(res.entries.size() == 3u);
    if (res.entries.size() == 3u) {
        CHECK(res.entries[0].tag == "MRAM" && res.entries[0].offset == 0x20u + 32u);
        CHECK(res.entries[2].tag == "ARAM" && res.entries[2].offset == 0x20u + mram_sz);
    }

    // Synthetic raw cardtex.dat (8192 bytes RGB5A3 Banner + Icon)
    std::vector<uint8_t> cardtex(vj::formats::kCardTexTotalBytes, 0xABu);
    const auto ct_res = vj::runtime::ArchiveProbe::probe_buffer(cardtex.data(), cardtex.size());
    CHECK(ct_res.format == vj::runtime::ArchiveFormatKind::CardTexRaw);
    CHECK(ct_res.tpl_primary_width == 96u);
    CHECK(ct_res.tpl_primary_height == 32u);
}

void test_eff_mes_strip_and_tpl_math() {
    // Verify exact GX tiled texture byte sizes
    CHECK(vj::formats::gx_tiled_texture_bytes(44u, 368u, static_cast<uint32_t>(vj::formats::GxTexFormat::CI4)) == 6u * 46u * 32u);
    CHECK(vj::formats::gx_tiled_texture_bytes(96u, 32u, static_cast<uint32_t>(vj::formats::GxTexFormat::RGB5A3)) == 24u * 8u * 32u);

    // Build synthetic *mes.eff with 1 sprite entry pointing to a 44x368 CI4 TPL
    const auto tpl = build_synthetic_tpl(44u, 368u, static_cast<uint32_t>(vj::formats::GxTexFormat::CI4));
    const uint32_t meta_off = 32u;
    const uint32_t tpl_off  = 48u;
    std::vector<uint8_t> eff(tpl_off + tpl.size(), 0u);
    // Entry 0 (16 bytes)
    put_be16(eff, 0u, 0u);        // sprite_id
    put_be32(eff, 4u, tpl_off);   // tpl_offset
    put_be32(eff, 8u, meta_off);  // meta_offset
    // Terminator at +16
    put_be16(eff, 16u, 0xFFFFu);
    // Meta at +32
    put_be16(eff, meta_off + 0u, 44u);
    put_be16(eff, meta_off + 2u, 368u);
    std::memcpy(eff.data() + tpl_off, tpl.data(), tpl.size());

    const auto res = vj::runtime::ArchiveProbe::probe_buffer(eff.data(), eff.size());
    CHECK(res.format == vj::runtime::ArchiveFormatKind::EffSpriteBank);
    CHECK(res.eff_entry_count == 1u);
    CHECK(res.has_ci4_message_strip == true);
    CHECK(res.tpl_primary_width == 44u && res.tpl_primary_height == 368u);
}

void test_h4m_gop_demux_audio_video() {
    // Construct synthetic HVQM4 1.5 movie with 1 GOP containing 1 Video I-frame + 1 Audio PCM16 chunk
    const uint32_t hdr_sz = 0x44u;
    const std::vector<uint8_t> video_payload = {0xAAu, 0xBBu, 0xCCu, 0xDDu};
    const std::vector<uint8_t> audio_payload = {0x01u, 0x00u, 0x02u, 0x00u}; // 2 PCM16 samples
    const uint32_t gop_body_sz = (8u + static_cast<uint32_t>(audio_payload.size())) +
                                 (8u + static_cast<uint32_t>(video_payload.size()));
    const uint32_t total_sz = hdr_sz + 20u + gop_body_sz;

    std::vector<uint8_t> h4m(total_sz, 0u);
    std::memcpy(h4m.data(), "HVQM4 1.5\0\0\0\0\0\0\0", 16u);
    put_be32(h4m, 0x10u, hdr_sz);
    put_be32(h4m, 0x14u, 20u + gop_body_sz);
    put_be32(h4m, 0x18u, 1u); // gop_count
    put_be32(h4m, 0x1Cu, 1u); // video_frames
    put_be32(h4m, 0x20u, 1u); // audio_frames
    put_be32(h4m, 0x24u, 33367u);
    put_be16(h4m, 0x34u, 512u);
    put_be16(h4m, 0x36u, 448u);
    h4m[0x3Cu] = 1u; // mono
    h4m[0x3Du] = 16u;
    h4m[0x3Eu] = vj::media::kH4mAudioPcm16;
    h4m[0x3Fu] = 1u;
    put_be32(h4m, 0x40u, 32000u);

    // GOP header (20 bytes at 0x44)
    put_be32(h4m, 0x44u + 0u,  0u);
    put_be32(h4m, 0x44u + 4u,  gop_body_sz);
    put_be32(h4m, 0x44u + 8u,  1u);
    put_be32(h4m, 0x44u + 12u, 1u);
    put_be32(h4m, 0x44u + 16u, 0u);

    size_t pos = 0x44u + 20u;
    // Chunk 0: Audio
    put_be16(h4m, pos + 0u, vj::media::kH4mChunkAudio);
    put_be16(h4m, pos + 2u, 0u);
    put_be32(h4m, pos + 4u, static_cast<uint32_t>(audio_payload.size()));
    std::memcpy(h4m.data() + pos + 8u, audio_payload.data(), audio_payload.size());
    pos += 8u + audio_payload.size();

    // Chunk 1: Video I-frame
    put_be16(h4m, pos + 0u, vj::media::kH4mChunkVideo);
    put_be16(h4m, pos + 2u, vj::media::kH4mVideoIFrame);
    put_be32(h4m, pos + 4u, static_cast<uint32_t>(video_payload.size()));
    std::memcpy(h4m.data() + pos + 8u, video_payload.data(), video_payload.size());

    const auto probe = vj::runtime::ArchiveProbe::probe_buffer(h4m.data(), h4m.size());
    CHECK(probe.format == vj::runtime::ArchiveFormatKind::H4mMovie);
    CHECK(probe.tpl_primary_width == 512u && probe.tpl_primary_height == 448u);

    const auto demux = vj::media::demux_h4m_stream(h4m);
    CHECK(demux.has_value());
    if (demux.has_value()) {
        CHECK(demux->gops.size() == 1u);
        CHECK(demux->video_chunk_count == 1u);
        CHECK(demux->audio_chunk_count == 1u);
        CHECK(demux->trailing_bytes == 0u);
    }
}

void test_bkr_blk_and_dsp_adpcm_stepper() {
    // 1. Synthetic .bkr bank (header 16B + 4B dir + 128B entry = 148B -> >= 0xA0)
    std::vector<uint8_t> bkr(0xA0u, 0u);
    put_be32(bkr, 0x00u, 1u);    // entry_count
    put_be32(bkr, 0x04u, 0x10u); // table_base
    put_be32(bkr, 0x08u, 0x90u); // table_size
    put_be32(bkr, 0x10u, 4u);    // dir[0] rel offset -> 0x14
    put_be32(bkr, 0x14u + 0x00u, 5u);
    put_be32(bkr, 0x14u + 0x04u, 1024u);
    put_be32(bkr, 0x14u + 0x08u, 1792u);
    put_be32(bkr, 0x14u + 0x0Cu, 32000u);
    put_be32(bkr, 0x14u + 0x10u, 2u);

    const auto bkr_probe = vj::runtime::ArchiveProbe::probe_buffer(bkr.data(), bkr.size());
    CHECK(bkr_probe.format == vj::runtime::ArchiveFormatKind::BkrAudioBank);
    CHECK(bkr_probe.entries.size() == 1u && bkr_probe.entries[0].size == 1024u);

    // 2. Synthetic .blk SE bank (outer 0x10 + bank_base 0x10..0x90)
    std::vector<uint8_t> blk(0x10u + 0x20u + 16u + 0x2Eu, 0u);
    put_be32(blk, 0x00u, 1u);
    put_be32(blk, 0x04u, 0x10u);
    put_be32(blk, 0x08u, static_cast<uint32_t>(blk.size() - 0x10u));
    put_be32(blk, 0x10u + 0x00u, 1u);    // program_count
    put_be32(blk, 0x10u + 0x10u, 0x20u); // wave_rel -> 0x30
    put_be32(blk, 0x10u + 0x14u, 0x30u); // coef_rel -> 0x40
    // Wave 0 at 0x30
    put_be32(blk, 0x30u + 0x00u, 32000u);
    put_be32(blk, 0x30u + 0x04u, 2u);   // nibble offset 2 -> byte 1
    put_be32(blk, 0x30u + 0x08u, 14u);  // 14 samples -> 8 bytes
    put_be16(blk, 0x30u + 0x0Cu, 0u);

    const auto blk_probe = vj::runtime::ArchiveProbe::probe_buffer(blk.data(), blk.size());
    CHECK(blk_probe.format == vj::runtime::ArchiveFormatKind::BlkSeBank);
    CHECK(blk_probe.entries.size() == 1u && blk_probe.entries[0].size == 8u);

    // 3. Hardware-accurate 8-byte GC DSP-ADPCM frame + 16.16 resampler stepper
    const std::array<uint8_t, 8> adpcm_frame = {0x02u, 0x12u, 0x34u, 0x56u, 0x78u, 0x9Au, 0xBCu, 0xDEu};
    CHECK(vj::audio::validate_raw_dsp_adpcm_stream(adpcm_frame));

    vj::audio::DspAdpcmDecoder dec{};
    std::array<int16_t, 14> decoded14{};
    dec.decode_frame_8b(adpcm_frame.data(), decoded14);
    CHECK(decoded14[0] == 4 && decoded14[1] == 8); // nibbles 1, 2 with scale = 1<<2 = 4

    vj::audio::AxAdpcmVoiceStepper stepper{};
    stepper.cursor_nibbles = 0u;
    stepper.end_nibbles    = 15u;
    stepper.running        = true;
    stepper.src_ratio      = 0x00010000u; // 1.0x (32kHz)
    const int16_t s0 = stepper.step_resampled(adpcm_frame);
    const int16_t s1 = stepper.step_resampled(adpcm_frame);
    CHECK(s0 == 4 && s1 == 8);
}

void test_bin_mt2_and_hardened_tpl_validation() {
    // 1. Valid synthetic .bin (5 entries matching /pld/pl01.bin 32-byte aligned offset table)
    std::vector<uint8_t> bin(0x200u, 0u);
    put_be32(bin, 0x00u, 5u);
    put_be32(bin, 0x04u, 0x020u);
    put_be32(bin, 0x08u, 0x060u);
    put_be32(bin, 0x0Cu, 0x0A0u);
    put_be32(bin, 0x10u, 0x100u);
    put_be32(bin, 0x14u, 0x180u);

    const auto bin_res = vj::runtime::ArchiveProbe::probe_buffer(bin.data(), bin.size());
    CHECK(bin_res.format == vj::runtime::ArchiveFormatKind::BinEntityPack);
    CHECK(bin_res.bin_entry_count == 5u && bin_res.entries.size() == 5u);
    if (bin_res.entries.size() == 5u) {
        CHECK(bin_res.entries[0].offset == 0x20u && bin_res.entries[0].size == 0x40u);
        CHECK(bin_res.entries[4].offset == 0x180u && bin_res.entries[4].size == 0x80u);
    }

    // Corrupted .bin (unaligned / out-of-bounds offset) must be safely rejected
    std::vector<uint8_t> bad_bin = bin;
    put_be32(bad_bin, 0x08u, 0x063u); // non-32B aligned
    CHECK(!vj::formats::parse_gvfj08_bin_pack(bad_bin).has_value());

    // 2. Valid synthetic .mt2 (3 motions matching /pld/pl00.mt2 8-byte descriptor layout)
    std::vector<uint8_t> mt2(0x100u, 0u);
    put_be32(mt2, 0x00u, 3u);
    put_be16(mt2, 0x04u, 0x0046u); put_be16(mt2, 0x06u, 0x00D3u); put_be32(mt2, 0x08u, 0x0040u);
    put_be16(mt2, 0x0Cu, 0x0046u); put_be16(mt2, 0x0Eu, 0x00F6u); put_be32(mt2, 0x10u, 0x0080u);
    put_be16(mt2, 0x14u, 0x0028u); put_be16(mt2, 0x16u, 0x0119u); put_be32(mt2, 0x18u, 0x00C0u);

    const auto mt2_res = vj::runtime::ArchiveProbe::probe_buffer(mt2.data(), mt2.size());
    CHECK(mt2_res.format == vj::runtime::ArchiveFormatKind::Mt2MotionTable);
    CHECK(mt2_res.mt2_motion_count == 3u && mt2_res.entries.size() == 3u);
    if (mt2_res.entries.size() == 3u) {
        CHECK(mt2_res.entries[0].offset == 0x40u && mt2_res.entries[0].size == 0x40u);
        CHECK(mt2_res.entries[2].offset == 0xC0u && mt2_res.entries[2].size == 0x40u);
    }

    // Corrupted .mt2 (out-of-bounds offset) must be safely rejected
    std::vector<uint8_t> bad_mt2 = mt2;
    put_be32(bad_mt2, 0x18u, 0x9999u);
    CHECK(!vj::formats::parse_gvfj08_mt2_table(bad_mt2).has_value());

    // 3. Hardened TPL validation: valid paletted CI8 vs invalid palette format & oversized dimensions
    std::vector<uint8_t> pal_tpl(128u + 32u, 0u);
    put_be32(pal_tpl, 0u, vj::formats::kTplMagic);
    put_be32(pal_tpl, 4u, 1u);
    put_be32(pal_tpl, 8u, 12u);
    put_be32(pal_tpl, 12u, 20u); // img_off
    put_be32(pal_tpl, 16u, 60u); // pal_off
    put_be16(pal_tpl, 20u, 4u);  // height
    put_be16(pal_tpl, 22u, 8u);  // width
    put_be32(pal_tpl, 24u, static_cast<uint32_t>(vj::formats::GxTexFormat::CI8));
    put_be32(pal_tpl, 28u, 128u);
    put_be16(pal_tpl, 60u, 16u);
    put_be32(pal_tpl, 64u, 2u);
    put_be32(pal_tpl, 68u, 80u);
    const auto valid_tpl_probe = vj::runtime::ArchiveProbe::probe_buffer(pal_tpl.data(), pal_tpl.size());
    CHECK(valid_tpl_probe.format == vj::runtime::ArchiveFormatKind::TplTexture && valid_tpl_probe.tpl_valid);

    // Invalid palette format (9) -> rejected
    std::vector<uint8_t> bad_pal_tpl = pal_tpl;
    put_be32(bad_pal_tpl, 64u, 9u);
    CHECK(!vj::formats::parse_tpl_metadata(bad_pal_tpl).has_value());

    // Oversized width (> 1024) -> rejected
    std::vector<uint8_t> bad_dim_tpl = pal_tpl;
    put_be16(bad_dim_tpl, 22u, 2048u);
    CHECK(!vj::formats::parse_tpl_metadata(bad_dim_tpl).has_value());
}

void test_malformed_dat_eff_boundaries() {
    // 1. Truncated .dat header (< 0x28 bytes)
    std::vector<uint8_t> tiny_dat(0x20u, 0u);
    put_be32(tiny_dat, 0x00u, 0x20u);
    CHECK(!vj::formats::parse_gvfj08_dat(tiny_dat).has_value());

    // Build a baseline valid .dat to mutate for boundary attack tests
    const uint32_t mram_sz  = 64u;
    const uint32_t aram_sz  = 32u;
    const uint32_t total_sz = 0x20u + mram_sz + aram_sz;
    std::vector<uint8_t> base_dat(total_sz, 0u);
    put_be32(base_dat, 0x00u, total_sz);
    put_be32(base_dat, 0x04u, 2u);
    put_be32(base_dat, 0x08u, mram_sz);
    put_be32(base_dat, 0x0Cu, 1u);
    put_be32(base_dat, 0x10u, aram_sz);
    put_be32(base_dat, 0x14u, 1u);
    put_be32(base_dat, 0x20u, 1u);  // inner_mram_count
    put_be32(base_dat, 0x24u, 1u);  // inner_aram_count
    put_be32(base_dat, 0x28u, 32u); put_be32(base_dat, 0x2Cu, 32u); // MRAM slot 0
    put_be32(base_dat, 0x30u, 0u);  put_be32(base_dat, 0x34u, 32u); // ARAM slot 0
    CHECK(vj::formats::parse_gvfj08_dat(base_dat).has_value());

    // 2. Empty MRAM segment (mram_segment_size = 0)
    {
        auto d = base_dat;
        put_be32(d, 0x08u, 0u);
        CHECK(!vj::formats::parse_gvfj08_dat(d).has_value());
    }
    // 3. Segment size u32 overflow (mram + aram wraps around)
    {
        auto d = base_dat;
        put_be32(d, 0x08u, 0xFFFFFFF0u);
        put_be32(d, 0x10u, 0x40u);
        CHECK(!vj::formats::parse_gvfj08_dat(d).has_value());
    }
    // 4. Slot offset + size u32 wraparound
    {
        auto d = base_dat;
        put_be32(d, 0x28u, 0xFFFFFFF0u);
        put_be32(d, 0x2Cu, 0x40u);
        CHECK(!vj::formats::parse_gvfj08_dat(d).has_value());
    }
    // 5. MRAM slot overlapping inner TOC (seg_offset = 4 < 24)
    {
        auto d = base_dat;
        put_be32(d, 0x28u, 4u);
        put_be32(d, 0x2Cu, 16u);
        CHECK(!vj::formats::parse_gvfj08_dat(d).has_value());
    }
    // 6. ARAM count > 0 with empty ARAM segment (aram_segment_size = 0)
    {
        auto d = base_dat;
        put_be32(d, 0x10u, 0u);
        put_be32(d, 0x34u, 0u);
        CHECK(!vj::formats::parse_gvfj08_dat(d).has_value());
    }

    // 7. Truncated .eff (< 32 bytes) & missing terminator & empty entry list
    {
        std::vector<uint8_t> short_eff(24u, 0u);
        CHECK(!vj::formats::parse_eff_bank(short_eff).has_value());

        std::vector<uint8_t> no_term_eff(64u, 0u);
        put_be32(no_term_eff, 8u, 48u);
        CHECK(!vj::formats::parse_eff_bank(no_term_eff).has_value());

        std::vector<uint8_t> empty_eff(32u, 0u);
        put_be16(empty_eff, 0u, 0xFFFFu);
        CHECK(!vj::formats::parse_eff_bank(empty_eff).has_value());
    }

    // 8. .eff with degenerate null entry (both tpl_offset and meta_offset == 0)
    {
        std::vector<uint8_t> null_eff(48u, 0u);
        put_be16(null_eff, 16u, 0xFFFFu);
        CHECK(!vj::formats::parse_eff_bank(null_eff).has_value());
    }

    // 9. .eff with meta_offset u32 overflow / out-of-bounds
    {
        std::vector<uint8_t> bad_meta_eff(64u, 0u);
        put_be32(bad_meta_eff, 8u, 0xFFFFFFFCu);
        put_be16(bad_meta_eff, 16u, 0xFFFFu);
        CHECK(!vj::formats::parse_eff_bank(bad_meta_eff).has_value());
    }

    // 10. .eff with meta_offset aliasing the entry table (before terminator_offset + 16)
    {
        std::vector<uint8_t> alias_eff(64u, 0u);
        put_be32(alias_eff, 8u, 8u); // inside entry 0
        put_be16(alias_eff, 16u, 0xFFFFu);
        CHECK(!vj::formats::parse_eff_bank(alias_eff).has_value());
    }

    // 11. TPL with table_offset overlapping 12-byte header or data_offset u32 overflow
    {
        auto tpl = build_synthetic_tpl(8u, 8u, static_cast<uint32_t>(vj::formats::GxTexFormat::I4));
        auto bad_tbl = tpl;
        put_be32(bad_tbl, 8u, 4u);
        CHECK(!vj::formats::parse_tpl_metadata(bad_tbl).has_value());

        auto bad_off = tpl;
        put_be32(bad_off, 28u, 0xFFFFFFF8u);
        CHECK(!vj::formats::parse_tpl_metadata(bad_off).has_value());
    }
}

void test_iso_stream_reader_chunk_cache_and_bounds() {
    // Build a synthetic GameCube ISO (~192 KiB) in a temporary path with 2 virtual files:
    //   /core/st010mes.eff (96 KiB @ 0x08000)
    //   /bgm/stage01.bkr   (16 KiB @ 0x20000)
    constexpr uint32_t kFstOff    = 0x3000u;
    constexpr uint32_t kFile0Off  = 0x8000u;
    constexpr uint32_t kFile0Size = 96u * 1024u;
    constexpr uint32_t kFile1Off  = 0x20000u;
    constexpr uint32_t kFile1Size = 16u * 1024u;
    constexpr uint32_t kIsoSize   = 0x28000u; // 160 KiB

    std::vector<uint8_t> iso(kIsoSize, 0u);
    std::memcpy(iso.data(), "GVFJ08", 6u);
    iso[7] = 0u;
    put_be32(iso, 0x1Cu, 0xC2339F3Du);
    std::memcpy(iso.data() + 0x20u, "Viewtiful Joe Synthetic ISO", 27u);
    put_be32(iso, 0x420u, 0x4000u); // dol_offset

    // Build FST with 5 entries:
    //   0: root (next=5)
    //   1: dir "core" (parent=0, next=3)
    //   2: file "st010mes.eff" (off=kFile0Off, size=kFile0Size)
    //   3: dir "bgm" (parent=0, next=5)
    //   4: file "stage01.bkr" (off=kFile1Off, size=kFile1Size)
    const std::string str_table = std::string("core\0", 5u) +
                                  std::string("st010mes.eff\0", 13u) +
                                  std::string("bgm\0", 4u) +
                                  std::string("stage01.bkr\0", 12u);
    const uint32_t fst_sz = 5u * 12u + static_cast<uint32_t>(str_table.size());
    put_be32(iso, 0x424u, kFstOff);
    put_be32(iso, 0x428u, fst_sz);

    auto write_fst_ent = [&](uint32_t idx, uint8_t is_dir, uint32_t name_off, uint32_t f4, uint32_t f8) {
        const size_t p = kFstOff + static_cast<size_t>(idx) * 12u;
        iso[p + 0u] = is_dir;
        iso[p + 1u] = static_cast<uint8_t>((name_off >> 16u) & 0xFFu);
        iso[p + 2u] = static_cast<uint8_t>((name_off >> 8u) & 0xFFu);
        iso[p + 3u] = static_cast<uint8_t>(name_off & 0xFFu);
        put_be32(iso, p + 4u, f4);
        put_be32(iso, p + 8u, f8);
    };
    write_fst_ent(0u, 1u, 0u,  0u, 5u);
    write_fst_ent(1u, 1u, 0u,  0u, 3u);
    write_fst_ent(2u, 0u, 5u,  kFile0Off, kFile0Size);
    write_fst_ent(3u, 1u, 18u, 0u, 5u);
    write_fst_ent(4u, 0u, 22u, kFile1Off, kFile1Size);
    std::memcpy(iso.data() + kFstOff + 5u * 12u, str_table.data(), str_table.size());

    // Fill deterministic pattern across both file payloads
    for (uint32_t i = 0u; i < kFile0Size; ++i) {
        iso[kFile0Off + i] = static_cast<uint8_t>((i * 37u + 11u) & 0xFFu);
    }
    for (uint32_t i = 0u; i < kFile1Size; ++i) {
        iso[kFile1Off + i] = static_cast<uint8_t>((i * 53u + 7u) & 0xFFu);
    }

    const std::filesystem::path tmp_iso = std::filesystem::temp_directory_path() / "vj_test_synthetic_w29.iso";
    {
        std::ofstream out(tmp_iso, std::ios::binary | std::ios::trunc);
        CHECK(out.is_open());
        out.write(reinterpret_cast<const char*>(iso.data()), static_cast<std::streamsize>(iso.size()));
    }

    vj::runtime::IsoStreamReader reader;
    std::string err;
    CHECK(reader.open(tmp_iso.string(), err));
    CHECK(reader.iso_size_bytes() == kIsoSize);
    CHECK(reader.game_id() == "GVFJ08");

    // Configure 16 KiB chunks, max 4 cached chunks (64 KiB budget) to exercise LRU eviction
    reader.configure_cache(16u * 1024u, 4u);

    const int32_t eff_ent = reader.find_entrynum("/core/st010mes.eff");
    const int32_t bkr_ent = reader.find_entrynum("/bgm/stage01.bkr");
    CHECK(eff_ent >= 0 && bkr_ent >= 0);

    // Cross-chunk slice read (offset 12 KiB, length 12 KiB -> spans 2 chunks)
    const auto slice1 = reader.read_file_slice(eff_ent, 12u * 1024u, 12u * 1024u);
    CHECK(slice1.size() == 12u * 1024u);
    CHECK(std::memcmp(slice1.data(), iso.data() + kFile0Off + 12u * 1024u, slice1.size()) == 0);

    // Repeat identical read -> must hit cache
    const auto stats_before = reader.cache_stats();
    const auto slice1_again = reader.read_file_slice(eff_ent, 12u * 1024u, 12u * 1024u);
    const auto stats_after  = reader.cache_stats();
    CHECK(slice1_again == slice1);
    CHECK(stats_after.hits > stats_before.hits);
    CHECK(stats_after.misses == stats_before.misses);

    // Read full 96 KiB file (6 chunks > 4 max_chunks) -> triggers LRU evictions
    const auto full_eff = reader.read_file("/core/st010mes.eff");
    CHECK(full_eff.size() == kFile0Size);
    CHECK(std::memcmp(full_eff.data(), iso.data() + kFile0Off, kFile0Size) == 0);
    const auto stats_evict = reader.cache_stats();
    CHECK(stats_evict.cached_chunks <= 4u);
    CHECK(stats_evict.evictions >= 2u);

    // Clear cache verification
    reader.clear_cache();
    const auto stats_cleared = reader.cache_stats();
    CHECK(stats_cleared.cached_chunks == 0u && stats_cleared.cached_bytes == 0u);

    // Out-of-bounds & u32 overflow guards
    const uint64_t rej0 = reader.cache_stats().rejected_reads;
    CHECK(reader.read_slice(0xFFFFFFF0u, 0x40u).empty());
    CHECK(reader.read_slice(kIsoSize + 128u, 32u).empty());
    CHECK(reader.read_slice(0u, vj::runtime::IsoStreamReader::kMaxSingleReadBytes + 1u).empty());
    CHECK(reader.read_file_slice(eff_ent, 0xFFFFFFF0u, 0x40u).empty());
    CHECK(reader.read_file_slice(eff_ent, kFile0Size + 16u, 32u).empty());
    CHECK(reader.cache_stats().rejected_reads >= rej0 + 5u);

    // Multithreaded stress test (4 concurrent readers across both files)
    std::atomic<int> mt_errors{0};
    std::vector<std::thread> workers;
    for (int t = 0; t < 4; ++t) {
        workers.emplace_back([&, t]() {
            for (uint32_t iter = 0u; iter < 60u; ++iter) {
                if ((iter + static_cast<uint32_t>(t)) % 2u == 0u) {
                    const uint32_t off = ((iter * 1337u + static_cast<uint32_t>(t) * 4096u) % (kFile0Size - 1024u));
                    const auto s = reader.read_file_slice(eff_ent, off, 1024u);
                    if (s.size() != 1024u || std::memcmp(s.data(), iso.data() + kFile0Off + off, 1024u) != 0) {
                        mt_errors.fetch_add(1);
                    }
                } else {
                    const uint32_t off = ((iter * 251u + static_cast<uint32_t>(t) * 512u) % (kFile1Size - 512u));
                    const auto s = reader.read_file_slice(bkr_ent, off, 512u);
                    if (s.size() != 512u || std::memcmp(s.data(), iso.data() + kFile1Off + off, 512u) != 0) {
                        mt_errors.fetch_add(1);
                    }
                }
            }
        });
    }
    for (auto& w : workers) {
        w.join();
    }
    CHECK(mt_errors.load() == 0);

    reader.close();
    std::error_code ec;
    std::filesystem::remove(tmp_iso, ec);
}

} // namespace

int main() {
    CHECK(vj::formats::run_synthetic_self_tests());
    test_gvfj08_dat_and_cardtex_probe();
    test_eff_mes_strip_and_tpl_math();
    test_h4m_gop_demux_audio_video();
    test_bkr_blk_and_dsp_adpcm_stepper();
    test_bin_mt2_and_hardened_tpl_validation();
    test_malformed_dat_eff_boundaries();
    test_iso_stream_reader_chunk_cache_and_bounds();

    if (g_failures == 0) {
        std::cout << "[PASS] test_containers_and_media: all checks passed.\n";
        return 0;
    }
    std::cerr << "[FAIL] test_containers_and_media: " << g_failures << " failure(s).\n";
    return 1;
}
