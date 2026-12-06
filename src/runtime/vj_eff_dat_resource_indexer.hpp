#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Capcom .eff/.dat Container Chunk Indexer,
// Offset/Alignment Validator, LZSS Bridge & Shift-JIS Text Slice Extractor
// Standalone C++20, zero <windows.h> dependency, zero copyrighted asset bytes.
// Uses distinct EffIdx* identifiers to coexist cleanly with
// vj_dat_eff_parser.hpp, vj_lzs_rle_codecs.hpp, and vj_dvd_fst_vfs.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

inline constexpr uint32_t kEffIdxMaxEntries      = 4096u;
inline constexpr size_t   kEffIdxDefaultMaxOut   = 16u * 1024u * 1024u;
inline constexpr uint8_t  kEffIdxLzss10MagicByte = 0x10u;

enum class EffIdxContainerKind : uint8_t {
    Unknown    = 0u,
    DatTable   = 1u,
    EffArchive = 2u
};

enum class EffIdxStatus : uint8_t {
    Ok                   = 0u,
    EmptyBuffer          = 1u,
    TruncatedHeader      = 2u,
    InvalidEntryCount    = 3u,
    TruncatedTable       = 4u,
    OffsetOutOfBounds    = 5u,
    NonMonotonicOffsets  = 6u,
    AlignmentViolation   = 7u,
    InvalidEntryIndex    = 8u,
    DecompressionFailed  = 9u,
    OutputLimitExceeded  = 10u
};

struct EffIdxChunkEntry {
    uint32_t              index      = 0u;
    std::array<char, 5u>  fourcc{};  // 4 ASCII chars + NUL
    uint32_t              offset     = 0u;
    uint32_t              length     = 0u;
    bool                  aligned_32 = false;
    bool                  is_lzss10  = false;
};

struct EffIdxIndexReport {
    bool                          ok                  = false;
    EffIdxStatus                  status              = EffIdxStatus::EmptyBuffer;
    EffIdxContainerKind           container_kind      = EffIdxContainerKind::Unknown;
    uint32_t                      entry_count         = 0u;
    uint32_t                      table_bytes         = 0u;
    uint32_t                      alignment_warnings  = 0u;
    std::string                   error_message{};
    std::vector<EffIdxChunkEntry> entries{};
};

struct EffIdxExtractResult {
    bool                 ok             = false;
    EffIdxStatus         status         = EffIdxStatus::EmptyBuffer;
    bool                 decompressed   = false;
    std::string          error_message{};
    std::vector<uint8_t> bytes{};
};

struct EffIdxTextSlice {
    uint32_t             chunk_index       = 0u;
    uint32_t             relative_offset   = 0u;
    uint32_t             byte_length       = 0u;
    bool                 has_control_codes = false;
    std::vector<uint8_t> raw_sjis_bytes{};
};

// Optional external LZSS bridge callback (e.g., wiring vj::runtime::decode_lzss10)
using EffIdxLzssDecoderFn = std::function<bool(
    std::span<const uint8_t> encoded,
    size_t max_output_bytes,
    std::vector<uint8_t>& out_decoded
)>;

class VjEffDatResourceIndexer {
public:
    VjEffDatResourceIndexer() = default;

    // Optional bridge override to route LZSS-0x10 decompression through VjLzsRleCodecs.
    void set_lzss_decoder_bridge(EffIdxLzssDecoderFn fn);

    // Parses and validates a big-endian Capcom .dat/.eff table strictly on caller-provided bytes.
    [[nodiscard]] EffIdxIndexReport index_container(
        std::span<const uint8_t> buffer,
        uint32_t required_alignment = 4u
    ) const;

    // Extracts a chunk verbatim (no decompression).
    [[nodiscard]] EffIdxExtractResult extract_chunk_raw(
        std::span<const uint8_t> buffer,
        const EffIdxIndexReport& report,
        uint32_t entry_index
    ) const;

    // Extracts a chunk and automatically decompresses LZSS-0x10 payloads via bridge or built-in decoder.
    [[nodiscard]] EffIdxExtractResult extract_chunk_auto(
        std::span<const uint8_t> buffer,
        const EffIdxIndexReport& report,
        uint32_t entry_index,
        size_t max_output_bytes = kEffIdxDefaultMaxOut
    ) const;

    // Scans a chunk buffer for clean Shift-JIS / ASCII text slices (including <01>..<0F> control codes).
    [[nodiscard]] static std::vector<EffIdxTextSlice> extract_sjis_text_slices(
        std::span<const uint8_t> chunk_bytes,
        uint32_t chunk_index = 0u,
        uint32_t min_slice_bytes = 4u
    );

    // Clean-room LZSS-0x10 codec helpers (for standalone decompression & synthetic test construction).
    [[nodiscard]] static bool is_lzss10_header(std::span<const uint8_t> data) noexcept;
    [[nodiscard]] static std::vector<uint8_t> encode_lzss10_clean(std::span<const uint8_t> raw);
    [[nodiscard]] static bool decode_lzss10_clean(
        std::span<const uint8_t> encoded,
        size_t max_output_bytes,
        std::vector<uint8_t>& out_decoded
    );

private:
    static uint32_t read_be32(const uint8_t* p) noexcept;
    static bool is_valid_fourcc_byte(uint8_t b) noexcept;
    static bool is_sjis_lead(uint8_t b) noexcept;
    static bool is_sjis_trail(uint8_t b) noexcept;

    EffIdxLzssDecoderFn lzss_bridge_{};
};

} // namespace vj::runtime
