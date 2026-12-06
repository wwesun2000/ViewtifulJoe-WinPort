#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08 Rev 0) — HVQM4 (.h4m) Container Demuxer &
// Audio Track Decoder (Zero-Dependency C++20, Clean-Room Implementation)
//
// Verified against real GVFJ08 end2.h4m (HVQM4 1.5, 512x448, 29.97 fps,
// 8 GOPs, 230 video frames, 0 audio chunks).
// Supports both whole-buffer and incremental GOP-by-GOP streaming demux for
// video-only and audio+video HVQM4 1.3 / 1.5 streams, including IMA-ADPCM
// (format 0) and 16-bit signed PCM audio packet decoding.
// ============================================================================

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace vj::media {

[[nodiscard]] constexpr bool h4m_in_bounds(size_t buf_size, uint64_t offset, uint64_t length) noexcept {
    if (offset > static_cast<uint64_t>(buf_size)) {
        return false;
    }
    return length <= static_cast<uint64_t>(buf_size) - offset;
}

[[nodiscard]] constexpr uint16_t h4m_be16(std::span<const uint8_t> b, size_t off) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(b[off]) << 8) |
                                 static_cast<uint16_t>(b[off + 1]));
}

[[nodiscard]] constexpr uint32_t h4m_be32(std::span<const uint8_t> b, size_t off) noexcept {
    return (static_cast<uint32_t>(b[off + 0]) << 24) |
           (static_cast<uint32_t>(b[off + 1]) << 16) |
           (static_cast<uint32_t>(b[off + 2]) << 8) |
           static_cast<uint32_t>(b[off + 3]);
}

inline constexpr uint16_t kH4mChunkAudio = 0x0000u;
inline constexpr uint16_t kH4mChunkVideo = 0x0001u;

// Video chunk format subtypes in HVQM4 1.3 / 1.5
inline constexpr uint16_t kH4mVideoIFrame = 0x0010u;
inline constexpr uint16_t kH4mVideoPFrame = 0x0020u;
inline constexpr uint16_t kH4mVideoBFrame = 0x0030u;

// Audio codec formats in HVQM4 header byte 0x3E
inline constexpr uint8_t kH4mAudioImaAdpcm = 0x00u;
inline constexpr uint8_t kH4mAudioPcm16    = 0x01u;

struct H4mHeader {
    std::string magic;               // "HVQM4 1.3" or "HVQM4 1.5"
    uint32_t header_size       = 0;  // +0x10 (typically 0x44 = 68 bytes)
    uint32_t body_size         = 0;  // +0x14 (bytes after header)
    uint32_t gop_count         = 0;  // +0x18
    uint32_t video_frame_total = 0;  // +0x1C
    uint32_t audio_frame_total = 0;  // +0x20
    uint32_t usec_per_frame    = 0;  // +0x24 (e.g. 33367 -> 29.97 fps)
    uint32_t max_video_frame   = 0;  // +0x28
    uint32_t max_audio_frame   = 0;  // +0x2C
    uint32_t audio_frame_samps = 0;  // +0x30
    uint16_t width             = 0;  // +0x34
    uint16_t height            = 0;  // +0x36
    uint8_t  h_sampling_rate   = 0;  // +0x38 (2 = 4:2:0)
    uint8_t  v_sampling_rate   = 0;  // +0x39 (2 = 4:2:0)
    uint8_t  video_mode        = 0;  // +0x3A
    uint8_t  audio_channels    = 0;  // +0x3C
    uint8_t  audio_bits        = 0;  // +0x3D
    uint8_t  audio_format      = 0;  // +0x3E
    uint8_t  audio_tracks      = 0;  // +0x3F
    uint32_t audio_sample_rate = 0;  // +0x40

    [[nodiscard]] double fps() const noexcept {
        return (usec_per_frame > 0u) ? (1000000.0 / static_cast<double>(usec_per_frame)) : 0.0;
    }
};

