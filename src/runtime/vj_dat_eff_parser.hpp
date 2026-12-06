#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08 Rev 0) — Unified Clean-Room C++20 Asset Parser
// Covers:
//   1. GVFJ08 .dat Two-Segment Container (MRAM + ARAM) & Raw cardtex.dat Detector
//   2. GVFJ08 .eff Sprite / Pre-rendered Message Banner Bank (*mes.eff & .dat Slot 2)
//   3. Standard GameCube .tpl (0x0020AF30) Image/Palette Metadata & Tile Math
//   4. Non-Invasive Milestone 4 L10n Overlay Control-Code Markup Parser
//   5. GVFJ08 .bin (32-Byte Aligned Offset-Table Pack) & .mt2 (Motion Table)
//
// Zero external dependencies, complete implementation, clean under -Wall -Wextra -Werror / /W4.
// ============================================================================

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::formats {

// ----------------------------------------------------------------------------
// Bounds & Big-Endian Helpers (Overflow-Safe)
// ----------------------------------------------------------------------------
[[nodiscard]] constexpr bool span_in_bounds(size_t buf_size, uint64_t offset, uint64_t length) noexcept {
    if (offset > static_cast<uint64_t>(buf_size)) {
        return false;
    }
    return length <= static_cast<uint64_t>(buf_size) - offset;
}

[[nodiscard]] constexpr uint16_t read_be16(std::span<const uint8_t> buf, size_t off) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(buf[off]) << 8) |
                                 static_cast<uint16_t>(buf[off + 1]));
}

[[nodiscard]] constexpr uint32_t read_be32(std::span<const uint8_t> buf, size_t off) noexcept {
    return (static_cast<uint32_t>(buf[off + 0]) << 24) |
           (static_cast<uint32_t>(buf[off + 1]) << 16) |
           (static_cast<uint32_t>(buf[off + 2]) << 8) |
           static_cast<uint32_t>(buf[off + 3]);
}

// ----------------------------------------------------------------------------
// 1. GameCube TPL (0x0020AF30) Metadata & Tile-Size Parser
// ----------------------------------------------------------------------------
inline constexpr uint32_t kTplMagic = 0x0020AF30u;

enum class GxTexFormat : uint32_t {
    I4     = 0x00u,
    I8     = 0x01u,
    IA4    = 0x02u,
    IA8    = 0x03u,
    RGB565 = 0x04u,
    RGB5A3 = 0x05u,
    RGBA8  = 0x06u,
    CI4    = 0x08u,
    CI8    = 0x09u,
    CI14X2 = 0x0Au,
    CMPR   = 0x0Eu
};

enum class GxTlutFormat : uint32_t {
    IA8    = 0x00u,
    RGB565 = 0x01u,
    RGB5A3 = 0x02u
};

[[nodiscard]] constexpr const char* gx_tex_format_name(uint32_t fmt) noexcept {
    switch (static_cast<GxTexFormat>(fmt)) {
        case GxTexFormat::I4:     return "I4";
        case GxTexFormat::I8:     return "I8";
        case GxTexFormat::IA4:    return "IA4";
        case GxTexFormat::IA8:    return "IA8";
        case GxTexFormat::RGB565: return "RGB565";
        case GxTexFormat::RGB5A3: return "RGB5A3";
        case GxTexFormat::RGBA8:  return "RGBA8";
        case GxTexFormat::CI4:    return "CI4";
        case GxTexFormat::CI8:    return "CI8";
        case GxTexFormat::CI14X2: return "CI14X2";
        case GxTexFormat::CMPR:   return "CMPR";
        default:                  return "UNKNOWN";
    }
}

[[nodiscard]] constexpr const char* gx_tlut_format_name(uint32_t fmt) noexcept {
    switch (static_cast<GxTlutFormat>(fmt)) {
        case GxTlutFormat::IA8:    return "IA8";
        case GxTlutFormat::RGB565: return "RGB565";
        case GxTlutFormat::RGB5A3: return "RGB5A3";
        default:                   return "UNKNOWN";
    }
}

