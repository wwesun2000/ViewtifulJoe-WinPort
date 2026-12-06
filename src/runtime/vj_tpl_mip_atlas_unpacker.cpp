#include "runtime/vj_tpl_mip_atlas_unpacker.hpp"

#include <algorithm>

namespace vj::runtime {

namespace {

[[nodiscard]] uint16_t read_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

[[nodiscard]] uint32_t read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}

[[nodiscard]] uint32_t align_up(uint32_t v, uint32_t a) noexcept {
    return (v + a - 1u) & ~(a - 1u);
}

void decode_rgb565(uint16_t raw, uint8_t out_rgba[4]) noexcept {
    const uint8_t r5 = static_cast<uint8_t>((raw >> 11u) & 0x1Fu);
    const uint8_t g6 = static_cast<uint8_t>((raw >> 5u) & 0x3Fu);
    const uint8_t b5 = static_cast<uint8_t>(raw & 0x1Fu);
    out_rgba[0] = static_cast<uint8_t>((r5 << 3u) | (r5 >> 2u));
    out_rgba[1] = static_cast<uint8_t>((g6 << 2u) | (g6 >> 4u));
    out_rgba[2] = static_cast<uint8_t>((b5 << 3u) | (b5 >> 2u));
    out_rgba[3] = 255u;
}

void decode_rgb5a3(uint16_t raw, uint8_t out_rgba[4]) noexcept {
    if ((raw & 0x8000u) != 0u) {
        const uint8_t r5 = static_cast<uint8_t>((raw >> 10u) & 0x1Fu);
        const uint8_t g5 = static_cast<uint8_t>((raw >> 5u) & 0x1Fu);
        const uint8_t b5 = static_cast<uint8_t>(raw & 0x1Fu);
        out_rgba[0] = static_cast<uint8_t>((r5 << 3u) | (r5 >> 2u));
        out_rgba[1] = static_cast<uint8_t>((g5 << 3u) | (g5 >> 2u));
        out_rgba[2] = static_cast<uint8_t>((b5 << 3u) | (b5 >> 2u));
        out_rgba[3] = 255u;
    } else {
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

} // namespace

size_t VjTplMipAtlasUnpacker::compute_mip_byte_size(
    uint32_t format,
    uint32_t width,
    uint32_t height
) noexcept {
    if (width == 0u || height == 0u) {
        return 0u;
    }
    switch (static_cast<TplMipTexFormat>(format)) {
        case TplMipTexFormat::Rgb565:
        case TplMipTexFormat::Rgb5a3:
            return static_cast<size_t>(align_up(width, 4u)) * align_up(height, 4u) * 2u;
        case TplMipTexFormat::Rgba8:
            return static_cast<size_t>(align_up(width, 4u)) * align_up(height, 4u) * 4u;
        case TplMipTexFormat::Ci8:
            return static_cast<size_t>(align_up(width, 8u)) * align_up(height, 4u);
        case TplMipTexFormat::Cmpr:
            return (static_cast<size_t>(align_up(width, 8u)) * align_up(height, 8u)) / 2u;
    }
    return 0u;
}

void VjTplMipAtlasUnpacker::decode_palette_entry(
    uint32_t pal_fmt,
    uint16_t raw,
    uint8_t out_rgba[4]
) noexcept {
    switch (static_cast<TplMipPalFormat>(pal_fmt)) {
        case TplMipPalFormat::Ia8: {
            const uint8_t a = static_cast<uint8_t>((raw >> 8u) & 0xFFu);
            const uint8_t i = static_cast<uint8_t>(raw & 0xFFu);
            out_rgba[0] = i;
            out_rgba[1] = i;
            out_rgba[2] = i;
            out_rgba[3] = a;
            break;
        }
        case TplMipPalFormat::Rgb565:
            decode_rgb565(raw, out_rgba);
            break;
        case TplMipPalFormat::Rgb5a3:
            decode_rgb5a3(raw, out_rgba);
            break;
    }
}

bool VjTplMipAtlasUnpacker::decode_plane(
    uint32_t format,
    uint32_t width,
    uint32_t height,
    const uint8_t* src,
    const std::vector<uint8_t>& tlut_rgba8,
    std::vector<uint8_t>& out_rgba8
) {
    out_rgba8.assign(static_cast<size_t>(width) * height * 4u, uint8_t{0u});
    const auto fmt = static_cast<TplMipTexFormat>(format);

    if (fmt == TplMipTexFormat::Rgba8) {
        size_t off = 0u;
        for (uint32_t ty = 0u; ty < height; ty += 4u) {
            for (uint32_t tx = 0u; tx < width; tx += 4u) {
                const uint8_t* ar = src + off;
                const uint8_t* gb = src + off + 32u;
                off += 64u;
                for (uint32_t py = 0u; py < 4u; ++py) {
                    for (uint32_t px = 0u; px < 4u; ++px) {
                        const uint32_t x = tx + px;
                        const uint32_t y = ty + py;
                        if (x >= width || y >= height) continue;
                        const size_t ti = (py * 4u + px) * 2u;
                        const size_t di = (static_cast<size_t>(y) * width + x) * 4u;
                        out_rgba8[di + 0u] = ar[ti + 1u]; // R
                        out_rgba8[di + 1u] = gb[ti + 0u]; // G
                        out_rgba8[di + 2u] = gb[ti + 1u]; // B
                        out_rgba8[di + 3u] = ar[ti + 0u]; // A
                    }
                }
            }
        }
        return true;
    }

    if (fmt == TplMipTexFormat::Rgb565 || fmt == TplMipTexFormat::Rgb5a3) {
        size_t off = 0u;
        for (uint32_t ty = 0u; ty < height; ty += 4u) {
            for (uint32_t tx = 0u; tx < width; tx += 4u) {
                for (uint32_t py = 0u; py < 4u; ++py) {
                    for (uint32_t px = 0u; px < 4u; ++px) {
                        const uint16_t raw = read_be16(src + off);
                        off += 2u;
                        const uint32_t x = tx + px;
                        const uint32_t y = ty + py;
                        if (x >= width || y >= height) continue;
                        const size_t di = (static_cast<size_t>(y) * width + x) * 4u;
                        if (fmt == TplMipTexFormat::Rgb565) {
                            decode_rgb565(raw, out_rgba8.data() + di);
                        } else {
                            decode_rgb5a3(raw, out_rgba8.data() + di);
                        }
                    }
                }
            }
        }
        return true;
    }

    if (fmt == TplMipTexFormat::Ci8) {
        if (tlut_rgba8.empty()) {
            return false;
        }
        const size_t num_pal = tlut_rgba8.size() / 4u;
        size_t off = 0u;
        for (uint32_t ty = 0u; ty < height; ty += 4u) {
            for (uint32_t tx = 0u; tx < width; tx += 8u) {
                for (uint32_t py = 0u; py < 4u; ++py) {
                    for (uint32_t px = 0u; px < 8u; ++px) {
                        const uint8_t idx = src[off++];
                        const uint32_t x = tx + px;
                        const uint32_t y = ty + py;
                        if (x >= width || y >= height) continue;
                        const size_t di = (static_cast<size_t>(y) * width + x) * 4u;
                        const size_t pi = (static_cast<size_t>(idx) < num_pal) ? (static_cast<size_t>(idx) * 4u) : 0u;
                        out_rgba8[di + 0u] = tlut_rgba8[pi + 0u];
                        out_rgba8[di + 1u] = tlut_rgba8[pi + 1u];
                        out_rgba8[di + 2u] = tlut_rgba8[pi + 2u];
                        out_rgba8[di + 3u] = tlut_rgba8[pi + 3u];
                    }
                }
            }
        }
        return true;
    }

    if (fmt == TplMipTexFormat::Cmpr) {
        size_t off = 0u;
        for (uint32_t ty = 0u; ty < height; ty += 8u) {
            for (uint32_t tx = 0u; tx < width; tx += 8u) {
                for (uint32_t sub = 0u; sub < 4u; ++sub) {
                    const uint32_t sx = tx + (sub & 1u) * 4u;
                    const uint32_t sy = ty + (sub >> 1u) * 4u;
                    const uint16_t c0 = read_be16(src + off);
                    const uint16_t c1 = read_be16(src + off + 2u);
                    const uint32_t indices = read_be32(src + off + 4u);
                    off += 8u;

                    uint8_t pal[4][4]{};
                    decode_rgb565(c0, pal[0]);
                    decode_rgb565(c1, pal[1]);
                    if (c0 > c1) {
                        for (int ch = 0; ch < 3; ++ch) {
                            pal[2][ch] = static_cast<uint8_t>((2u * pal[0][ch] + pal[1][ch]) / 3u);
                            pal[3][ch] = static_cast<uint8_t>((pal[0][ch] + 2u * pal[1][ch]) / 3u);
                        }
                        pal[2][3] = 255u;
                        pal[3][3] = 255u;
                    } else {
                        for (int ch = 0; ch < 3; ++ch) {
                            pal[2][ch] = static_cast<uint8_t>((pal[0][ch] + pal[1][ch]) / 2u);
                            pal[3][ch] = 0u;
                        }
                        pal[2][3] = 255u;
                        pal[3][3] = 0u;
                    }

                    for (uint32_t py = 0u; py < 4u; ++py) {
                        for (uint32_t px = 0u; px < 4u; ++px) {
                            const uint32_t x = sx + px;
                            const uint32_t y = sy + py;
                            if (x >= width || y >= height) continue;
                            const uint32_t shift = 30u - (py * 4u + px) * 2u;
                            const uint32_t code = (indices >> shift) & 3u;
                            const size_t di = (static_cast<size_t>(y) * width + x) * 4u;
                            out_rgba8[di + 0u] = pal[code][0];
                            out_rgba8[di + 1u] = pal[code][1];
                            out_rgba8[di + 2u] = pal[code][2];
                            out_rgba8[di + 3u] = pal[code][3];
                        }
                    }
                }
            }
        }
        return true;
    }

    return false;
}

TplMipUnpackResult VjTplMipAtlasUnpacker::unpack(std::span<const uint8_t> tpl_bytes) {
    TplMipUnpackResult res{};
    if (tpl_bytes.size() < 12u) {
        res.status = TplMipStatus::BufferTooSmall;
        return res;
    }

    const uint32_t magic = read_be32(tpl_bytes.data());
    if (magic != kTplMipMagic) {
        res.status = TplMipStatus::InvalidMagic;
        return res;
    }

    const uint32_t img_count = read_be32(tpl_bytes.data() + 4u);
    const uint32_t table_off = read_be32(tpl_bytes.data() + 8u);
    if (static_cast<uint64_t>(table_off) + static_cast<uint64_t>(img_count) * 8ull > tpl_bytes.size()) {
        res.status = TplMipStatus::OutOfBoundsOffset;
        return res;
    }

    res.texture_count = img_count;
    res.textures.reserve(img_count);

    for (uint32_t i = 0u; i < img_count; ++i) {
        const uint32_t tex_hdr_off = read_be32(tpl_bytes.data() + table_off + i * 8u);
        const uint32_t pal_hdr_off = read_be32(tpl_bytes.data() + table_off + i * 8u + 4u);

        if (static_cast<uint64_t>(tex_hdr_off) + 36ull > tpl_bytes.size()) {
            res.status = TplMipStatus::OutOfBoundsOffset;
            return res;
        }

        const uint8_t* th = tpl_bytes.data() + tex_hdr_off;
        TplMipTexture tex{};
        tex.index = i;
        tex.height = read_be16(th + 0u);
        tex.width = read_be16(th + 2u);
        tex.format = read_be32(th + 4u);
        const uint32_t data_off = read_be32(th + 8u);
        tex.min_lod = th[33];
        tex.max_lod = th[34];

        std::vector<uint8_t> tlut_rgba8;
        if (pal_hdr_off != 0u) {
            if (static_cast<uint64_t>(pal_hdr_off) + 12ull > tpl_bytes.size()) {
                res.status = TplMipStatus::OutOfBoundsOffset;
                return res;
            }
            const uint8_t* ph = tpl_bytes.data() + pal_hdr_off;
            tex.has_palette = true;
            tex.palette_entries = read_be16(ph + 0u);
            tex.palette_format = read_be32(ph + 4u);
            const uint32_t pal_data_off = read_be32(ph + 8u);
            const size_t pal_bytes = static_cast<size_t>(tex.palette_entries) * 2u;
            if (static_cast<uint64_t>(pal_data_off) + pal_bytes > tpl_bytes.size()) {
                res.status = TplMipStatus::OutOfBoundsOffset;
                return res;
            }
            tlut_rgba8.resize(static_cast<size_t>(tex.palette_entries) * 4u);
            for (uint16_t e = 0u; e < tex.palette_entries; ++e) {
                const uint16_t raw = read_be16(tpl_bytes.data() + pal_data_off + static_cast<size_t>(e) * 2u);
                decode_palette_entry(tex.palette_format, raw, tlut_rgba8.data() + static_cast<size_t>(e) * 4u);
            }
        }

        if (tex.format == static_cast<uint32_t>(TplMipTexFormat::Ci8) && !tex.has_palette) {
            res.status = TplMipStatus::MissingPalette;
            return res;
        }

        const uint32_t mip_count = (tex.max_lod >= tex.min_lod)
            ? static_cast<uint32_t>(tex.max_lod - tex.min_lod + 1u)
            : 1u;

        size_t cur_off = data_off;
        uint32_t mw = tex.width;
        uint32_t mh = tex.height;

        for (uint32_t m = 0u; m < mip_count; ++m) {
            const size_t mbytes = compute_mip_byte_size(tex.format, mw, mh);
            if (mbytes == 0u) {
                res.status = TplMipStatus::UnsupportedFormat;
                return res;
            }
            if (cur_off + mbytes > tpl_bytes.size()) {
                res.status = TplMipStatus::OutOfBoundsOffset;
                return res;
            }
            TplMipPlane plane{};
            plane.level = m;
            plane.width = mw;
            plane.height = mh;
            plane.source_offset = cur_off;
            plane.source_bytes = mbytes;
            if (!decode_plane(tex.format, mw, mh, tpl_bytes.data() + cur_off, tlut_rgba8, plane.rgba8)) {
                res.status = TplMipStatus::UnsupportedFormat;
                return res;
            }
            tex.mips.push_back(std::move(plane));
            cur_off += mbytes;
            mw = std::max<uint32_t>(1u, mw >> 1u);
            mh = std::max<uint32_t>(1u, mh >> 1u);
        }

        res.textures.push_back(std::move(tex));
    }

    res.status = TplMipStatus::Ok;
    return res;
}

} // namespace vj::runtime