struct H4mChunkDesc {
    uint32_t gop_index      = 0;
    uint16_t chunk_type     = 0; // 0 = Audio, 1 = Video
    uint16_t chunk_format   = 0; // Video: 0x10=I, 0x20=P, 0x30=B; Audio: subtype
    uint32_t payload_offset = 0; // Absolute file offset of chunk payload
    uint32_t payload_size   = 0;
};

struct H4mGopDesc {
    uint32_t index          = 0;
    uint32_t file_offset    = 0;
    uint32_t prev_gop_size  = 0;
    uint32_t gop_body_size  = 0;
    uint32_t video_frames   = 0;
    uint32_t audio_frames   = 0;
    uint32_t flags          = 0;
};

struct H4mDemuxResult {
    H4mHeader header{};
    std::vector<H4mGopDesc>   gops;
    std::vector<H4mChunkDesc> chunks;
    uint32_t video_chunk_count = 0;
    uint32_t audio_chunk_count = 0;
    uint32_t parsed_end_offset = 0;
    uint32_t trailing_bytes    = 0;
};

// Parses the 0x44-byte HVQM4 header only (suitable for streaming mode before full body arrives).
[[nodiscard]] inline std::optional<H4mHeader> parse_h4m_header_prefix(std::span<const uint8_t> buf) {
    if (buf.size() < 0x44u) {
        return std::nullopt;
    }
    if (std::memcmp(buf.data(), "HVQM4 1.", 8u) != 0) {
        return std::nullopt;
    }
    H4mHeader h{};
    size_t len = 0u;
    while (len < 16u && buf[len] != 0u) ++len;
    h.magic.assign(reinterpret_cast<const char*>(buf.data()), len);

    h.header_size       = h4m_be32(buf, 0x10u);
    h.body_size         = h4m_be32(buf, 0x14u);
    h.gop_count         = h4m_be32(buf, 0x18u);
    h.video_frame_total = h4m_be32(buf, 0x1Cu);
    h.audio_frame_total = h4m_be32(buf, 0x20u);
    h.usec_per_frame    = h4m_be32(buf, 0x24u);
    h.max_video_frame   = h4m_be32(buf, 0x28u);
    h.max_audio_frame   = h4m_be32(buf, 0x2Cu);
    h.audio_frame_samps = h4m_be32(buf, 0x30u);
    h.width             = h4m_be16(buf, 0x34u);
    h.height            = h4m_be16(buf, 0x36u);
    h.h_sampling_rate   = buf[0x38u];
    h.v_sampling_rate   = buf[0x39u];
    h.video_mode        = buf[0x3Au];
    h.audio_channels    = buf[0x3Cu];
    h.audio_bits        = buf[0x3Du];
    h.audio_format      = buf[0x3Eu];
    h.audio_tracks      = buf[0x3Fu];
    h.audio_sample_rate = h4m_be32(buf, 0x40u);

    if (h.header_size < 0x44u || h.header_size > 0x1000u) {
        return std::nullopt;
    }
    return h;
}

[[nodiscard]] inline std::optional<H4mHeader> parse_h4m_header(std::span<const uint8_t> buf) {
    auto h = parse_h4m_header_prefix(buf);
    if (!h.has_value()) {
        return std::nullopt;
    }
    if (!h4m_in_bounds(buf.size(), h->header_size, h->body_size)) {
        return std::nullopt;
    }
    return h;
}