// Computes exact GameCube GX tiled texture payload size in bytes.
[[nodiscard]] constexpr uint32_t gx_tiled_texture_bytes(uint16_t width, uint16_t height, uint32_t fmt) noexcept {
    if (width == 0u || height == 0u) {
        return 0u;
    }
    uint32_t tw = 4u;
    uint32_t th = 4u;
    uint32_t tile_bytes = 32u;
    switch (static_cast<GxTexFormat>(fmt)) {
        case GxTexFormat::I4:
        case GxTexFormat::CI4:
        case GxTexFormat::CMPR:
            tw = 8u; th = 8u; tile_bytes = 32u; break;
        case GxTexFormat::I8:
        case GxTexFormat::IA4:
        case GxTexFormat::CI8:
            tw = 8u; th = 4u; tile_bytes = 32u; break;
        case GxTexFormat::IA8:
        case GxTexFormat::RGB565:
        case GxTexFormat::RGB5A3:
        case GxTexFormat::CI14X2:
            tw = 4u; th = 4u; tile_bytes = 32u; break;
        case GxTexFormat::RGBA8:
            tw = 4u; th = 4u; tile_bytes = 64u; break;
        default:
            return 0u;
    }
    const uint64_t bx = (static_cast<uint64_t>(width) + tw - 1ull) / tw;
    const uint64_t by = (static_cast<uint64_t>(height) + th - 1ull) / th;
    const uint64_t total = bx * by * tile_bytes;
    if (total > static_cast<uint64_t>((std::numeric_limits<uint32_t>::max)())) {
        return 0u;
    }
    return static_cast<uint32_t>(total);
}

struct TplPaletteInfo {
    uint16_t entry_count = 0;
    uint8_t  unpacked    = 0;
    uint32_t format      = 0;
    uint32_t data_offset = 0; // Relative to TPL start
};

struct TplImageInfo {
    uint32_t index       = 0;
    uint16_t height      = 0;
    uint16_t width       = 0;
    uint32_t format      = 0;
    uint32_t data_offset = 0; // Relative to TPL start
    uint32_t data_bytes  = 0; // Exact GX tiled size
    uint32_t wrap_s      = 0;
    uint32_t wrap_t      = 0;
    uint32_t min_filter  = 0;
    uint32_t mag_filter  = 0;
    std::optional<TplPaletteInfo> palette;
};

struct TplArchiveInfo {
    uint32_t num_images   = 0;
    uint32_t table_offset = 0;
    std::vector<TplImageInfo> images;
};

