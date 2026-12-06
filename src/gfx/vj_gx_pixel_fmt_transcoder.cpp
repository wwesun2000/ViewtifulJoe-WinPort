#include "vj_gx_pixel_fmt_transcoder.hpp"

#include <algorithm>
#include <cstring>

namespace vj::gfx {

namespace {

inline uint8_t expand_3_to_8(uint8_t v) noexcept {
    const uint8_t c = static_cast<uint8_t>(v & 0x07u);
    return static_cast<uint8_t>((c << 5) | (c << 2) | (c >> 1));
}

inline uint8_t expand_4_to_8(uint8_t v) noexcept {
    const uint8_t c = static_cast<uint8_t>(v & 0x0Fu);
    return static_cast<uint8_t>((c << 4) | c);
}

inline uint8_t expand_5_to_8(uint8_t v) noexcept {
    const uint8_t c = static_cast<uint8_t>(v & 0x1Fu);
    return static_cast<uint8_t>((c << 3) | (c >> 2));
}

inline uint8_t expand_6_to_8(uint8_t v) noexcept {
    const uint8_t c = static_cast<uint8_t>(v & 0x3Fu);
    return static_cast<uint8_t>((c << 2) | (c >> 4));
}

inline uint8_t clamp_u8(int32_t v) noexcept {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return static_cast<uint8_t>(v);
}

} // namespace

bool VjGxPixelFmtTranscoder::query_tile_geometry(uint32_t gx_format, GxTileGeometry& out_geom) noexcept {
    switch (gx_format) {
        case vj::GX_TF_I4:     out_geom = {8u, 8u, 32u}; return true;
        case vj::GX_TF_I8:     out_geom = {8u, 4u, 32u}; return true;
        case vj::GX_TF_IA4:    out_geom = {8u, 4u, 32u}; return true;
        case vj::GX_TF_IA8:    out_geom = {4u, 4u, 32u}; return true;
        case vj::GX_TF_RGB565: out_geom = {4u, 4u, 32u}; return true;
        case vj::GX_TF_RGB5A3: out_geom = {4u, 4u, 32u}; return true;
        case vj::GX_TF_RGBA8:  out_geom = {4u, 4u, 64u}; return true;
        case vj::GX_TF_C4:     out_geom = {8u, 8u, 32u}; return true;
        case vj::GX_TF_C8:     out_geom = {8u, 4u, 32u}; return true;
        case vj::GX_TF_C14X2:  out_geom = {4u, 4u, 32u}; return true;
        case vj::GX_TF_CMPR:   out_geom = {8u, 8u, 32u}; return true;
        default:               return false;
    }
}

std::size_t VjGxPixelFmtTranscoder::compute_tiled_byte_size(uint16_t width, uint16_t height, uint32_t gx_format) noexcept {
    if (width == 0u || height == 0u || width > kMaxDimension || height > kMaxDimension) {
        return 0u;
    }
    GxTileGeometry g{};
    if (!query_tile_geometry(gx_format, g)) {
        return 0u;
    }
    const std::size_t tiles_x = (static_cast<std::size_t>(width)  + g.tile_w - 1u) / g.tile_w;
    const std::size_t tiles_y = (static_cast<std::size_t>(height) + g.tile_h - 1u) / g.tile_h;
    return tiles_x * tiles_y * static_cast<std::size_t>(g.tile_bytes);
}

void VjGxPixelFmtTranscoder::decode_rgb565(uint16_t c, uint8_t out_rgba[4]) noexcept {
    out_rgba[0] = expand_5_to_8(static_cast<uint8_t>((c >> 11) & 0x1Fu));
    out_rgba[1] = expand_6_to_8(static_cast<uint8_t>((c >> 5)  & 0x3Fu));
    out_rgba[2] = expand_5_to_8(static_cast<uint8_t>(c & 0x1Fu));
    out_rgba[3] = 255u;
}

uint16_t VjGxPixelFmtTranscoder::encode_rgb565(uint8_t r, uint8_t g, uint8_t b) noexcept {
    const uint16_t r5 = static_cast<uint16_t>((r >> 3) & 0x1Fu);
    const uint16_t g6 = static_cast<uint16_t>((g >> 2) & 0x3Fu);
    const uint16_t b5 = static_cast<uint16_t>((b >> 3) & 0x1Fu);
    return static_cast<uint16_t>((r5 << 11) | (g6 << 5) | b5);
}

void VjGxPixelFmtTranscoder::decode_rgb5a3(uint16_t c, uint8_t out_rgba[4]) noexcept {
    if ((c & 0x8000u) != 0u) {
        // Opaque RGB555
        out_rgba[0] = expand_5_to_8(static_cast<uint8_t>((c >> 10) & 0x1Fu));
        out_rgba[1] = expand_5_to_8(static_cast<uint8_t>((c >> 5)  & 0x1Fu));
        out_rgba[2] = expand_5_to_8(static_cast<uint8_t>(c & 0x1Fu));
        out_rgba[3] = 255u;
    } else {
        // Translucent ARGB3444
        out_rgba[3] = expand_3_to_8(static_cast<uint8_t>((c >> 12) & 0x07u));
        out_rgba[0] = expand_4_to_8(static_cast<uint8_t>((c >> 8)  & 0x0Fu));
        out_rgba[1] = expand_4_to_8(static_cast<uint8_t>((c >> 4)  & 0x0Fu));
        out_rgba[2] = expand_4_to_8(static_cast<uint8_t>(c & 0x0Fu));
    }
}

uint16_t VjGxPixelFmtTranscoder::encode_rgb5a3(uint8_t r, uint8_t g, uint8_t b, uint8_t a) noexcept {
    if (a >= 0xE0u) {
        const uint16_t r5 = static_cast<uint16_t>((r >> 3) & 0x1Fu);
        const uint16_t g5 = static_cast<uint16_t>((g >> 3) & 0x1Fu);
        const uint16_t b5 = static_cast<uint16_t>((b >> 3) & 0x1Fu);
        return static_cast<uint16_t>(0x8000u | (r5 << 10) | (g5 << 5) | b5);
    }
    const uint16_t a3 = static_cast<uint16_t>((a >> 5) & 0x07u);
    const uint16_t r4 = static_cast<uint16_t>((r >> 4) & 0x0Fu);
    const uint16_t g4 = static_cast<uint16_t>((g >> 4) & 0x0Fu);
    const uint16_t b4 = static_cast<uint16_t>((b >> 4) & 0x0Fu);
    return static_cast<uint16_t>((a3 << 12) | (r4 << 8) | (g4 << 4) | b4);
}

void VjGxPixelFmtTranscoder::decode_tlut_entry(uint16_t raw_be16, GxTlutPixelFmt tlut_fmt, uint8_t out_rgba[4]) noexcept {
    switch (tlut_fmt) {
        case GxTlutPixelFmt::Ia8: {
            const uint8_t a = static_cast<uint8_t>((raw_be16 >> 8) & 0xFFu);
            const uint8_t i = static_cast<uint8_t>(raw_be16 & 0xFFu);
            out_rgba[0] = i;
            out_rgba[1] = i;
            out_rgba[2] = i;
            out_rgba[3] = a;
            break;
        }
        case GxTlutPixelFmt::Rgb5a3:
            decode_rgb5a3(raw_be16, out_rgba);
            break;
        case GxTlutPixelFmt::Rgb565:
        default:
            decode_rgb565(raw_be16, out_rgba);
            break;
    }
}

uint16_t VjGxPixelFmtTranscoder::read_be16_safe(std::span<const uint8_t> src, std::size_t off) noexcept {
    if (off + 1u >= src.size()) {
        return 0u;
    }
    return static_cast<uint16_t>((static_cast<uint16_t>(src[off]) << 8) | static_cast<uint16_t>(src[off + 1u]));
}

uint8_t VjGxPixelFmtTranscoder::read_u8_safe(std::span<const uint8_t> src, std::size_t off) noexcept {
    return (off < src.size()) ? src[off] : 0u;
}

void VjGxPixelFmtTranscoder::store_pixel(uint8_t* dst, const uint8_t rgba[4], GxOutputPixelOrder order) noexcept {
    if (order == GxOutputPixelOrder::Bgra8) {
        dst[0] = rgba[2];
        dst[1] = rgba[1];
        dst[2] = rgba[0];
        dst[3] = rgba[3];
    } else {
        dst[0] = rgba[0];
        dst[1] = rgba[1];
        dst[2] = rgba[2];
        dst[3] = rgba[3];
    }
}

namespace {

bool tile_transform_rgba(
    std::span<const uint8_t> src,
    uint16_t width,
    uint16_t height,
    uint32_t tile_dim,
    bool to_linear,
    std::vector<uint8_t>& dst) {
    if (width == 0u || height == 0u || width > VjGxPixelFmtTranscoder::kMaxDimension ||
        height > VjGxPixelFmtTranscoder::kMaxDimension) {
        return false;
    }
    const std::size_t tiles_x = (static_cast<std::size_t>(width)  + tile_dim - 1u) / tile_dim;
    const std::size_t tiles_y = (static_cast<std::size_t>(height) + tile_dim - 1u) / tile_dim;
    const std::size_t tiled_pixels  = tiles_x * tiles_y * static_cast<std::size_t>(tile_dim) * static_cast<std::size_t>(tile_dim);
    const std::size_t linear_pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);