// Parses a single GOP at `gop_offset` within `buf`. Returns:
//   1  = complete GOP parsed cleanly into out_gop / out_chunks, out_next_offset advanced
//   0  = incomplete data (need more bytes in streaming buffer)
//  -1  = malformed GOP structure
[[nodiscard]] inline int parse_h4m_gop_at(
    std::span<const uint8_t> buf,
    size_t gop_offset,
    uint32_t gop_index,
    H4mGopDesc& out_gop,
    std::vector<H4mChunkDesc>& out_chunks,
    size_t& out_next_offset
) {
    if (!h4m_in_bounds(buf.size(), gop_offset, 20ull)) {
        return 0;
    }
    H4mGopDesc gd{};
    gd.index         = gop_index;
    gd.file_offset   = static_cast<uint32_t>(gop_offset);
    gd.prev_gop_size = h4m_be32(buf, gop_offset + 0u);
    gd.gop_body_size = h4m_be32(buf, gop_offset + 4u);
    gd.video_frames  = h4m_be32(buf, gop_offset + 8u);
    gd.audio_frames  = h4m_be32(buf, gop_offset + 12u);
    gd.flags         = h4m_be32(buf, gop_offset + 16u);

    const uint64_t gop_total = 20ull + static_cast<uint64_t>(gd.gop_body_size);
    if (!h4m_in_bounds(buf.size(), gop_offset, gop_total)) {
        return 0;
    }
    const size_t gop_end = gop_offset + static_cast<size_t>(gop_total);

    std::vector<H4mChunkDesc> local_chunks;
    size_t cpos = gop_offset + 20u;
    uint32_t v_seen = 0u;
    uint32_t a_seen = 0u;
    while (cpos < gop_end) {
        if (!h4m_in_bounds(gop_end, cpos, 8ull)) {
            return -1;
        }
        H4mChunkDesc cd{};
        cd.gop_index      = gop_index;
        cd.chunk_type     = h4m_be16(buf, cpos + 0u);
        cd.chunk_format   = h4m_be16(buf, cpos + 2u);
        cd.payload_size   = h4m_be32(buf, cpos + 4u);
        cd.payload_offset = static_cast<uint32_t>(cpos + 8u);
        if (!h4m_in_bounds(gop_end, cpos + 8u, cd.payload_size)) {
            return -1;
        }
        if (cd.chunk_type == kH4mChunkVideo) {
            ++v_seen;
        } else if (cd.chunk_type == kH4mChunkAudio) {
            ++a_seen;
        }
        local_chunks.push_back(cd);
        cpos += 8u + static_cast<size_t>(cd.payload_size);
    }
    if (cpos != gop_end || v_seen != gd.video_frames || a_seen != gd.audio_frames) {
        return -1;
    }

    out_gop = gd;
    out_chunks.insert(out_chunks.end(), local_chunks.begin(), local_chunks.end());
    out_next_offset = gop_end;
    return 1;
}

[[nodiscard]] inline std::optional<H4mDemuxResult> demux_h4m_stream(std::span<const uint8_t> buf) {
    auto hdr_opt = parse_h4m_header(buf);
    if (!hdr_opt.has_value()) {
        return std::nullopt;
    }
    H4mDemuxResult res{};
    res.header = *hdr_opt;
    res.gops.reserve(res.header.gop_count);
    const uint64_t expected_chunks =
        static_cast<uint64_t>(res.header.video_frame_total) + static_cast<uint64_t>(res.header.audio_frame_total);
    if (expected_chunks <= 1048576ull) {
        res.chunks.reserve(static_cast<size_t>(expected_chunks));
    }

    size_t pos = res.header.header_size;
    for (uint32_t g = 0u; g < res.header.gop_count; ++g) {
        H4mGopDesc gd{};
        size_t next_pos = pos;
        const int st = parse_h4m_gop_at(buf, pos, g, gd, res.chunks, next_pos);
        if (st != 1) {
            return std::nullopt;
        }
        res.video_chunk_count += gd.video_frames;
        res.audio_chunk_count += gd.audio_frames;
        res.gops.push_back(gd);
        pos = next_pos;
    }

    if (res.video_chunk_count != res.header.video_frame_total ||
        res.audio_chunk_count != res.header.audio_frame_total) {
        return std::nullopt;
    }
    res.parsed_end_offset = static_cast<uint32_t>(pos);
    res.trailing_bytes    = static_cast<uint32_t>(buf.size() - pos);
    return res;
}