[[nodiscard]] inline std::optional<TplArchiveInfo> parse_tpl_metadata(std::span<const uint8_t> buf) {
    if (buf.size() < 12u || read_be32(buf, 0u) != kTplMagic) {
        return std::nullopt;
    }
    TplArchiveInfo info{};
    info.num_images   = read_be32(buf, 4u);
    info.table_offset = read_be32(buf, 8u);
    if (info.num_images == 0u || info.num_images > 1024u || info.table_offset < 12u) {
        return std::nullopt;
    }
    const uint64_t tbl_bytes = static_cast<uint64_t>(info.num_images) * 8ull;
    if (!span_in_bounds(buf.size(), info.table_offset, tbl_bytes)) {
        return std::nullopt;
    }

    info.images.reserve(info.num_images);
    for (uint32_t i = 0; i < info.num_images; ++i) {
        const size_t entry_pos = static_cast<size_t>(info.table_offset) + static_cast<size_t>(i) * 8u;
        const uint32_t img_off = read_be32(buf, entry_pos + 0u);
        const uint32_t pal_off = read_be32(buf, entry_pos + 4u);
        if (img_off < 12u || !span_in_bounds(buf.size(), img_off, 36ull)) {
            return std::nullopt;
        }

        TplImageInfo img{};
        img.index       = i;
        img.height      = read_be16(buf, img_off + 0u);
        img.width       = read_be16(buf, img_off + 2u);
        img.format      = read_be32(buf, img_off + 4u);
        img.data_offset = read_be32(buf, img_off + 8u);
        img.wrap_s      = read_be32(buf, img_off + 12u);
        img.wrap_t      = read_be32(buf, img_off + 16u);
        img.min_filter  = read_be32(buf, img_off + 20u);
        img.mag_filter  = read_be32(buf, img_off + 24u);
        img.data_bytes  = gx_tiled_texture_bytes(img.width, img.height, img.format);

        // Enforce GameCube GX hardware dimension bounds (1..1024) and payload range
        if (img.width == 0u || img.height == 0u || img.width > 1024u || img.height > 1024u) {
            return std::nullopt;
        }
        if (img.data_offset < 12u || img.data_bytes == 0u ||
            !span_in_bounds(buf.size(), img.data_offset, img.data_bytes)) {
            return std::nullopt;
        }
        // Validate optional mipmap chain bounds when max_lod (img_off + 33) > min_lod (img_off + 32)
        const uint8_t min_lod = buf[img_off + 32u];
        const uint8_t max_lod = buf[img_off + 33u];
        if (max_lod > min_lod) {
            if (max_lod > 10u) {
                return std::nullopt;
            }
            uint64_t mip_total = 0ull;
            uint16_t mw = img.width;
            uint16_t mh = img.height;
            for (uint8_t lvl = 0u; lvl <= max_lod; ++lvl) {
                mip_total += gx_tiled_texture_bytes(mw, mh, img.format);
                mw = (mw > 1u) ? static_cast<uint16_t>(mw >> 1u) : 1u;
                mh = (mh > 1u) ? static_cast<uint16_t>(mh >> 1u) : 1u;
            }
            if (!span_in_bounds(buf.size(), img.data_offset, mip_total)) {
                return std::nullopt;
            }
        }

        if (pal_off != 0u) {
            if (pal_off < 12u || !span_in_bounds(buf.size(), pal_off, 12ull)) {
                return std::nullopt;
            }
            TplPaletteInfo pal{};
            pal.entry_count = read_be16(buf, pal_off + 0u);
            pal.unpacked    = buf[pal_off + 2u];
            pal.format      = read_be32(buf, pal_off + 4u);
            pal.data_offset = read_be32(buf, pal_off + 8u);
            // Enforce valid GX TLUT format (0=IA8, 1=RGB565, 2=RGB5A3) and entry count bounds
            if (pal.format > 2u || pal.entry_count == 0u || pal.entry_count > 16384u) {
                return std::nullopt;
            }
            if (pal.data_offset < 12u ||
                !span_in_bounds(buf.size(), pal.data_offset, static_cast<uint64_t>(pal.entry_count) * 2ull)) {
                return std::nullopt;
            }
            img.palette = pal;
        }
        info.images.push_back(std::move(img));
    }
    return info;
}

// ----------------------------------------------------------------------------
// 2. GVFJ08 .eff Sprite / Pre-rendered Message Banner Bank Parser
//    Used by standalone *mes.eff files (st040mes.eff, st611mes.eff) AND by
//    MRAM Slot 2 inside option.dat / title00.dat (bound via sub_800C4DCC).
// ----------------------------------------------------------------------------
struct EffSpriteMeta {
    uint16_t width        = 0; // +0x00 (matches embedded TPL width)
    uint16_t height       = 0; // +0x02 (matches embedded TPL height)
    uint16_t pivot_x      = 0; // +0x04 (center X, typically width / 2)
    uint16_t pivot_y      = 0; // +0x06 (center Y, typically height / 2)
    uint16_t flags        = 0; // +0x08
    uint16_t format_hint  = 0; // +0x0A
};

struct EffBankEntry {
    uint16_t sprite_id   = 0;
    uint16_t reserved    = 0;
    uint32_t tpl_offset  = 0; // Relative to EFF bank start
    uint32_t meta_offset = 0; // Relative to EFF bank start
    EffSpriteMeta meta{};
    std::optional<TplArchiveInfo> tpl;
};

struct EffBankResult {
    uint32_t terminator_offset = 0;
    std::vector<EffBankEntry> entries;
};

