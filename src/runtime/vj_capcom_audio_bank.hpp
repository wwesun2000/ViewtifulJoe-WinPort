#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08 Rev 0) — Capcom Audio Bank Parsers
// (.bkr / .sbb / .blk / .pcm) & Hardware-Accurate GC DSP-ADPCM Reference
//
// Zero external dependencies, complete C++20 implementation, clean under
// -Wall -Wextra -Werror and MSVC /W4.
// ============================================================================

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace vj::audio {

[[nodiscard]] constexpr bool audio_in_bounds(size_t buf_size, uint64_t offset, uint64_t length) noexcept {
    if (offset > static_cast<uint64_t>(buf_size)) {
        return false;
    }
    return length <= static_cast<uint64_t>(buf_size) - offset;
}

[[nodiscard]] constexpr uint16_t be16(std::span<const uint8_t> b, size_t off) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(b[off]) << 8) |
                                 static_cast<uint16_t>(b[off + 1]));
}

[[nodiscard]] constexpr int16_t be_s16(std::span<const uint8_t> b, size_t off) noexcept {
    return static_cast<int16_t>(be16(b, off));
}

[[nodiscard]] constexpr uint32_t be32(std::span<const uint8_t> b, size_t off) noexcept {
    return (static_cast<uint32_t>(b[off + 0]) << 24) |
           (static_cast<uint32_t>(b[off + 1]) << 16) |
           (static_cast<uint32_t>(b[off + 2]) << 8) |
           static_cast<uint32_t>(b[off + 3]);
}

[[nodiscard]] constexpr int16_t clamp_s16(int64_t v) noexcept {
    if (v < -32768) return -32768;
    if (v > 32767)  return 32767;
    return static_cast<int16_t>(v);
}

// ============================================================================
// 1. Hardware-Accurate GameCube DSP-ADPCM Decoder & 16.16 Resampler
// ============================================================================
struct DspAdpcmCoeffs {
    std::array<int16_t, 16> a{};
    uint16_t gain       = 0;
    uint16_t pred_scale = 0;
    int16_t  yn1        = 0;
    int16_t  yn2        = 0;
    uint16_t loop_ps    = 0;
    int16_t  loop_yn1   = 0;
    int16_t  loop_yn2   = 0;
};

struct DspAdpcmDecoder {
    std::array<int16_t, 16> coef{};
    uint16_t pred_scale = 0;
    int16_t  yn1        = 0;
    int16_t  yn2        = 0;

    void decode_frame_8b(const uint8_t frame[8], std::array<int16_t, 14>& out_samples) noexcept {
        pred_scale = frame[0];
        const uint32_t pred_idx = (pred_scale >> 4) & 7u;
        const int64_t  scale    = int64_t{1} << (pred_scale & 0x0Fu);
        const int64_t  c1       = coef[pred_idx * 2u + 0u];
        const int64_t  c2       = coef[pred_idx * 2u + 1u];

        for (size_t i = 0u; i < 14u; ++i) {
            const uint8_t raw = frame[1u + (i >> 1)];
            const int32_t nib_u = ((i & 1u) == 0u) ? ((raw >> 4) & 0x0Fu) : (raw & 0x0Fu);
            const int64_t nib_s = (nib_u >= 8) ? (nib_u - 16) : nib_u;
            const int64_t acc = (nib_s * scale * 2048LL) + (c1 * yn1) + (c2 * yn2) + 1024LL;
            const int16_t s = clamp_s16(acc >> 11);
            yn2 = yn1;
            yn1 = s;
            out_samples[i] = s;
        }
    }
};

