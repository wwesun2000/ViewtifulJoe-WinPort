#include "runtime/vj_gc_banner_bnr_parser.hpp"

#include <cstring>

namespace vj::runtime {

namespace {

[[nodiscard]] uint16_t read_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

} // namespace

const GcBnrMetaEntry* GcBnrParsedBanner::meta_for_language(GcBnrLanguage lang) const noexcept {
    if (languages.empty()) {
        return nullptr;
    }
    const size_t idx = static_cast<size_t>(lang);
    if (idx < languages.size()) {
        return &languages[idx];
    }
    return &languages[0];
}

void VjGcBannerBnrParser::decode_rgb5a3_pixel(uint16_t raw, uint8_t out_rgba[4]) noexcept {
    if ((raw & 0x8000u) != 0u) {
        // Opaque RGB555
        const uint8_t r5 = static_cast<uint8_t>((raw >> 10u) & 0x1Fu);
        const uint8_t g5 = static_cast<uint8_t>((raw >> 5u) & 0x1Fu);
        const uint8_t b5 = static_cast<uint8_t>(raw & 0x1Fu);
        out_rgba[0] = static_cast<uint8_t>((r5 << 3u) | (r5 >> 2u));
        out_rgba[1] = static_cast<uint8_t>((g5 << 3u) | (g5 >> 2u));
        out_rgba[2] = static_cast<uint8_t>((b5 << 3u) | (b5 >> 2u));
        out_rgba[3] = 255u;
    } else {
        // Translucent RGB4A3
        const uint8_t a3 = static_cast<uint8_t>((raw >> 12u) & 0x07u);
        const uint8_t r4 = static_cast<uint8_t>((raw >> 8u) & 0x0Fu);
        const uint8_t g4 = static_cast<uint8_t>((raw >> 4u) & 0x0Fu);
        const uint8_t b4 = static_cast<uint8_t>(raw & 0x0Fu);
        out_rgba[0] = static_cast<uint8_t>((r4 << 4u) | r4);
        out_rgba[1] = static_cast<uint8_t>((g4 << 4u) | g4);
        out_rgba[2] = static_cast<uint8_t>((b4 << 4u) | b4);
        out_rgba[3] = static_cast<uint8_t>((a3 << 5u) | (a3 << 2u) | (a3 >> 1u));
    }
}

std::string VjGcBannerBnrParser::extract_clean_cstr(const uint8_t* data, size_t max_len) {
    size_t len = 0u;
    while (len < max_len && data[len] != 0u) {
        ++len;
    }
    std::string out(reinterpret_cast<const char*>(data), len);
    while (!out.empty() && (out.back() == ' ' || out.back() == '\r' || out.back() == '\n' || out.back() == '\t')) {
        out.pop_back();
    }
    return out;
}

void VjGcBannerBnrParser::decode_tiled_96x32_rgb5a3(
    const uint8_t* src_pixels,
    std::vector<uint8_t>& out_rgba8
) {
    out_rgba8.assign(static_cast<size_t>(kGcBnrWidth) * kGcBnrHeight * 4u, uint8_t{0u});
    size_t src_off = 0u;

    for (uint32_t ty = 0u; ty < kGcBnrHeight; ty += 4u) {
        for (uint32_t tx = 0u; tx < kGcBnrWidth; tx += 4u) {
            for (uint32_t py = 0u; py < 4u; ++py) {
                for (uint32_t px = 0u; px < 4u; ++px) {
                    const uint16_t raw = read_be16(src_pixels + src_off);
                    src_off += 2u;
                    const uint32_t x = tx + px;
                    const uint32_t y = ty + py;
                    const size_t dst_off = (static_cast<size_t>(y) * kGcBnrWidth + x) * 4u;
                    decode_rgb5a3_pixel(raw, out_rgba8.data() + dst_off);
                }
            }
        }
    }
}

GcBnrParsedBanner VjGcBannerBnrParser::parse(std::span<const uint8_t> raw_bnr) {
    GcBnrParsedBanner out{};
    if (raw_bnr.size() < 4u) {
        out.status = GcBnrParseStatus::BufferTooSmall;
        return out;
    }

    const bool is_bnr1 = (std::memcmp(raw_bnr.data(), "BNR1", 4u) == 0);
    const bool is_bnr2 = (std::memcmp(raw_bnr.data(), "BNR2", 4u) == 0);
    if (!is_bnr1 && !is_bnr2) {
        out.status = GcBnrParseStatus::InvalidMagic;
        return out;
    }

    const size_t expected_size = is_bnr2 ? kGcBnr2TotalBytes : kGcBnr1TotalBytes;
    if (raw_bnr.size() < expected_size) {
        out.status = GcBnrParseStatus::BufferTooSmall;
        return out;
    }

    out.format = is_bnr2 ? GcBnrFormat::Bnr2 : GcBnrFormat::Bnr1;
    decode_tiled_96x32_rgb5a3(raw_bnr.data() + kGcBnrPixelOffset, out.rgba8_pixels);

    const size_t lang_count = is_bnr2 ? 6u : 1u;
    out.languages.reserve(lang_count);
    for (size_t i = 0u; i < lang_count; ++i) {
        const uint8_t* base = raw_bnr.data() + kGcBnrMetaOffset + i * kGcBnrMetaEntryBytes;
        GcBnrMetaEntry entry{};
        entry.short_title = extract_clean_cstr(base + 0x000u, 32u);
        entry.short_maker = extract_clean_cstr(base + 0x020u, 32u);
        entry.long_title  = extract_clean_cstr(base + 0x040u, 64u);
        entry.long_maker  = extract_clean_cstr(base + 0x080u, 64u);
        entry.description = extract_clean_cstr(base + 0x0C0u, 128u);
        out.languages.push_back(std::move(entry));
    }

    out.status = GcBnrParseStatus::Ok;
    return out;
}

} // namespace vj::runtime