[[nodiscard]] inline std::optional<EffBankResult> parse_eff_bank(std::span<const uint8_t> buf) {
    if (buf.size() < 32u || buf.size() > static_cast<size_t>((std::numeric_limits<uint32_t>::max)())) {
        return std::nullopt;
    }
    EffBankResult res{};
    size_t pos = 0u;
    bool found_term = false;

    while (pos + 16u <= buf.size()) {
        const uint16_t sid = read_be16(buf, pos + 0u);
        if (sid == 0xFFFFu) {
            res.terminator_offset = static_cast<uint32_t>(pos);
            found_term = true;
            break;
        }
        EffBankEntry e{};
        e.sprite_id   = sid;
        e.reserved    = read_be16(buf, pos + 2u);
        e.tpl_offset  = read_be32(buf, pos + 4u);
        e.meta_offset = read_be32(buf, pos + 8u);

        // Reject degenerate entries that reference neither metadata nor texture payload.
        if (e.tpl_offset == 0u && e.meta_offset == 0u) {
            return std::nullopt;
        }
        if (e.meta_offset != 0u) {
            if (!span_in_bounds(buf.size(), e.meta_offset, 12ull)) {
                return std::nullopt;
            }
            e.meta.width       = read_be16(buf, e.meta_offset + 0u);
            e.meta.height      = read_be16(buf, e.meta_offset + 2u);
            e.meta.pivot_x     = read_be16(buf, e.meta_offset + 4u);
            e.meta.pivot_y     = read_be16(buf, e.meta_offset + 6u);
            e.meta.flags       = read_be16(buf, e.meta_offset + 8u);
            e.meta.format_hint = read_be16(buf, e.meta_offset + 10u);
            if (e.meta.width > 4096u || e.meta.height > 4096u) {
                return std::nullopt;
            }
        }
        if (e.tpl_offset != 0u) {
            if (!span_in_bounds(buf.size(), e.tpl_offset, 12ull)) {
                return std::nullopt;
            }
            e.tpl = parse_tpl_metadata(buf.subspan(e.tpl_offset));
            if (!e.tpl.has_value()) {
                return std::nullopt;
            }
        }
        res.entries.push_back(std::move(e));
        pos += 16u;
        if (res.entries.size() > 4096u) {
            return std::nullopt;
        }
    }

    if (!found_term || res.entries.empty()) {
        return std::nullopt;
    }

    // Ensure no payload or metadata pointer aliases the entry directory or terminator record.
    const uint64_t table_end = static_cast<uint64_t>(res.terminator_offset) + 16ull;
    for (const auto& entry : res.entries) {
        if (entry.meta_offset != 0u && static_cast<uint64_t>(entry.meta_offset) < table_end) {
            return std::nullopt;
        }
        if (entry.tpl_offset != 0u && static_cast<uint64_t>(entry.tpl_offset) < table_end) {
            return std::nullopt;
        }
    }
    return res;
}

// ----------------------------------------------------------------------------
// 3. GVFJ08 .dat Two-Segment (MRAM + ARAM) Container & Raw cardtex.dat Detector
// ----------------------------------------------------------------------------
inline constexpr size_t kDatOuterHeaderBytes = 0x20u;
inline constexpr size_t kCardTexBannerBytes  = 96u * 32u * 2u; // 6144 bytes (RGB5A3)
inline constexpr size_t kCardTexIconBytes    = 32u * 32u * 2u; // 2048 bytes (RGB5A3)
inline constexpr size_t kCardTexTotalBytes   = kCardTexBannerBytes + kCardTexIconBytes; // 8192 bytes

struct DatOuterHeader {
    uint32_t total_file_size   = 0; // +0x00
    uint32_t total_entry_count = 0; // +0x04
    uint32_t mram_segment_size = 0; // +0x08
    uint32_t mram_entry_count  = 0; // +0x0C
    uint32_t aram_segment_size = 0; // +0x10
    uint32_t aram_entry_count  = 0; // +0x14
};

struct DatSlotEntry {
    uint32_t slot_id     = 0; // Even game slot ID: 2, 4, 6, ...
    uint32_t index       = 0; // 0-based TOC index: (slot_id - 2) >> 1
    bool     is_aram     = false;
    uint32_t seg_offset  = 0; // Offset within MRAM or ARAM segment
    uint32_t file_offset = 0; // Absolute offset within .dat file
    uint32_t size        = 0;
};

struct DatArchiveResult {
    DatOuterHeader outer{};
    uint32_t inner_mram_count = 0;
    uint32_t inner_aram_count = 0;
    std::vector<DatSlotEntry> slots;
};

// Detects raw 8192-byte GameCube Memory Card Banner (96x32 RGB5A3) + Icon (32x32 RGB5A3)
// such as cardtex.dat (NOT a 32-byte-header .dat container).
[[nodiscard]] inline bool is_raw_cardtex_blob(std::span<const uint8_t> buf) noexcept {
    if (buf.size() != kCardTexTotalBytes) {
        return false;
    }
    // Reject if it happens to have a valid 32-byte .dat outer header matching file size
    if (read_be32(buf, 0u) == static_cast<uint32_t>(buf.size())) {
        return false;
    }
    return true;
}