    if (to_linear) {
        if (src.size() < tiled_pixels * 4u) return false;
        dst.assign(linear_pixels * 4u, uint8_t{0});
    } else {
        if (src.size() < linear_pixels * 4u) return false;
        dst.assign(tiled_pixels * 4u, uint8_t{0});
    }

    std::size_t tile_idx = 0u;
    for (std::size_t ty = 0u; ty < tiles_y; ++ty) {
        for (std::size_t tx = 0u; tx < tiles_x; ++tx) {
            const std::size_t tile_base = tile_idx * static_cast<std::size_t>(tile_dim) * static_cast<std::size_t>(tile_dim);
            for (std::size_t py = 0u; py < tile_dim; ++py) {
                const std::size_t y = ty * tile_dim + py;
                if (y >= height) continue;
                for (std::size_t px = 0u; px < tile_dim; ++px) {
                    const std::size_t x = tx * tile_dim + px;
                    if (x >= width) continue;
                    const std::size_t lin_off  = (y * width + x) * 4u;
                    const std::size_t tile_off = (tile_base + py * tile_dim + px) * 4u;
                    if (to_linear) {
                        std::memcpy(dst.data() + lin_off, src.data() + tile_off, 4u);
                    } else {
                        std::memcpy(dst.data() + tile_off, src.data() + lin_off, 4u);
                    }
                }
            }
            ++tile_idx;
        }
    }
    return true;
}

} // namespace