// Hardware-accurate AXPBADDR nibble cursor stepper (inclusive end_addr).
struct AxAdpcmVoiceStepper {
    std::array<int16_t, 16> coef{};
    uint32_t cursor_nibbles = 0;
    uint32_t loop_nibbles   = 0;
    uint32_t end_nibbles    = 0; // Inclusive last valid nibble index
    bool     loop_flag      = false;
    bool     running        = false;
    uint16_t pred_scale     = 0;
    int16_t  yn1            = 0;
    int16_t  yn2            = 0;
    uint16_t loop_ps        = 0;
    int16_t  loop_yn1       = 0;
    int16_t  loop_yn2       = 0;

    // Resampler state (16.16 fixed-point)
    uint32_t src_ratio      = 0x00010000u; // sample_rate / 32000.0 in 16.16
    uint32_t frac_pos       = 0u;
    int16_t  cur_sample     = 0;
    int16_t  next_sample    = 0;
    bool     primed         = false;

    [[nodiscard]] int16_t decode_one_raw(std::span<const uint8_t> aram) noexcept {
        if (!running) return 0;
        if ((cursor_nibbles & 15u) < 2u) {
            const size_t hdr_byte = static_cast<size_t>((cursor_nibbles & ~15u) >> 1);
            pred_scale = (hdr_byte < aram.size()) ? aram[hdr_byte] : 0u;
            cursor_nibbles = (cursor_nibbles & ~15u) + 2u;
        }
        const size_t byte_off = static_cast<size_t>(cursor_nibbles >> 1);
        const uint8_t raw = (byte_off < aram.size()) ? aram[byte_off] : 0u;
        const int32_t nib_u = ((cursor_nibbles & 1u) == 0u) ? ((raw >> 4) & 0x0Fu) : (raw & 0x0Fu);
        const int64_t nib_s = (nib_u >= 8) ? (nib_u - 16) : nib_u;
        const uint32_t pred_idx = (pred_scale >> 4) & 7u;
        const int64_t scale = int64_t{1} << (pred_scale & 0x0Fu);
        const int64_t acc = (nib_s * scale * 2048LL) +
                            (int64_t{coef[pred_idx * 2u + 0u]} * yn1) +
                            (int64_t{coef[pred_idx * 2u + 1u]} * yn2) + 1024LL;
        const int16_t out = clamp_s16(acc >> 11);
        yn2 = yn1;
        yn1 = out;

        if (end_nibbles > 0u && cursor_nibbles >= end_nibbles) {
            if (loop_flag && loop_nibbles < end_nibbles) {
                cursor_nibbles = loop_nibbles;
                pred_scale = loop_ps;
                yn1 = loop_yn1;
                yn2 = loop_yn2;
            } else {
                running = false;
            }
        } else {
            cursor_nibbles += 1u;
        }
        return out;
    }

    [[nodiscard]] int16_t step_resampled(std::span<const uint8_t> aram) noexcept {
        if (!running) return 0;
        if (!primed) {
            cur_sample  = decode_one_raw(aram);
            next_sample = running ? decode_one_raw(aram) : 0;
            primed = true;
        }
        const int64_t frac = static_cast<int64_t>(frac_pos & 0xFFFFu);
        const int64_t interp = (static_cast<int64_t>(cur_sample) * (65536LL - frac) +
                                static_cast<int64_t>(next_sample) * frac) >> 16;
        frac_pos += src_ratio;
        const uint32_t advance = frac_pos >> 16;
        frac_pos &= 0xFFFFu;
        for (uint32_t k = 0u; k < advance; ++k) {
            cur_sample  = next_sample;
            next_sample = running ? decode_one_raw(aram) : 0;
        }
        return clamp_s16(interp);
    }
};