[[nodiscard]] inline std::optional<DatArchiveResult> parse_gvfj08_dat(std::span<const uint8_t> buf) {
    if (buf.size() < kDatOuterHeaderBytes + 8u ||
        buf.size() > static_cast<size_t>((std::numeric_limits<uint32_t>::max)())) {
        return std::nullopt;
    }
    DatArchiveResult res{};
    res.outer.total_file_size   = read_be32(buf, 0x00u);
    res.outer.total_entry_count = read_be32(buf, 0x04u);
    res.outer.mram_segment_size = read_be32(buf, 0x08u);
    res.outer.mram_entry_count  = read_be32(buf, 0x0Cu);
    res.outer.aram_segment_size = read_be32(buf, 0x10u);
    res.outer.aram_entry_count  = read_be32(buf, 0x14u);

    if (res.outer.total_file_size != static_cast<uint32_t>(buf.size())) {
        return std::nullopt;
    }
    // MRAM segment must hold at least the 8-byte inner TOC header.
    if (res.outer.mram_segment_size < 8u) {
        return std::nullopt;
    }
    if (!span_in_bounds(buf.size(), kDatOuterHeaderBytes, res.outer.mram_segment_size)) {
        return std::nullopt;
    }
    const uint64_t aram_base64 = static_cast<uint64_t>(kDatOuterHeaderBytes) + res.outer.mram_segment_size;
    if (!span_in_bounds(buf.size(), aram_base64, res.outer.aram_segment_size)) {
        return std::nullopt;
    }

    const size_t mram_base = kDatOuterHeaderBytes;
    const size_t aram_base = static_cast<size_t>(aram_base64);

    res.inner_mram_count = read_be32(buf, mram_base + 0u);
    res.inner_aram_count = read_be32(buf, mram_base + 4u);
    const uint64_t total_toc = static_cast<uint64_t>(res.inner_mram_count) + res.inner_aram_count;
    if (total_toc == 0u || total_toc > 512u) {
        return std::nullopt;
    }
    if (res.inner_aram_count > 0u && res.outer.aram_segment_size == 0u) {
        return std::nullopt;
    }
    const uint64_t toc_bytes = 8ull + total_toc * 8ull;
    if (toc_bytes > static_cast<uint64_t>(res.outer.mram_segment_size)) {
        return std::nullopt;
    }

    res.slots.reserve(static_cast<size_t>(total_toc));
    for (uint64_t i = 0; i < total_toc; ++i) {
        const size_t toc_pos = mram_base + 8u + static_cast<size_t>(i) * 8u;
        DatSlotEntry s{};
        s.index      = static_cast<uint32_t>(i);
        s.slot_id    = static_cast<uint32_t>(2u + i * 2u);
        s.is_aram    = (i >= res.inner_mram_count);
        s.seg_offset = read_be32(buf, toc_pos + 0u);
        s.size       = read_be32(buf, toc_pos + 4u);
        const size_t   seg_base  = s.is_aram ? aram_base : mram_base;
        const uint32_t seg_limit = s.is_aram ? res.outer.aram_segment_size : res.outer.mram_segment_size;
        if (!span_in_bounds(seg_limit, s.seg_offset, s.size)) {
            return std::nullopt;
        }
        // Non-empty MRAM payloads must not overlap the inner TOC table itself.
        if (!s.is_aram && s.size > 0u && static_cast<uint64_t>(s.seg_offset) < toc_bytes) {
            return std::nullopt;
        }
        const uint64_t abs_off = static_cast<uint64_t>(seg_base) + s.seg_offset;
        if (!span_in_bounds(buf.size(), abs_off, s.size)) {
            return std::nullopt;
        }
        s.file_offset = static_cast<uint32_t>(abs_off);
        res.slots.push_back(s);
    }
    return res;
}

// ----------------------------------------------------------------------------
// 4. Non-Invasive L10n Overlay Control-Code Markup Parser (Milestone 4)
//    Because GVFJ08 *mes.eff files are pre-rendered 44x368 CI4 TPL banners
//    rather than text scripts, HD localization uses external UTF-8 overlay
//    tables keyed by (bank_name, sprite_id) with lightweight markup tags:
//      [NL]          -> line break
//      [PAGE]        -> page break
//      [WAIT=N]      -> pause N frames
//      [COLOR=#RRGGBB] -> text RGBA color switch
//      [CHOICE]      -> selectable menu option marker
// ----------------------------------------------------------------------------
enum class OverlayTokenKind : uint8_t {
    Text = 0,
    NewLine,
    PageBreak,
    WaitFrames,
    ColorChange,
    ChoiceMarker
};