bool VjGxPixelFmtTranscoder::unswizzle_tile_4x4(
    std::span<const uint8_t> tiled_rgba,
    uint16_t width,
    uint16_t height,
    std::vector<uint8_t>& out_linear_rgba) {
    return tile_transform_rgba(tiled_rgba, width, height, 4u, true, out_linear_rgba);
}

bool VjGxPixelFmtTranscoder::swizzle_tile_4x4(
    std::span<const uint8_t> linear_rgba,
    uint16_t width,
    uint16_t height,
    std::vector<uint8_t>& out_tiled_rgba) {
    return tile_transform_rgba(linear_rgba, width, height, 4u, false, out_tiled_rgba);
}

bool VjGxPixelFmtTranscoder::unswizzle_tile_8x8(
    std::span<const uint8_t> tiled_rgba,
    uint16_t width,
    uint16_t height,
    std::vector<uint8_t>& out_linear_rgba) {
    return tile_transform_rgba(tiled_rgba, width, height, 8u, true, out_linear_rgba);
}

bool VjGxPixelFmtTranscoder::swizzle_tile_8x8(
    std::span<const uint8_t> linear_rgba,
    uint16_t width,
    uint16_t height,
    std::vector<uint8_t>& out_tiled_rgba) {
    return tile_transform_rgba(linear_rgba, width, height, 8u, false, out_tiled_rgba);
}

