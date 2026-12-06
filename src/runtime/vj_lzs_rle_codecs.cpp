#include "vj_lzs_rle_codecs.hpp"

#include <algorithm>
#include <array>

namespace vj::runtime {

namespace {

inline uint32_t read_u32_be(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

inline void push_u32_be(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
}

CodecResult make_error(CodecError code, std::string msg) {
    CodecResult r{};
    r.ok      = false;
    r.error   = code;
    r.message = std::move(msg);
    return r;
}

CodecResult make_ok(std::vector<uint8_t> bytes) {
    CodecResult r{};
    r.ok    = true;
    r.error = CodecError::Ok;
    r.crc32 = compute_crc32(bytes);
    r.data  = std::move(bytes);
    return r;
}

struct MatchResult {
    size_t distance = 0u;
    size_t length   = 0u;
};

MatchResult find_longest_match(
    std::span<const uint8_t> raw,
    size_t pos,
    size_t max_window,
    size_t min_len,
    size_t max_len
) noexcept {
    MatchResult best{};
    if (pos == 0u || pos + min_len > raw.size()) {
        return best;
    }
    const size_t start = (pos > max_window) ? (pos - max_window) : 0u;
    const size_t cap   = std::min(max_len, raw.size() - pos);

    for (size_t cand = pos; cand > start; --cand) {
        const size_t ref = cand - 1u;
        if (raw[ref] != raw[pos]) {
            continue;
        }
        size_t len = 1u;
        while (len < cap && raw[ref + len] == raw[pos + len]) {
            ++len;
        }
        if (len >= min_len && len > best.length) {
            best.length   = len;
            best.distance = pos - ref;
            if (len == cap) {
                break;
            }
        }
    }
    return best;
}

} // namespace

// ============================================================================
// IEEE 802.3 CRC32
// ============================================================================

uint32_t compute_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : data) {
        crc ^= static_cast<uint32_t>(b);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

bool verify_crc32(std::span<const uint8_t> data, uint32_t expected_crc32) noexcept {
    return compute_crc32(data) == expected_crc32;
}

CodecFormat detect_codec_format(std::span<const uint8_t> input) noexcept {
    if (input.size() >= 16u &&
        input[0] == 'Y' && input[1] == 'a' && input[2] == 'z' && input[3] == '0') {
        return CodecFormat::Yaz0;
    }
    if (input.size() >= 4u && input[0] == 0x10u) {
        return CodecFormat::Lzss0x10;
    }
    return CodecFormat::Unknown;
}

// ============================================================================
// Yaz0 ("Yaz0") Codec
// ============================================================================

CodecResult encode_yaz0(std::span<const uint8_t> raw) {
    if (raw.size() > 0xFFFFFFFFu) {
        return make_error(CodecError::OutputLimitExceeded, "Yaz0 input exceeds 32-bit size header");
    }

    std::vector<uint8_t> out;
    out.reserve(16u + raw.size());
    out.push_back('Y');
    out.push_back('a');
    out.push_back('z');
    out.push_back('0');
    push_u32_be(out, static_cast<uint32_t>(raw.size()));
    for (int i = 0; i < 8; ++i) {
        out.push_back(0u);
    }

    size_t pos = 0u;
    while (pos < raw.size()) {
        const size_t flag_idx = out.size();
        out.push_back(0u);
        uint8_t flags = 0u;

        for (int bit = 7; bit >= 0 && pos < raw.size(); --bit) {
            const auto match = find_longest_match(raw, pos, 4096u, 3u, 273u);
            if (match.length >= 3u) {
                const uint16_t dist_enc = static_cast<uint16_t>(match.distance - 1u);
                if (match.length >= 18u) {
                    out.push_back(static_cast<uint8_t>((dist_enc >> 8u) & 0x0Fu));
                    out.push_back(static_cast<uint8_t>(dist_enc & 0xFFu));
                    out.push_back(static_cast<uint8_t>(match.length - 18u));
                } else {
                    const uint8_t nib = static_cast<uint8_t>(match.length - 2u);
                    out.push_back(static_cast<uint8_t>((nib << 4u) | ((dist_enc >> 8u) & 0x0Fu)));
                    out.push_back(static_cast<uint8_t>(dist_enc & 0xFFu));
                }
                pos += match.length;
            } else {
                flags = static_cast<uint8_t>(flags | (1u << static_cast<unsigned>(bit)));
                out.push_back(raw[pos++]);
            }
        }
        out[flag_idx] = flags;
    }

    return make_ok(std::move(out));
}

CodecResult decode_yaz0(std::span<const uint8_t> encoded, CodecLimits limits) {
    if (encoded.size() < 16u ||
        encoded[0] != 'Y' || encoded[1] != 'a' || encoded[2] != 'z' || encoded[3] != '0') {
        return make_error(CodecError::InvalidHeader, "Invalid Yaz0 header magic or length");
    }

    const uint32_t expected_size = read_u32_be(encoded.data() + 4u);
    if (expected_size > limits.max_output_bytes) {
        return make_error(CodecError::OutputLimitExceeded, "Yaz0 declared size exceeds safety limit");
    }

    std::vector<uint8_t> out;
    out.reserve(expected_size);

    size_t src = 16u;
    while (out.size() < expected_size) {
        if (src >= encoded.size()) {
            return make_error(CodecError::TruncatedInput, "Yaz0 stream truncated at group header");
        }
        const uint8_t group = encoded[src++];
        for (int bit = 7; bit >= 0 && out.size() < expected_size; --bit) {
            if ((group & (1u << static_cast<unsigned>(bit))) != 0u) {
                if (src >= encoded.size()) {
                    return make_error(CodecError::TruncatedInput, "Yaz0 stream truncated at literal byte");
                }
                out.push_back(encoded[src++]);
            } else {
                if (src + 2u > encoded.size()) {
                    return make_error(CodecError::TruncatedInput, "Yaz0 stream truncated at back-reference");
                }
                const uint8_t b0 = encoded[src++];
                const uint8_t b1 = encoded[src++];
                const size_t dist = (static_cast<size_t>(b0 & 0x0Fu) << 8u) | static_cast<size_t>(b1);
                const size_t back = dist + 1u;
                size_t len        = static_cast<size_t>(b0 >> 4u);
                if (len == 0u) {
                    if (src >= encoded.size()) {
                        return make_error(CodecError::TruncatedInput, "Yaz0 stream truncated at 3-byte length");
                    }
                    len = static_cast<size_t>(encoded[src++]) + 18u;
                } else {
                    len += 2u;
                }

                if (back > out.size()) {
                    return make_error(CodecError::InvalidBackRef, "Yaz0 back-reference precedes output start");
                }
                if (out.size() + len > expected_size) {
                    return make_error(CodecError::SizeMismatch, "Yaz0 back-reference overflows declared output size");
                }
                for (size_t k = 0u; k < len; ++k) {
                    const uint8_t v = out[out.size() - back];
                    out.push_back(v);
                }
            }
        }
    }

    return make_ok(std::move(out));
}

// ============================================================================
// Nintendo / Capcom LZSS-0x10 Codec
// ============================================================================

CodecResult encode_lzss10(std::span<const uint8_t> raw) {
    if (raw.size() > 0x00FFFFFFu) {
        return make_error(CodecError::OutputLimitExceeded, "LZSS-0x10 input exceeds 24-bit size header");
    }

    std::vector<uint8_t> out;
    out.reserve(4u + raw.size());
    out.push_back(0x10u);
    out.push_back(static_cast<uint8_t>(raw.size() & 0xFFu));
    out.push_back(static_cast<uint8_t>((raw.size() >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((raw.size() >> 16u) & 0xFFu));

    size_t pos = 0u;
    while (pos < raw.size()) {
        const size_t flag_idx = out.size();
        out.push_back(0u);
        uint8_t flags = 0u;

        for (int bit = 7; bit >= 0 && pos < raw.size(); --bit) {
            const auto match = find_longest_match(raw, pos, 4096u, 3u, 18u);
            if (match.length >= 3u) {
                flags = static_cast<uint8_t>(flags | (1u << static_cast<unsigned>(bit)));
                const uint16_t disp = static_cast<uint16_t>(match.distance - 1u);
                const uint8_t  len_nib = static_cast<uint8_t>(match.length - 3u);
                out.push_back(static_cast<uint8_t>((len_nib << 4u) | ((disp >> 8u) & 0x0Fu)));
                out.push_back(static_cast<uint8_t>(disp & 0xFFu));
                pos += match.length;
            } else {
                out.push_back(raw[pos++]);
            }
        }
        out[flag_idx] = flags;
    }

    return make_ok(std::move(out));
}

CodecResult decode_lzss10(std::span<const uint8_t> encoded, CodecLimits limits) {
    if (encoded.size() < 4u || encoded[0] != 0x10u) {
        return make_error(CodecError::InvalidHeader, "Invalid LZSS-0x10 magic byte or length");
    }

    const uint32_t expected_size = static_cast<uint32_t>(encoded[1]) |
                                   (static_cast<uint32_t>(encoded[2]) << 8u) |
                                   (static_cast<uint32_t>(encoded[3]) << 16u);
    if (expected_size > limits.max_output_bytes) {
        return make_error(CodecError::OutputLimitExceeded, "LZSS-0x10 declared size exceeds safety limit");
    }

    std::vector<uint8_t> out;
    out.reserve(expected_size);

    size_t src = 4u;
    while (out.size() < expected_size) {
        if (src >= encoded.size()) {
            return make_error(CodecError::TruncatedInput, "LZSS-0x10 stream truncated at flag byte");
        }
        const uint8_t flags = encoded[src++];
        for (int bit = 7; bit >= 0 && out.size() < expected_size; --bit) {
            if ((flags & (1u << static_cast<unsigned>(bit))) == 0u) {
                if (src >= encoded.size()) {
                    return make_error(CodecError::TruncatedInput, "LZSS-0x10 stream truncated at literal");
                }
                out.push_back(encoded[src++]);
            } else {
                if (src + 2u > encoded.size()) {
                    return make_error(CodecError::TruncatedInput, "LZSS-0x10 stream truncated at token");
                }
                const uint8_t b0   = encoded[src++];
                const uint8_t b1   = encoded[src++];
                const size_t  len  = static_cast<size_t>(b0 >> 4u) + 3u;
                const size_t  back = ((static_cast<size_t>(b0 & 0x0Fu) << 8u) | static_cast<size_t>(b1)) + 1u;

                if (back > out.size()) {
                    return make_error(CodecError::InvalidBackRef, "LZSS-0x10 back-reference precedes output start");
                }
                if (out.size() + len > expected_size) {
                    return make_error(CodecError::SizeMismatch, "LZSS-0x10 back-reference overflows declared size");
                }
                for (size_t k = 0u; k < len; ++k) {
                    const uint8_t v = out[out.size() - back];
                    out.push_back(v);
                }
            }
        }
    }

    return make_ok(std::move(out));
}

// ============================================================================
// PackBits-Style RLE Codec
// ============================================================================

CodecResult encode_packbits_rle(std::span<const uint8_t> raw) {
    std::vector<uint8_t> out;
    out.reserve(raw.size() + (raw.size() / 64u) + 4u);

    size_t i = 0u;
    while (i < raw.size()) {
        // Check for a run of >= 3 identical bytes
        size_t run = 1u;
        while (i + run < raw.size() && run < 128u && raw[i + run] == raw[i]) {
            ++run;
        }
        if (run >= 3u) {
            const int8_t hdr = static_cast<int8_t>(1 - static_cast<int32_t>(run));
            out.push_back(static_cast<uint8_t>(hdr));
            out.push_back(raw[i]);
            i += run;
            continue;
        }

        // Accumulate literal run up to 128 bytes
        const size_t lit_start = i;
        size_t lit_len = 0u;
        while (i < raw.size() && lit_len < 128u) {
            if (i + 2u < raw.size() && raw[i] == raw[i + 1u] && raw[i] == raw[i + 2u]) {
                break;
            }
            ++i;
            ++lit_len;
        }
        out.push_back(static_cast<uint8_t>(lit_len - 1u));
        out.insert(out.end(), raw.begin() + static_cast<std::ptrdiff_t>(lit_start),
                   raw.begin() + static_cast<std::ptrdiff_t>(lit_start + lit_len));
    }

    return make_ok(std::move(out));
}

CodecResult decode_packbits_rle(std::span<const uint8_t> encoded, CodecLimits limits) {
    std::vector<uint8_t> out;
    size_t src = 0u;

    while (src < encoded.size()) {
        const int8_t hdr = static_cast<int8_t>(encoded[src++]);
        if (hdr == -128) {
            continue; // PackBits NOP
        }
        if (hdr >= 0) {
            const size_t count = static_cast<size_t>(hdr) + 1u;
            if (src + count > encoded.size()) {
                return make_error(CodecError::TruncatedInput, "PackBits literal run truncated");
            }
            if (out.size() + count > limits.max_output_bytes) {
                return make_error(CodecError::OutputLimitExceeded, "PackBits decoded output exceeds safety limit");
            }
            out.insert(out.end(), encoded.begin() + static_cast<std::ptrdiff_t>(src),
                       encoded.begin() + static_cast<std::ptrdiff_t>(src + count));
            src += count;
        } else {
            const size_t count = static_cast<size_t>(1 - static_cast<int32_t>(hdr));
            if (src >= encoded.size()) {
                return make_error(CodecError::TruncatedInput, "PackBits repeat run missing payload byte");
            }
            if (out.size() + count > limits.max_output_bytes) {
                return make_error(CodecError::OutputLimitExceeded, "PackBits decoded output exceeds safety limit");
            }
            const uint8_t val = encoded[src++];
            out.insert(out.end(), count, val);
        }
    }

    return make_ok(std::move(out));
}

} // namespace vj::runtime