struct OverlayToken {
    OverlayTokenKind kind = OverlayTokenKind::Text;
    std::string      text;
    uint32_t         param = 0; // Wait frames or 0xRRGGBB color
};

[[nodiscard]] inline std::vector<OverlayToken> parse_l10n_overlay_markup(std::string_view src) {
    std::vector<OverlayToken> tokens;
    size_t i = 0u;
    std::string accum;

    auto flush_text = [&]() {
        if (!accum.empty()) {
            tokens.push_back(OverlayToken{OverlayTokenKind::Text, std::move(accum), 0u});
            accum.clear();
        }
    };

    while (i < src.size()) {
        if (src[i] == '[') {
            const size_t close = src.find(']', i + 1u);
            if (close != std::string_view::npos) {
                const std::string_view tag = src.substr(i + 1u, close - i - 1u);
                if (tag == "NL") {
                    flush_text();
                    tokens.push_back(OverlayToken{OverlayTokenKind::NewLine, {}, 0u});
                    i = close + 1u;
                    continue;
                }
                if (tag == "PAGE") {
                    flush_text();
                    tokens.push_back(OverlayToken{OverlayTokenKind::PageBreak, {}, 0u});
                    i = close + 1u;
                    continue;
                }
                if (tag == "CHOICE") {
                    flush_text();
                    tokens.push_back(OverlayToken{OverlayTokenKind::ChoiceMarker, {}, 0u});
                    i = close + 1u;
                    continue;
                }
                if (tag.starts_with("WAIT=")) {
                    flush_text();
                    uint32_t frames = 0u;
                    for (char c : tag.substr(5u)) {
                        if (c >= '0' && c <= '9') {
                            frames = frames * 10u + static_cast<uint32_t>(c - '0');
                        }
                    }
                    tokens.push_back(OverlayToken{OverlayTokenKind::WaitFrames, {}, frames});
                    i = close + 1u;
                    continue;
                }
                if (tag.starts_with("COLOR=#") && tag.size() == 13u) {
                    flush_text();
                    uint32_t rgb = 0u;
                    for (char c : tag.substr(7u)) {
                        rgb <<= 4;
                        if (c >= '0' && c <= '9') rgb |= static_cast<uint32_t>(c - '0');
                        else if (c >= 'A' && c <= 'F') rgb |= static_cast<uint32_t>(c - 'A' + 10);
                        else if (c >= 'a' && c <= 'f') rgb |= static_cast<uint32_t>(c - 'a' + 10);
                    }
                    tokens.push_back(OverlayToken{OverlayTokenKind::ColorChange, {}, rgb});
                    i = close + 1u;
                    continue;
                }
            }
        }
        accum.push_back(src[i++]);
    }
    flush_text();
    return tokens;
}