void VjGxPixelFmtTranscoder::decode_cmpr_subblock_4x4(
    std::span<const uint8_t> src,
    std::size_t block_off,
    uint8_t out_block_rgba[16][4]) noexcept {
    const uint16_t c0 = read_be16_safe(src, block_off + 0u);
    const uint16_t c1 = read_be16_safe(src, block_off + 2u);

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

    for (std::size_t row = 0u; row < 4u; ++row) {
        const uint8_t row_bits = read_u8_safe(src, block_off + 4u + row);
        for (std::size_t col = 0u; col < 4u; ++col) {
            const uint8_t code = static_cast<uint8_t>((row_bits >> (6u - 2u * col)) & 0x03u);
            const std::size_t idx = row * 4u + col;
            out_block_rgba[idx][0] = pal[code][0];
            out_block_rgba[idx][1] = pal[code][1];
            out_block_rgba[idx][2] = pal[code][2];
            out_block_rgba[idx][3] = pal[code][3];
        }
    }
}

bool VjGxPixelFmtTranscoder::decode_gx_surface(
    const GxTranscodeJob& job,
    std::vector<uint8_t>& out_pixels) {
    if (job.width == 0u || job.height == 0u ||
        job.width > kMaxDimension || job.height > kMaxDimension) {
        return false;
    }
    GxTileGeometry g{};
    if (!query_tile_geometry(job.gx_format, g)) {
        return false;
    }

    const std::size_t total_px = static_cast<std::size_t>(job.width) * static_cast<std::size_t>(job.height);
    out_pixels.assign(total_px * 4u, uint8_t{0});

    const std::size_t tiles_x = (static_cast<std::size_t>(job.width)  + g.tile_w - 1u) / g.tile_w;
    const std::size_t tiles_y = (static_cast<std::size_t>(job.height) + g.tile_h - 1u) / g.tile_h;

    std::size_t tile_off = 0u;
    for (std::size_t ty = 0u; ty < tiles_y; ++ty) {
        for (std::size_t tx = 0u; tx < tiles_x; ++tx) {
            if (job.gx_format == vj::GX_TF_CMPR) {
                for (std::size_t sb = 0u; sb < 4u; ++sb) {
                    uint8_t block_rgba[16][4]{};
                    decode_cmpr_subblock_4x4(job.src_bytes, tile_off + sb * 8u, block_rgba);
                    const std::size_t sub_x = (sb & 1u) * 4u;
                    const std::size_t sub_y = (sb >> 1u) * 4u;
                    for (std::size_t py = 0u; py < 4u; ++py) {
                        const std::size_t y = ty * 8u + sub_y + py;
                        if (y >= job.height) continue;
                        for (std::size_t px = 0u; px < 4u; ++px) {
                            const std::size_t x = tx * 8u + sub_x + px;
                            if (x >= job.width) continue;
                            store_pixel(out_pixels.data() + (y * job.width + x) * 4u,
                                        block_rgba[py * 4u + px], job.output_order);
                        }
                    }
                }
                tile_off += 32u;
                continue;
            }

            for (std::size_t py = 0u; py < g.tile_h; ++py) {
                const std::size_t y = ty * g.tile_h + py;
                if (y >= job.height) continue;
                for (std::size_t px = 0u; px < g.tile_w; ++px) {
                    const std::size_t x = tx * g.tile_w + px;
                    if (x >= job.width) continue;

                    uint8_t rgba[4] = {0u, 0u, 0u, 255u};
                    const std::size_t local_idx = py * g.tile_w + px;

                    switch (job.gx_format) {
                        case vj::GX_TF_I4: {
                            const uint8_t b = read_u8_safe(job.src_bytes, tile_off + (local_idx >> 1u));
                            const uint8_t nib = ((local_idx & 1u) == 0u) ? static_cast<uint8_t>(b >> 4) : static_cast<uint8_t>(b & 0x0Fu);
                            const uint8_t v = expand_4_to_8(nib);
                            rgba[0] = v; rgba[1] = v; rgba[2] = v; rgba[3] = v;
                            break;
                        }
                        case vj::GX_TF_I8: {
                            const uint8_t v = read_u8_safe(job.src_bytes, tile_off + local_idx);
                            rgba[0] = v; rgba[1] = v; rgba[2] = v; rgba[3] = v;
                            break;
                        }
                        case vj::GX_TF_IA4: {
                            const uint8_t b = read_u8_safe(job.src_bytes, tile_off + local_idx);
                            const uint8_t a = expand_4_to_8(static_cast<uint8_t>(b >> 4));
                            const uint8_t i = expand_4_to_8(static_cast<uint8_t>(b & 0x0Fu));
                            rgba[0] = i; rgba[1] = i; rgba[2] = i; rgba[3] = a;
                            break;
                        }
                        case vj::GX_TF_IA8: {
                            const std::size_t p_off = tile_off + local_idx * 2u;
                            const uint8_t a = read_u8_safe(job.src_bytes, p_off);
                            const uint8_t i = read_u8_safe(job.src_bytes, p_off + 1u);
                            rgba[0] = i; rgba[1] = i; rgba[2] = i; rgba[3] = a;
                            break;
                        }
                        case vj::GX_TF_RGB565: {
                            decode_rgb565(read_be16_safe(job.src_bytes, tile_off + local_idx * 2u), rgba);
                            break;
                        }
                        case vj::GX_TF_RGB5A3: {
                            decode_rgb5a3(read_be16_safe(job.src_bytes, tile_off + local_idx * 2u), rgba);
                            break;
                        }
                        case vj::GX_TF_RGBA8: {
                            const std::size_t ar_off = tile_off + local_idx * 2u;
                            const std::size_t gb_off = tile_off + 32u + local_idx * 2u;
                            rgba[3] = read_u8_safe(job.src_bytes, ar_off);
                            rgba[0] = read_u8_safe(job.src_bytes, ar_off + 1u);
                            rgba[1] = read_u8_safe(job.src_bytes, gb_off);
                            rgba[2] = read_u8_safe(job.src_bytes, gb_off + 1u);
                            break;
                        }
                        case vj::GX_TF_C4: {
                            const uint8_t b = read_u8_safe(job.src_bytes, tile_off + (local_idx >> 1u));
                            const std::size_t ci = ((local_idx & 1u) == 0u) ? static_cast<std::size_t>(b >> 4) : static_cast<std::size_t>(b & 0x0Fu);
                            decode_tlut_entry(read_be16_safe(job.tlut_bytes, ci * 2u), job.tlut_format, rgba);
                            break;
                        }
                        case vj::GX_TF_C8: {
                            const std::size_t ci = read_u8_safe(job.src_bytes, tile_off + local_idx);
                            decode_tlut_entry(read_be16_safe(job.tlut_bytes, ci * 2u), job.tlut_format, rgba);
                            break;
                        }
                        case vj::GX_TF_C14X2: {
                            const std::size_t ci = static_cast<std::size_t>(read_be16_safe(job.src_bytes, tile_off + local_idx * 2u) & 0x3FFFu);
                            decode_tlut_entry(read_be16_safe(job.tlut_bytes, ci * 2u), job.tlut_format, rgba);
                            break;
                        }
                        default:
                            break;
                    }

                    store_pixel(out_pixels.data() + (y * job.width + x) * 4u, rgba, job.output_order);
                }
            }
            tile_off += g.tile_bytes;
        }
    }
    return true;
}