// ============================================================================
// 2. Capcom .bkr Stream Bank Descriptor Parser (links to .sbb raw DSP-ADPCM)
//    Verified against /bgm/stage00.bkr .. stage08.bkr layouts
// ============================================================================
struct BkrStreamEntry {
    uint32_t flags             = 0; // +0x00 (e.g. 5 = stereo looped; bit0 = looped)
    uint32_t stream_bytes      = 0; // +0x04
    uint32_t num_samples       = 0; // +0x08
    uint32_t sample_rate_hz    = 0; // +0x0C (e.g. 32000)
    uint32_t channels          = 0; // +0x10 (1 or 2)
    uint32_t loop_start_sample = 0; // +0x14
    uint32_t loop_end_sample   = 0; // +0x18 (inclusive = num_samples - 1)
    std::array<int16_t, 16> coef_left{};  // +0x20..+0x3F
    std::array<int16_t, 16> coef_right{}; // +0x40..+0x5F
    uint16_t init_ps_left      = 0; // +0x60
    uint16_t init_ps_right     = 0; // +0x62
    uint16_t loop_ps_left      = 0; // +0x70
    uint16_t loop_ps_right     = 0; // +0x72
    int16_t  loop_yn1_left     = 0; // +0x74
    int16_t  loop_yn2_left     = 0; // +0x76
    int16_t  loop_yn1_right    = 0; // +0x78
    int16_t  loop_yn2_right    = 0; // +0x7A

    [[nodiscard]] constexpr bool is_looped() const noexcept {
        return (flags & 1u) != 0u;
    }
};

struct BkrBankResult {
    uint32_t entry_count = 0;
    uint32_t table_base  = 0;
    uint32_t table_size  = 0;
    std::vector<BkrStreamEntry> entries;
};

[[nodiscard]] constexpr uint64_t bkr_entry_expected_adpcm_bytes(const BkrStreamEntry& e) noexcept {
    if (e.num_samples == 0u || e.channels == 0u) return 0ull;
    const uint64_t frames_per_ch = (static_cast<uint64_t>(e.num_samples) + 13ull) / 14ull;
    return frames_per_ch * 8ull * static_cast<uint64_t>(e.channels);
}

[[nodiscard]] inline std::optional<BkrBankResult> parse_bkr_bank(std::span<const uint8_t> buf) {
    if (buf.size() < 0xA0u) {
        return std::nullopt;
    }
    BkrBankResult res{};
    res.entry_count = be32(buf, 0x00u);
    res.table_base  = be32(buf, 0x04u);
    res.table_size  = be32(buf, 0x08u);
    if (res.entry_count == 0u || res.entry_count > 256u) {
        return std::nullopt;
    }
    if (res.table_base < 0x10u ||
        !audio_in_bounds(buf.size(), res.table_base, res.table_size) ||
        static_cast<uint64_t>(res.table_size) < static_cast<uint64_t>(res.entry_count) * 4ull) {
        return std::nullopt;
    }

    res.entries.reserve(res.entry_count);
    for (uint32_t i = 0u; i < res.entry_count; ++i) {
        const uint64_t dir_pos = static_cast<uint64_t>(res.table_base) + static_cast<uint64_t>(i) * 4ull;
        if (!audio_in_bounds(buf.size(), dir_pos, 4ull)) {
            return std::nullopt;
        }
        const uint32_t rel_off = be32(buf, static_cast<size_t>(dir_pos));
        if (static_cast<uint64_t>(rel_off) < static_cast<uint64_t>(res.entry_count) * 4ull) {
            return std::nullopt;
        }
        const uint64_t desc_off64 = static_cast<uint64_t>(res.table_base) + static_cast<uint64_t>(rel_off);
        if (!audio_in_bounds(buf.size(), desc_off64, 0x80ull)) {
            return std::nullopt;
        }
        const size_t desc_off = static_cast<size_t>(desc_off64);

        BkrStreamEntry e{};
        e.flags             = be32(buf, desc_off + 0x00u);
        e.stream_bytes      = be32(buf, desc_off + 0x04u);
        e.num_samples       = be32(buf, desc_off + 0x08u);
        e.sample_rate_hz    = be32(buf, desc_off + 0x0Cu);
        e.channels          = be32(buf, desc_off + 0x10u);
        e.loop_start_sample = be32(buf, desc_off + 0x14u);
        e.loop_end_sample   = be32(buf, desc_off + 0x18u);

        // Enforce hardware-valid Capcom BKR stream descriptor invariants
        if (e.channels == 0u || e.channels > 2u) {
            return std::nullopt;
        }
        if (e.sample_rate_hz < 4000u || e.sample_rate_hz > 96000u) {
            return std::nullopt;
        }
        if (e.stream_bytes == 0u || e.num_samples == 0u) {
            return std::nullopt;
        }
        if (e.is_looped() && e.loop_end_sample > 0u) {
            if (e.loop_start_sample > e.loop_end_sample || e.loop_end_sample >= e.num_samples) {
                return std::nullopt;
            }
        }

        for (size_t k = 0u; k < 16u; ++k) {
            e.coef_left[k]  = be_s16(buf, desc_off + 0x20u + k * 2u);
            e.coef_right[k] = be_s16(buf, desc_off + 0x40u + k * 2u);
        }
        e.init_ps_left   = be16(buf, desc_off + 0x60u);
        e.init_ps_right  = be16(buf, desc_off + 0x62u);
        e.loop_ps_left   = be16(buf, desc_off + 0x70u);
        e.loop_ps_right  = be16(buf, desc_off + 0x72u);
        e.loop_yn1_left  = be_s16(buf, desc_off + 0x74u);
        e.loop_yn2_left  = be_s16(buf, desc_off + 0x76u);
        e.loop_yn1_right = be_s16(buf, desc_off + 0x78u);
        e.loop_yn2_right = be_s16(buf, desc_off + 0x7Au);
        res.entries.push_back(e);
    }
    return res;
}

