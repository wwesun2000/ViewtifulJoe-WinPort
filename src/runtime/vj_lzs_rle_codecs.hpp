#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

enum class CodecFormat : uint8_t {
    Unknown     = 0u,
    Yaz0        = 1u, // "Yaz0" big-endian 16-byte header
    Lzss0x10    = 2u, // Nintendo/Capcom LZSS-0x10 (0x10 + 24-bit LE size)
    PackBitsRle = 3u  // PackBits-style run-length encoding
};

enum class CodecError : uint8_t {
    Ok                  = 0u,
    InvalidHeader       = 1u,
    TruncatedInput      = 2u,
    OutputLimitExceeded = 3u,
    InvalidBackRef      = 4u,
    SizeMismatch        = 5u
};

struct CodecLimits {
    size_t max_output_bytes = 64u * 1024u * 1024u; // Anti-OOM fuzz protection cap
};

struct CodecResult {
    bool                 ok       = false;
    CodecError           error    = CodecError::Ok;
    std::string          message{};
    std::vector<uint8_t> data{};
    uint32_t             crc32    = 0u;
};

// IEEE 802.3 CRC32 utilities
[[nodiscard]] uint32_t compute_crc32(std::span<const uint8_t> data) noexcept;
[[nodiscard]] bool verify_crc32(std::span<const uint8_t> data, uint32_t expected_crc32) noexcept;

// Header magic sniffer (returns Yaz0 or Lzss0x10 if recognized, else Unknown)
[[nodiscard]] CodecFormat detect_codec_format(std::span<const uint8_t> input) noexcept;

// Yaz0 ("Yaz0") encoder & bounds-checked decoder
[[nodiscard]] CodecResult encode_yaz0(std::span<const uint8_t> raw);
[[nodiscard]] CodecResult decode_yaz0(std::span<const uint8_t> encoded, CodecLimits limits = {});

// Nintendo/Capcom LZSS-0x10 encoder & bounds-checked decoder
[[nodiscard]] CodecResult encode_lzss10(std::span<const uint8_t> raw);
[[nodiscard]] CodecResult decode_lzss10(std::span<const uint8_t> encoded, CodecLimits limits = {});

// PackBits-style RLE encoder & bounds-checked decoder
[[nodiscard]] CodecResult encode_packbits_rle(std::span<const uint8_t> raw);
[[nodiscard]] CodecResult decode_packbits_rle(std::span<const uint8_t> encoded, CodecLimits limits = {});

} // namespace vj::runtime