bool VjGxPixelFmtTranscoder::encode_gx_surface_from_rgba8(
    std::span<const uint8_t> linear_rgba8,
    uint16_t width,
    uint16_t height,
    uint32_t gx_format,
    std::vector<uint8_t>& out_tiled_bytes) {
    if (width == 0u || height == 0u || width > kMaxDimension || height > kMaxDimension) {
        return false;
    }
    if (linear_rgba8.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u) {
        return false;
    }
    if (gx_format == vj::GX_TF_CMPR || gx_format == vj::GX_TF_C4 ||
        gx_format == vj::GX_TF_C8   || gx_format == vj::GX_TF_C14X2) {
        return false;
    }

    GxTileGeometry g{};
    if (!query_tile_geometry(gx_format, g)) {
        return false;
    }
    const std::size_t out_size = compute_tiled_byte_size(width, height, gx_format);
    out_tiled_bytes.assign(out_size, uint8_t{0});

    const std::size_t tiles_x = (static_cast<std::size_t>(width)  + g.tile_w - 1u) / g.tile_w;
    const std::size_t tiles_y = (static_cast<std::size_t>(height) + g.tile_h - 1u) / g.tile_h;

    std::size_t tile_off = 0u;
    for (std::size_t ty = 0u; ty < tiles_y; ++ty) {
        for (std::size_t tx = 0u; tx < tiles_x; ++tx) {
            for (std::size_t py = 0u; py < g.tile_h; ++py) {
                const std::size_t y = ty * g.tile_h + py;
                if (y >= height) continue;
                for (std::size_t px = 0u; px < g.tile_w; ++px) {
                    const std::size_t x = tx * g.tile_w + px;
                    if (x >= width) continue;

                    const std::size_t src_off = (y * width + x) * 4u;
                    const uint8_t r = linear_rgba8[src_off + 0u];
                    const uint8_t g_ch = linear_rgba8[src_off + 1u];
                    const uint8_t b = linear_rgba8[src_off + 2u];
                    const uint8_t a = linear_rgba8[src_off + 3u];
                    const std::size_t local_idx = py * g.tile_w + px;

                    switch (gx_format) {
                        case vj::GX_TF_I4: {
                            const uint8_t nib = static_cast<uint8_t>((r >> 4) & 0x0Fu);
                            uint8_t& dst_b = out_tiled_bytes[tile_off + (local_idx >> 1u)];
                            if ((local_idx & 1u) == 0u) {
                                dst_b = static_cast<uint8_t>((dst_b & 0x0Fu) | (nib << 4));
                            } else {
                                dst_b = static_cast<uint8_t>((dst_b & 0xF0u) | nib);
                            }
                            break;
                        }
                        case vj::GX_TF_I8:
                            out_tiled_bytes[tile_off + local_idx] = r;
                            break;
                        case vj::GX_TF_IA4:
                            out_tiled_bytes[tile_off + local_idx] =
                                static_cast<uint8_t>(((a >> 4) << 4) | ((r >> 4) & 0x0Fu));
                            break;
                        case vj::GX_TF_IA8:
                            out_tiled_bytes[tile_off + local_idx * 2u + 0u] = a;
                            out_tiled_bytes[tile_off + local_idx * 2u + 1u] = r;
                            break;
                        case vj::GX_TF_RGB565: {
                            const uint16_t v = encode_rgb565(r, g_ch, b);
                            out_tiled_bytes[tile_off + local_idx * 2u + 0u] = static_cast<uint8_t>(v >> 8);
                            out_tiled_bytes[tile_off + local_idx * 2u + 1u] = static_cast<uint8_t>(v & 0xFFu);
                            break;
                        }
                        case vj::GX_TF_RGB5A3: {
                            const uint16_t v = encode_rgb5a3(r, g_ch, b, a);
                            out_tiled_bytes[tile_off + local_idx * 2u + 0u] = static_cast<uint8_t>(v >> 8);
                            out_tiled_bytes[tile_off + local_idx * 2u + 1u] = static_cast<uint8_t>(v & 0xFFu);
                            break;
                        }
                        case vj::GX_TF_RGBA8: {
                            const std::size_t ar_off = tile_off + local_idx * 2u;
                            const std::size_t gb_off = tile_off + 32u + local_idx * 2u;
                            out_tiled_bytes[ar_off + 0u] = a;
                            out_tiled_bytes[ar_off + 1u] = r;
                            out_tiled_bytes[gb_off + 0u] = g_ch;
                            out_tiled_bytes[gb_off + 1u] = b;
                            break;
                        }
                        default:
                            break;
                    }
                }
            }
            tile_off += g.tile_bytes;
        }
    }
    return true;
}