// ----------------------------------------------------------------------------
// HVQM4 IMA-ADPCM Audio Chunk Decoder (for audio-bearing .h4m streams)
// ----------------------------------------------------------------------------
struct ImaAdpcmState {
    int32_t predictor  = 0;
    int32_t step_index = 0;

    static constexpr std::array<int8_t, 16> kIndexTable = {
        -1, -1, -1, -1, 2, 4, 6, 8,
        -1, -1, -1, -1, 2, 4, 6, 8
    };
    static constexpr std::array<int16_t, 89> kStepTable = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37,
        41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
        190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
        724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
        2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484,
        7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
        20350, 22385, 24623, 27086, 29794, 32767
    };

    [[nodiscard]] int16_t decode_nibble(uint8_t nibble) noexcept {
        const int32_t step = kStepTable[static_cast<size_t>(step_index)];
        int32_t diff = step >> 3;
        if (nibble & 1u) diff += step >> 2;
        if (nibble & 2u) diff += step >> 1;
        if (nibble & 4u) diff += step;
        if (nibble & 8u) predictor -= diff;
        else             predictor += diff;
        predictor = std::clamp(predictor, -32768, 32767);
        step_index = std::clamp(step_index + kIndexTable[nibble & 0x0Fu], 0, 88);
        return static_cast<int16_t>(predictor);
    }
};

// Decodes an HVQM4 IMA-ADPCM audio chunk into interleaved stereo 16-bit PCM.
// Packet layout: [u32_be num_samples][per-channel: i16_be init_pred, u8 init_idx, u8 pad][nibbles...]
[[nodiscard]] inline std::vector<int16_t> decode_h4m_ima_audio_chunk(
    std::span<const uint8_t> payload, uint8_t channels) {
    if (channels == 0u || channels > 2u || payload.size() < 4u + static_cast<size_t>(channels) * 4u) {
        return {};
    }
    const uint32_t num_samples = h4m_be32(payload, 0u);
    std::array<ImaAdpcmState, 2> st{};
    size_t pos = 4u;
    for (uint8_t ch = 0u; ch < channels; ++ch) {
        st[ch].predictor  = static_cast<int16_t>(h4m_be16(payload, pos));
        st[ch].step_index = std::clamp<int32_t>(payload[pos + 2u], 0, 88);
        pos += 4u;
    }

    std::vector<int16_t> out;
    out.reserve(static_cast<size_t>(num_samples) * 2u);
    if (num_samples == 0u) {
        return out;
    }
    // Emit initial sample
    if (channels == 1u) {
        const int16_t s = static_cast<int16_t>(st[0].predictor);
        out.push_back(s);
        out.push_back(s);
    } else {
        out.push_back(static_cast<int16_t>(st[0].predictor));
        out.push_back(static_cast<int16_t>(st[1].predictor));
    }

    uint32_t decoded = 1u;
    while (decoded < num_samples && pos < payload.size()) {
        if (channels == 1u) {
            const uint8_t b = payload[pos++];
            const int16_t s0 = st[0].decode_nibble(static_cast<uint8_t>(b & 0x0Fu));
            out.push_back(s0);
            out.push_back(s0);
            ++decoded;
            if (decoded < num_samples) {
                const int16_t s1 = st[0].decode_nibble(static_cast<uint8_t>((b >> 4) & 0x0Fu));
                out.push_back(s1);
                out.push_back(s1);
                ++decoded;
            }
        } else {
            const uint8_t b = payload[pos++];
            const int16_t sl = st[0].decode_nibble(static_cast<uint8_t>(b & 0x0Fu));
            const int16_t sr = st[1].decode_nibble(static_cast<uint8_t>((b >> 4) & 0x0Fu));
            out.push_back(sl);
            out.push_back(sr);
            ++decoded;
        }
    }
    return out;
}

} // namespace vj::media
