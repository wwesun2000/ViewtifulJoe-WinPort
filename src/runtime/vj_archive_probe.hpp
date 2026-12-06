#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::runtime {

class IsoStreamReader;

enum class ArchiveFormatKind : int {
    Unknown = 0,
    CloverDatTable,
    TplTexture,
    LzsCompressed,
    Yaz0Compressed,
    OpeningBanner,
    H4mMovie,
    Gvfj08DatTwoSegment,
    CardTexRaw,
    EffSpriteBank,
    BkrAudioBank,
    BlkSeBank,
    BinEntityPack,
    Mt2MotionTable
};

struct DatSubEntry {
    uint32_t    index  = 0;
    uint32_t    offset = 0;
    uint32_t    size   = 0;
    std::string tag;
};

struct ArchiveProbeResult {
    ArchiveFormatKind        format = ArchiveFormatKind::Unknown;
    std::string              format_name;
    uint32_t                 total_bytes = 0;
    std::vector<DatSubEntry> entries;
    uint32_t                 declared_uncompressed_size = 0;
    uint32_t                 ascii_run_count = 0;
    uint32_t                 shift_jis_pair_count = 0;

    // GVFJ08 two-segment .dat / .eff / .tpl / .bin / .mt2 metadata
    uint32_t                 mram_segment_size = 0;
    uint32_t                 mram_entry_count  = 0;
    uint32_t                 aram_segment_size = 0;
    uint32_t                 aram_entry_count  = 0;
    uint32_t                 tpl_image_count   = 0;
    uint32_t                 tpl_primary_width  = 0;
    uint32_t                 tpl_primary_height = 0;
    uint32_t                 tpl_primary_format = 0;
    uint32_t                 eff_entry_count    = 0;
    bool                     has_ci4_message_strip = false;
    bool                     tpl_valid             = false;
    uint32_t                 bin_entry_count       = 0;
    uint32_t                 mt2_motion_count      = 0;
};

class ArchiveProbe {
public:
    static const char* format_name(ArchiveFormatKind kind) noexcept;

    // Inspects a raw file buffer (e.g. /data/*.dat, /core/*mes.eff, /pld/*.tpl, /pld/*.bin, /pld/*.mt2)
    // and classifies its container/codec.
    static ArchiveProbeResult probe_buffer(const uint8_t* data, size_t size);

    // On-demand FST asset metadata probe for .dat/.eff/.tpl/.bin/.mt2/.h4m/.bkr/.blk without modifying IsoStreamReader ABI.
    static ArchiveProbeResult probe_fst_asset(const IsoStreamReader& iso, const std::string& fst_path, size_t max_bytes = 1048576u);

    // Parses a Clover/Capcom DAT table: [count:u32_be][offsets[count]:u32_be][tags[count]:4char].
    static bool parse_clover_dat(const uint8_t* data, size_t size, std::vector<DatSubEntry>& out_entries);

    // Generic Capcom LZS bitstream decompressor (and test encoder for deterministic unit tests).
    static std::vector<uint8_t> lzs_decode(const uint8_t* src, size_t src_len);
    static std::vector<uint8_t> lzs_encode_literal(const uint8_t* raw, size_t raw_len);

    // Standard GameCube Nintendo Yaz0 ("Yaz0") decompressor.
    static std::vector<uint8_t> yaz0_decode(const uint8_t* src, size_t src_len);
};

} // namespace vj::runtime