// ----------------------------------------------------------------------------
// 5. Built-in Synthetic Unit Test Suite (Header-Only, Zero Assets Required)
// ----------------------------------------------------------------------------
[[nodiscard]] inline bool run_synthetic_self_tests() {
    auto push_be16 = [](std::vector<uint8_t>& v, uint16_t x) {
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
        v.push_back(static_cast<uint8_t>(x & 0xFFu));
    };
    auto push_be32 = [](std::vector<uint8_t>& v, uint32_t x) {
        v.push_back(static_cast<uint8_t>((x >> 24) & 0xFFu));
        v.push_back(static_cast<uint8_t>((x >> 16) & 0xFFu));
        v.push_back(static_cast<uint8_t>((x >> 8) & 0xFFu));
        v.push_back(static_cast<uint8_t>(x & 0xFFu));
    };

    // Test 1: Synthetic TPL (8x8 I4 = 32 bytes payload)
    std::vector<uint8_t> tpl;
    push_be32(tpl, kTplMagic);
    push_be32(tpl, 1u);    // num_images
    push_be32(tpl, 0x0Cu); // table_offset
    push_be32(tpl, 0x20u); // img_hdr_off
    push_be32(tpl, 0u);    // no palette
    tpl.resize(0x20u, 0u);
    push_be16(tpl, 8u);    // height
    push_be16(tpl, 8u);    // width
    push_be32(tpl, static_cast<uint32_t>(GxTexFormat::I4));
    push_be32(tpl, 0x60u); // data_offset
    tpl.resize(0x80u, 0x55u);
    auto tpl_res = parse_tpl_metadata(tpl);
    if (!tpl_res.has_value() || tpl_res->num_images != 1u || tpl_res->images[0].data_bytes != 32u) {
        return false;
    }

    // Test 2: Synthetic EFF Bank wrapping the synthetic TPL
    std::vector<uint8_t> eff;
    push_be16(eff, 0x0400u); // sprite_id
    push_be16(eff, 0u);
    push_be32(eff, 0x40u);   // tpl_offset
    push_be32(eff, 0x20u);   // meta_offset
    push_be32(eff, 0u);
    for (int k = 0; k < 4; ++k) push_be32(eff, 0xFFFFFFFFu); // terminator
    push_be16(eff, 8u); push_be16(eff, 8u); push_be16(eff, 4u); push_be16(eff, 4u);
    push_be16(eff, 1u); push_be16(eff, 0x1402u);
    eff.resize(0x40u, 0u);
    eff.insert(eff.end(), tpl.begin(), tpl.end());
    auto eff_res = parse_eff_bank(eff);
    if (!eff_res.has_value() || eff_res->entries.size() != 1u || !eff_res->entries[0].tpl.has_value()) {
        return false;
    }

    // Test 3: Synthetic GVFJ08 .dat wrapping the synthetic EFF bank + 32B ARAM segment
    std::vector<uint8_t> dat;
    const uint32_t mram_sz = 0x20u + static_cast<uint32_t>(eff.size());
    const uint32_t aram_sz = 0x20u;
    const uint32_t total_sz = 0x20u + mram_sz + aram_sz;
    push_be32(dat, total_sz);
    push_be32(dat, 2u);
    push_be32(dat, mram_sz);
    push_be32(dat, 1u);
    push_be32(dat, aram_sz);
    push_be32(dat, 1u);
    push_be32(dat, 0u);
    push_be32(dat, 0u);
    // Inner TOC at 0x20
    push_be32(dat, 1u); // inner_mram_count
    push_be32(dat, 1u); // inner_aram_count
    push_be32(dat, 0x20u); push_be32(dat, static_cast<uint32_t>(eff.size()));
    push_be32(dat, 0x00u); push_be32(dat, aram_sz);
    dat.resize(0x40u, 0u);
    dat.insert(dat.end(), eff.begin(), eff.end());
    dat.resize(total_sz, 0xCCu);
    auto dat_res = parse_gvfj08_dat(dat);
    if (!dat_res.has_value() || dat_res->slots.size() != 2u || dat_res->slots[0].is_aram || !dat_res->slots[1].is_aram) {
        return false;
    }

    // Test 4: Raw cardtex.dat detector
    std::vector<uint8_t> cardtex(kCardTexTotalBytes, 0x80u);
    if (!is_raw_cardtex_blob(cardtex)) {
        return false;
    }

    // Test 5: L10n overlay markup parser
    auto toks = parse_l10n_overlay_markup("[COLOR=#FFCC00]HENSHIN![NL][WAIT=15][PAGE][CHOICE]YES");
    if (toks.size() != 7u || toks[0].kind != OverlayTokenKind::ColorChange || toks[0].param != 0xFFCC00u ||
        toks[3].kind != OverlayTokenKind::WaitFrames || toks[3].param != 15u) {
        return false;
    }

    return true;
}


// ----------------------------------------------------------------------------
// 6. GVFJ08 .bin (32-Byte Aligned Offset-Table Pack) & .mt2 (Motion Table)
// ----------------------------------------------------------------------------
struct BinPackEntry {
    uint32_t index  = 0u;
    uint32_t offset = 0u;
    uint32_t size   = 0u;
};

struct BinPackInfo {
    uint32_t                  entry_count = 0u;
    std::vector<BinPackEntry> entries;
};