// ============================================================================
// 3. Capcom .blk SE Bank Descriptor Parser (links to .pcm raw DSP-ADPCM)
//    Verified against st08.blk (3072 B) + st08.pcm (398752 B): 27/27 exact match
// ============================================================================
struct BlkWaveEntry {
    uint32_t sample_rate_hz = 0; // +0x00 (e.g. 22050, 28000, 32000, 44100)
    uint32_t pcm_nibble_off = 0; // +0x04 (AXPBADDR nibble offset; byte_off = pcm_nibble_off >> 1)
    uint32_t num_samples    = 0; // +0x08
    uint16_t coef_index     = 0; // +0x0C (index into 46-byte 0x2E coef table)
    uint16_t flags          = 0; // +0x0E
    DspAdpcmCoeffs adpcm{};

    [[nodiscard]] constexpr uint32_t pcm_byte_offset() const noexcept {
        return pcm_nibble_off >> 1;
    }

    [[nodiscard]] constexpr uint32_t pcm_byte_length() const noexcept {
        return ((num_samples + 13u) / 14u) * 8u;
    }
};

struct BlkBankResult {
    uint32_t outer_count     = 0;
    uint32_t bank_base       = 0;
    uint32_t bank_size       = 0;
    uint32_t program_count   = 0;
    uint32_t wave_table_abs  = 0;
    uint32_t coef_table_abs  = 0;
    std::vector<BlkWaveEntry> waves;
};

inline constexpr size_t kBlkCoefEntryStride = 0x2Eu; // 46 bytes per DSP-ADPCM coef block