bool VjGxPixelFmtTranscoder::transcode_yuy2_to_rgba(
    std::span<const uint8_t> yuy2_bytes,
    uint16_t width,
    uint16_t height,
    GxOutputPixelOrder order,
    std::vector<uint8_t>& out_pixels) {
    if (width == 0u || height == 0u || (width & 1u) != 0u ||
        width > kMaxDimension || height > kMaxDimension) {
        return false;
    }
    const std::size_t needed_bytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 2u;
    if (yuy2_bytes.size() < needed_bytes) {
        return false;
    }

    out_pixels.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, uint8_t{0});

    const std::size_t pairs = needed_bytes / 4u;
    for (std::size_t i = 0u; i < pairs; ++i) {
        const int32_t y0 = static_cast<int32_t>(yuy2_bytes[i * 4u + 0u]) - 16;
        const int32_t u  = static_cast<int32_t>(yuy2_bytes[i * 4u + 1u]) - 128;
        const int32_t y1 = static_cast<int32_t>(yuy2_bytes[i * 4u + 2u]) - 16;
        const int32_t v  = static_cast<int32_t>(yuy2_bytes[i * 4u + 3u]) - 128;

        const int32_t c0 = 298 * y0;
        const int32_t c1 = 298 * y1;
        const int32_t d_r = 409 * v;
        const int32_t d_g = -100 * u - 208 * v;
        const int32_t d_b = 516 * u;

        const uint8_t rgba0[4] = {
            clamp_u8((c0 + d_r + 128) >> 8),
            clamp_u8((c0 + d_g + 128) >> 8),
            clamp_u8((c0 + d_b + 128) >> 8),
            255u
        };
        const uint8_t rgba1[4] = {
            clamp_u8((c1 + d_r + 128) >> 8),
            clamp_u8((c1 + d_g + 128) >> 8),
            clamp_u8((c1 + d_b + 128) >> 8),
            255u
        };

        store_pixel(out_pixels.data() + (i * 2u + 0u) * 4u, rgba0, order);
        store_pixel(out_pixels.data() + (i * 2u + 1u) * 4u, rgba1, order);
    }
    return true;
}

GxTranscodeBatchResult VjGxPixelFmtTranscoder::transcode_batch(
    std::span<const GxTranscodeJob> jobs) {
    GxTranscodeBatchResult res{};
    res.decoded_surfaces.resize(jobs.size());
    res.all_ok = true;

    for (std::size_t i = 0u; i < jobs.size(); ++i) {
        if (decode_gx_surface(jobs[i], res.decoded_surfaces[i])) {
            ++res.jobs_completed;
            res.total_pixels += static_cast<std::size_t>(jobs[i].width) * static_cast<std::size_t>(jobs[i].height);
        } else {
            res.all_ok = false;
        }
    }
    return res;
}

} // namespace vj::gfx