// Matches verified GVFJ08 /pld/*.bin layout:
//   +0x00: u32_be entry_count (1..512)
//   +0x04: u32_be offsets[entry_count], 32-byte aligned, monotonically non-decreasing,
//          with offsets[0] == align32(4 + entry_count * 4).
[[nodiscard]] inline std::optional<BinPackInfo> parse_gvfj08_bin_pack(std::span<const uint8_t> buf) {
    if (buf.size() < 32u || buf.size() > static_cast<size_t>((std::numeric_limits<uint32_t>::max)())) {
        return std::nullopt;
    }
    const uint32_t count = read_be32(buf, 0u);
    if (count == 0u || count > 512u) {
        return std::nullopt;
    }
    const uint64_t header_end64 = (4ull + static_cast<uint64_t>(count) * 4ull + 31ull) & ~31ull;
    if (header_end64 >= buf.size()) {
        return std::nullopt;
    }
    const uint32_t header_end = static_cast<uint32_t>(header_end64);
    const uint32_t first_off  = read_be32(buf, 4u);
    if (first_off != header_end) {
        return std::nullopt;
    }

    std::vector<uint32_t> offsets(count, 0u);
    uint32_t prev = header_end;
    for (uint32_t i = 0u; i < count; ++i) {
        const uint32_t off = read_be32(buf, 4u + static_cast<size_t>(i) * 4u);
        if ((off & 31u) != 0u || off < prev || off >= buf.size()) {
            return std::nullopt;
        }
        offsets[i] = off;
        prev = off;
    }

    BinPackInfo info{};
    info.entry_count = count;
    info.entries.reserve(count);
    for (uint32_t i = 0u; i < count; ++i) {
        const uint32_t next_off = (i + 1u < count) ? offsets[i + 1u] : static_cast<uint32_t>(buf.size());
        info.entries.push_back(BinPackEntry{i, offsets[i], next_off - offsets[i]});
    }
    return info;
}

struct Mt2MotionEntry {
    uint32_t index       = 0u;
    uint16_t frame_count = 0u;
    uint16_t flags_or_id = 0u;
    uint32_t data_offset = 0u;
    uint32_t data_size   = 0u;
};

struct Mt2MotionTableInfo {
    uint32_t                    motion_count = 0u;
    std::vector<Mt2MotionEntry> motions;
};

// Matches verified GVFJ08 /pld/*.mt2 layout:
//   +0x00: u32_be motion_count (1..1024, e.g. 0x69 = 105)
//   +0x04: motion_count x 8-byte entries { u16_be frame_count, u16_be flags_or_id, u32_be data_offset }
[[nodiscard]] inline std::optional<Mt2MotionTableInfo> parse_gvfj08_mt2_table(std::span<const uint8_t> buf) {
    if (buf.size() < 24u || buf.size() > static_cast<size_t>((std::numeric_limits<uint32_t>::max)())) {
        return std::nullopt;
    }
    const uint32_t count = read_be32(buf, 0u);
    if (count == 0u || count > 1024u) {
        return std::nullopt;
    }
    const uint64_t table_end = 4ull + static_cast<uint64_t>(count) * 8ull;
    if (table_end >= buf.size()) {
        return std::nullopt;
    }

    Mt2MotionTableInfo info{};
    info.motion_count = count;
    info.motions.reserve(count);

    uint32_t nonzero_count = 0u;
    uint32_t prev_off = static_cast<uint32_t>(table_end);
    for (uint32_t i = 0u; i < count; ++i) {
        const size_t pos = 4u + static_cast<size_t>(i) * 8u;
        const uint16_t frames = read_be16(buf, pos + 0u);
        const uint16_t flags  = read_be16(buf, pos + 2u);
        const uint32_t off    = read_be32(buf, pos + 4u);
        if (frames > 32768u) {
            return std::nullopt;
        }
        if (off != 0u) {
            if (off < prev_off || off >= buf.size()) {
                return std::nullopt;
            }
            prev_off = off;
            ++nonzero_count;
        }
        info.motions.push_back(Mt2MotionEntry{i, frames, flags, off, 0u});
    }
    if (nonzero_count == 0u) {
        return std::nullopt;
    }

    // Backfill data_size between consecutive non-zero motion offsets
    uint32_t next_off = static_cast<uint32_t>(buf.size());
    for (size_t idx = info.motions.size(); idx > 0u; --idx) {
        auto& m = info.motions[idx - 1u];
        if (m.data_offset != 0u && next_off >= m.data_offset) {
            m.data_size = next_off - m.data_offset;
            next_off    = m.data_offset;
        }
    }
    return info;
}

} // namespace vj::formats