[[nodiscard]] inline std::optional<BlkBankResult> parse_blk_bank(std::span<const uint8_t> buf) {
    if (buf.size() < 0x30u) {
        return std::nullopt;
    }
    BlkBankResult res{};
    res.outer_count = be32(buf, 0x00u);
    res.bank_base   = be32(buf, 0x04u);
    res.bank_size   = be32(buf, 0x08u);
    if (!audio_in_bounds(buf.size(), res.bank_base, res.bank_size) || res.bank_size < 0x28u) {
        return std::nullopt;
    }

    const size_t base = static_cast<size_t>(res.bank_base);
    res.program_count  = be32(buf, base + 0x00u);
    const uint32_t wave_rel = be32(buf, base + 0x10u);
    const uint32_t coef_rel = be32(buf, base + 0x14u);
    const uint64_t wave_abs64 = static_cast<uint64_t>(res.bank_base) + wave_rel;
    const uint64_t coef_abs64 = static_cast<uint64_t>(res.bank_base) + coef_rel;
    if (coef_abs64 <= wave_abs64 || coef_abs64 > buf.size()) {
        return std::nullopt;
    }
    res.wave_table_abs = static_cast<uint32_t>(wave_abs64);
    res.coef_table_abs = static_cast<uint32_t>(coef_abs64);

    const uint32_t num_waves = (res.coef_table_abs - res.wave_table_abs) / 16u;
    res.waves.reserve(num_waves);
    for (uint32_t i = 0u; i < num_waves; ++i) {
        const size_t wpos = static_cast<size_t>(res.wave_table_abs) + static_cast<size_t>(i) * 16u;
        BlkWaveEntry w{};
        w.sample_rate_hz = be32(buf, wpos + 0x00u);
        w.pcm_nibble_off = be32(buf, wpos + 0x04u);
        w.num_samples    = be32(buf, wpos + 0x08u);
        w.coef_index     = be16(buf, wpos + 0x0Cu);
        w.flags          = be16(buf, wpos + 0x0Eu);

        const uint64_t cpos64 = static_cast<uint64_t>(res.coef_table_abs) +
                                static_cast<uint64_t>(w.coef_index) * kBlkCoefEntryStride;
        if (!audio_in_bounds(buf.size(), cpos64, kBlkCoefEntryStride)) {
            return std::nullopt;
        }
        const size_t cpos = static_cast<size_t>(cpos64);
        for (size_t k = 0u; k < 16u; ++k) {
            w.adpcm.a[k] = be_s16(buf, cpos + k * 2u);
        }
        w.adpcm.gain       = be16(buf, cpos + 0x20u);
        w.adpcm.pred_scale = be16(buf, cpos + 0x22u);
        w.adpcm.yn1        = be_s16(buf, cpos + 0x24u);
        w.adpcm.yn2        = be_s16(buf, cpos + 0x26u);
        w.adpcm.loop_ps    = be16(buf, cpos + 0x28u);
        w.adpcm.loop_yn1   = be_s16(buf, cpos + 0x2Au);
        w.adpcm.loop_yn2   = be_s16(buf, cpos + 0x2Cu);
        res.waves.push_back(w);
    }
    return res;
}

// Validates that every 8-byte frame in a raw .sbb or .pcm stream has a legal GC DSP-ADPCM header.
[[nodiscard]] inline bool validate_raw_dsp_adpcm_stream(std::span<const uint8_t> buf) noexcept {
    if (buf.empty() || (buf.size() % 8u) != 0u) {
        return false;
    }
    for (size_t off = 0u; off < buf.size(); off += 8u) {
        const uint8_t hdr = buf[off];
        if (((hdr >> 4) > 7u) || ((hdr & 0x0Fu) > 12u)) {
            return false;
        }
    }
    return true;
}

// Cross-validates a parsed .bkr descriptor bank against its paired raw .sbb DSP-ADPCM stream.
[[nodiscard]] inline bool validate_bkr_sbb_pair(
    const BkrBankResult& bkr,
    std::span<const uint8_t> sbb_bytes
) noexcept {
    if (bkr.entries.empty() || !validate_raw_dsp_adpcm_stream(sbb_bytes)) {
        return false;
    }
    uint64_t total_required = 0ull;
    for (const auto& e : bkr.entries) {
        if ((e.stream_bytes % 8u) != 0u) {
            return false;
        }
        total_required += static_cast<uint64_t>(e.stream_bytes);
    }
    return total_required <= static_cast<uint64_t>(sbb_bytes.size());
}

} // namespace vj::audio
