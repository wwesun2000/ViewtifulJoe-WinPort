#include "vj_gc_texture.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace vj::runtime {

namespace {

inline uint8_t safe_u8(std::span<const uint8_t> s, size_t off) noexcept {
    return (off < s.size()) ? s[off] : 0u;
}

inline uint16_t safe_be16(std::span<const uint8_t> s, size_t off) noexcept {
    if (off >= s.size() || (s.size() - off) < 2u) {
        return 0u;
    }
    return static_cast<uint16_t>((static_cast<uint16_t>(s[off]) << 8u) | s[off + 1u]);
}

inline uint8_t expand_3to8(uint32_t v) noexcept {
    return static_cast<uint8_t>((v << 5u) | (v << 2u) | (v >> 1u));
}

inline uint8_t expand_4to8(uint32_t v) noexcept {
    return static_cast<uint8_t>((v << 4u) | v);
}

inline uint8_t expand_5to8(uint32_t v) noexcept {
    return static_cast<uint8_t>((v << 3u) | (v >> 2u));
}

inline uint8_t expand_6to8(uint32_t v) noexcept {
    return static_cast<uint8_t>((v << 2u) | (v >> 4u));
}

inline void lookup_tlut(
    std::span<const uint8_t> tlut_bytes,
    uint32_t tlut_format,
    uint32_t index,
    uint8_t out_rgba[4]
) noexcept {
    const size_t byte_off = static_cast<size_t>(index) * 2u;
    if (byte_off >= tlut_bytes.size() || (tlut_bytes.size() - byte_off) < 2u) {
        // Fallback grayscale when TLUT is missing or out of bounds
        const uint8_t g = static_cast<uint8_t>(index & 0xFFu);
        out_rgba[0] = g;
        out_rgba[1] = g;
        out_rgba[2] = g;
        out_rgba[3] = 255u;
        return;
    }
    const uint16_t raw = safe_be16(tlut_bytes, byte_off);
    decode_gc_tlut_entry(raw, tlut_format, out_rgba);
}

template <size_t N>
inline void predecode_tlut_table(
    std::span<const uint8_t> tlut_bytes,
    uint32_t tlut_format,
    std::array<std::array<uint8_t, 4>, N>& out_table
) noexcept {
    for (size_t i = 0u; i < N; ++i) {
        lookup_tlut(tlut_bytes, tlut_format, static_cast<uint32_t>(i), out_table[i].data());
    }
}

inline void fnv1a_feed_bytes(uint64_t& h, const uint8_t* data, size_t len) noexcept {
    if (!data || len == 0u) {
        return;
    }
    for (size_t i = 0u; i < len; ++i) {
        h ^= static_cast<uint64_t>(data[i]);
        h *= 1099511628211ull;
    }
}

inline void fnv1a_feed_u32(uint64_t& h, uint32_t v) noexcept {
    const uint8_t b[4] = {
        static_cast<uint8_t>(v & 0xFFu),
        static_cast<uint8_t>((v >> 8u) & 0xFFu),
        static_cast<uint8_t>((v >> 16u) & 0xFFu),
        static_cast<uint8_t>((v >> 24u) & 0xFFu)
    };
    fnv1a_feed_bytes(h, b, 4u);
}

inline void write_px(uint8_t* out, uint32_t w, uint32_t x, uint32_t y,
                     uint8_t r, uint8_t g, uint8_t b, uint8_t a) noexcept {
    const size_t off = (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)) * 4u;
    out[off + 0u] = r;
    out[off + 1u] = g;
    out[off + 2u] = b;
    out[off + 3u] = a;
}

} // namespace

bool gc_texture_is_paletted(uint32_t format) noexcept {
    return format == GX_TF_C4 || format == GX_TF_C8 || format == GX_TF_C14X2;
}

size_t gc_texture_max_tlut_bytes(uint32_t format) noexcept {
    switch (format) {
        case GX_TF_C4:    return 16u * 2u;    // 16 entries
        case GX_TF_C8:    return 256u * 2u;   // 256 entries
        case GX_TF_C14X2: return 16384u * 2u; // 16384 entries
        default:          return 0u;
    }
}

void decode_gc_rgb565(uint16_t c, uint8_t out_rgba[4]) noexcept {
    out_rgba[0] = expand_5to8((c >> 11u) & 0x1Fu);
    out_rgba[1] = expand_6to8((c >> 5u) & 0x3Fu);
    out_rgba[2] = expand_5to8(c & 0x1Fu);
    out_rgba[3] = 255u;
}

void decode_gc_rgb5a3(uint16_t c, uint8_t out_rgba[4]) noexcept {
    if ((c & 0x8000u) != 0u) {
        out_rgba[0] = expand_5to8((c >> 10u) & 0x1Fu);
        out_rgba[1] = expand_5to8((c >> 5u) & 0x1Fu);
        out_rgba[2] = expand_5to8(c & 0x1Fu);
        out_rgba[3] = 255u;
    } else {
        out_rgba[3] = expand_3to8((c >> 12u) & 0x07u);
        out_rgba[0] = expand_4to8((c >> 8u) & 0x0Fu);
        out_rgba[1] = expand_4to8((c >> 4u) & 0x0Fu);
        out_rgba[2] = expand_4to8(c & 0x0Fu);
    }
}

void decode_gc_tlut_entry(uint16_t raw_be16, uint32_t tlut_format, uint8_t out_rgba[4]) noexcept {
    switch (tlut_format) {
        case 0u: { // IA8: high byte = alpha, low byte = intensity
            const uint8_t a = static_cast<uint8_t>((raw_be16 >> 8u) & 0xFFu);
            const uint8_t i = static_cast<uint8_t>(raw_be16 & 0xFFu);
            out_rgba[0] = i;
            out_rgba[1] = i;
            out_rgba[2] = i;
            out_rgba[3] = a;
            break;
        }
        case 1u: // RGB565
            decode_gc_rgb565(raw_be16, out_rgba);
            break;
        case 2u: // RGB5A3
        default:
            decode_gc_rgb5a3(raw_be16, out_rgba);
            break;
    }
}

size_t gc_texture_byte_size(uint16_t width, uint16_t height, uint32_t format) noexcept {
    if (width == 0u || height == 0u || width > kGcMaxTextureDim || height > kGcMaxTextureDim) {
        return 0u;
    }
    size_t tw = 4u;
    size_t th = 4u;
    size_t tile_bytes = 32u;
    switch (format) {
        case GX_TF_I4:
        case GX_TF_C4:
        case GX_TF_CMPR:
            tw = 8u; th = 8u; tile_bytes = 32u;
            break;
        case GX_TF_I8:
        case GX_TF_IA4:
        case GX_TF_C8:
            tw = 8u; th = 4u; tile_bytes = 32u;
            break;
        case GX_TF_IA8:
        case GX_TF_RGB565:
        case GX_TF_RGB5A3:
        case GX_TF_C14X2:
            tw = 4u; th = 4u; tile_bytes = 32u;
            break;
        case GX_TF_RGBA8:
            tw = 4u; th = 4u; tile_bytes = 64u;
            break;
        default:
            return 0u;
    }
    const size_t bx = (static_cast<size_t>(width) + tw - 1u) / tw;
    const size_t by = (static_cast<size_t>(height) + th - 1u) / th;
    return bx * by * tile_bytes;
}

uint64_t compute_gc_texture_content_hash(const GcTextureDecodeRequest& req) noexcept {
    uint64_t h = 14695981039346656037ull;
    fnv1a_feed_u32(h, static_cast<uint32_t>(req.width));
    fnv1a_feed_u32(h, static_cast<uint32_t>(req.height));
    fnv1a_feed_u32(h, req.format);

    const bool paletted = gc_texture_is_paletted(req.format);
    fnv1a_feed_u32(h, paletted ? req.tlut_format : 0u);

    const size_t expected = gc_texture_byte_size(req.width, req.height, req.format);
    const size_t tex_len  = (expected > 0u) ? (std::min)(req.tex_bytes.size(), expected) : req.tex_bytes.size();
    fnv1a_feed_u32(h, static_cast<uint32_t>(tex_len));
    if (tex_len > 0u) {
        fnv1a_feed_bytes(h, req.tex_bytes.data(), tex_len);
    }

    const size_t max_tlut = gc_texture_max_tlut_bytes(req.format);
    const size_t tlut_len = paletted ? (std::min)(req.tlut_bytes.size(), max_tlut) : 0u;
    fnv1a_feed_u32(h, static_cast<uint32_t>(tlut_len));
    if (tlut_len > 0u) {
        fnv1a_feed_bytes(h, req.tlut_bytes.data(), tlut_len);
    }
    return h;
}

std::vector<uint8_t> decode_gc_texture_rgba8(const GcTextureDecodeRequest& req) {
    if (gc_texture_byte_size(req.width, req.height, req.format) == 0u) {
        return {};
    }

    const uint32_t w = req.width;
    const uint32_t h = req.height;
    std::vector<uint8_t> out(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);
    uint8_t* dst = out.data();
    const auto src = req.tex_bytes;

    switch (req.format) {
        case GX_TF_I4: {
            const size_t bx = (static_cast<size_t>(w) + 7u) / 8u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 8u, ++tr) {
                const uint32_t max_py = (std::min)(8u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 8u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(8u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 4u;
                        for (uint32_t px = 0u; px < max_px; px += 2u) {
                            const uint8_t b = safe_u8(src, row_base + static_cast<size_t>(px >> 1u));
                            const uint8_t i0 = expand_4to8((b >> 4u) & 0x0Fu);
                            write_px(dst, w, tx + px, ty + py, i0, i0, i0, i0);
                            if (px + 1u < max_px) {
                                const uint8_t i1 = expand_4to8(b & 0x0Fu);
                                write_px(dst, w, tx + px + 1u, ty + py, i1, i1, i1, i1);
                            }
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_I8: {
            const size_t bx = (static_cast<size_t>(w) + 7u) / 8u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 4u, ++tr) {
                const uint32_t max_py = (std::min)(4u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 8u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(8u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 8u;
                        for (uint32_t px = 0u; px < max_px; ++px) {
                            const uint8_t i = safe_u8(src, row_base + px);
                            write_px(dst, w, tx + px, ty + py, i, i, i, i);
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_IA4: {
            const size_t bx = (static_cast<size_t>(w) + 7u) / 8u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 4u, ++tr) {
                const uint32_t max_py = (std::min)(4u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 8u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(8u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 8u;
                        for (uint32_t px = 0u; px < max_px; ++px) {
                            const uint8_t b = safe_u8(src, row_base + px);
                            const uint8_t a = expand_4to8((b >> 4u) & 0x0Fu);
                            const uint8_t i = expand_4to8(b & 0x0Fu);
                            write_px(dst, w, tx + px, ty + py, i, i, i, a);
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_IA8: {
            const size_t bx = (static_cast<size_t>(w) + 3u) / 4u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 4u, ++tr) {
                const uint32_t max_py = (std::min)(4u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 4u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(4u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 8u;
                        for (uint32_t px = 0u; px < max_px; ++px) {
                            const size_t off = row_base + static_cast<size_t>(px) * 2u;
                            const uint8_t a = safe_u8(src, off + 0u);
                            const uint8_t i = safe_u8(src, off + 1u);
                            write_px(dst, w, tx + px, ty + py, i, i, i, a);
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_RGB565: {
            const size_t bx = (static_cast<size_t>(w) + 3u) / 4u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 4u, ++tr) {
                const uint32_t max_py = (std::min)(4u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 4u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(4u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 8u;
                        for (uint32_t px = 0u; px < max_px; ++px) {
                            uint8_t c[4]{};
                            decode_gc_rgb565(safe_be16(src, row_base + static_cast<size_t>(px) * 2u), c);
                            write_px(dst, w, tx + px, ty + py, c[0], c[1], c[2], c[3]);
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_RGB5A3: {
            const size_t bx = (static_cast<size_t>(w) + 3u) / 4u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 4u, ++tr) {
                const uint32_t max_py = (std::min)(4u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 4u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(4u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 8u;
                        for (uint32_t px = 0u; px < max_px; ++px) {
                            uint8_t c[4]{};
                            decode_gc_rgb5a3(safe_be16(src, row_base + static_cast<size_t>(px) * 2u), c);
                            write_px(dst, w, tx + px, ty + py, c[0], c[1], c[2], c[3]);
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_RGBA8: {
            const size_t bx = (static_cast<size_t>(w) + 3u) / 4u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 4u, ++tr) {
                const uint32_t max_py = (std::min)(4u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 4u, ++tc) {
                    const size_t ar_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 64u;
                    const size_t gb_base = ar_base + 32u;
                    const uint32_t max_px = (std::min)(4u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        for (uint32_t px = 0u; px < max_px; ++px) {
                            const size_t idx = (static_cast<size_t>(py) * 4u + static_cast<size_t>(px)) * 2u;
                            const uint8_t a = safe_u8(src, ar_base + idx + 0u);
                            const uint8_t r = safe_u8(src, ar_base + idx + 1u);
                            const uint8_t g = safe_u8(src, gb_base + idx + 0u);
                            const uint8_t b = safe_u8(src, gb_base + idx + 1u);
                            write_px(dst, w, tx + px, ty + py, r, g, b, a);
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_C4: {
            std::array<std::array<uint8_t, 4>, 16> lut{};
            predecode_tlut_table(req.tlut_bytes, req.tlut_format, lut);
            const size_t bx = (static_cast<size_t>(w) + 7u) / 8u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 8u, ++tr) {
                const uint32_t max_py = (std::min)(8u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 8u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(8u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 4u;
                        for (uint32_t px = 0u; px < max_px; px += 2u) {
                            const uint8_t b = safe_u8(src, row_base + static_cast<size_t>(px >> 1u));
                            const auto& c0 = lut[(b >> 4u) & 0x0Fu];
                            write_px(dst, w, tx + px, ty + py, c0[0], c0[1], c0[2], c0[3]);
                            if (px + 1u < max_px) {
                                const auto& c1 = lut[b & 0x0Fu];
                                write_px(dst, w, tx + px + 1u, ty + py, c1[0], c1[1], c1[2], c1[3]);
                            }
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_C8: {
            std::array<std::array<uint8_t, 4>, 256> lut{};
            predecode_tlut_table(req.tlut_bytes, req.tlut_format, lut);
            const size_t bx = (static_cast<size_t>(w) + 7u) / 8u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 4u, ++tr) {
                const uint32_t max_py = (std::min)(4u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 8u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(8u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 8u;
                        for (uint32_t px = 0u; px < max_px; ++px) {
                            const auto& c = lut[safe_u8(src, row_base + px)];
                            write_px(dst, w, tx + px, ty + py, c[0], c[1], c[2], c[3]);
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_C14X2: {
            const size_t bx = (static_cast<size_t>(w) + 3u) / 4u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 4u, ++tr) {
                const uint32_t max_py = (std::min)(4u, h - ty);
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 4u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    const uint32_t max_px = (std::min)(4u, w - tx);
                    for (uint32_t py = 0u; py < max_py; ++py) {
                        const size_t row_base = tile_base + static_cast<size_t>(py) * 8u;
                        for (uint32_t px = 0u; px < max_px; ++px) {
                            const uint16_t idx = static_cast<uint16_t>(
                                safe_be16(src, row_base + static_cast<size_t>(px) * 2u) & 0x3FFFu);
                            uint8_t c[4]{};
                            lookup_tlut(req.tlut_bytes, req.tlut_format, idx, c);
                            write_px(dst, w, tx + px, ty + py, c[0], c[1], c[2], c[3]);
                        }
                    }
                }
            }
            break;
        }
        case GX_TF_CMPR: {
            const size_t bx = (static_cast<size_t>(w) + 7u) / 8u;
            for (uint32_t ty = 0u, tr = 0u; ty < h; ty += 8u, ++tr) {
                for (uint32_t tx = 0u, tc = 0u; tx < w; tx += 8u, ++tc) {
                    const size_t tile_base = (static_cast<size_t>(tr) * bx + static_cast<size_t>(tc)) * 32u;
                    for (uint32_t sy = 0u; sy < 8u; sy += 4u) {
                        if (ty + sy >= h) continue;
                        const uint32_t max_py = (std::min)(4u, h - (ty + sy));
                        for (uint32_t sx = 0u; sx < 8u; sx += 4u) {
                            if (tx + sx >= w) continue;
                            const uint32_t max_px = (std::min)(4u, w - (tx + sx));
                            const size_t sub_idx = static_cast<size_t>((sy >> 2u) * 2u + (sx >> 2u));
                            const size_t sub_off = tile_base + sub_idx * 8u;

                            const uint16_t c0_raw = safe_be16(src, sub_off + 0u);
                            const uint16_t c1_raw = safe_be16(src, sub_off + 2u);
                            uint8_t pal[4][4]{};
                            decode_gc_rgb565(c0_raw, pal[0]);
                            decode_gc_rgb565(c1_raw, pal[1]);
                            if (c0_raw > c1_raw) {
                                for (int ch = 0; ch < 3; ++ch) {
                                    pal[2][ch] = static_cast<uint8_t>((2u * pal[0][ch] + pal[1][ch] + 1u) / 3u);
                                    pal[3][ch] = static_cast<uint8_t>((pal[0][ch] + 2u * pal[1][ch] + 1u) / 3u);
                                }
                                pal[2][3] = 255u;
                                pal[3][3] = 255u;
                            } else {
                                for (int ch = 0; ch < 3; ++ch) {
                                    pal[2][ch] = static_cast<uint8_t>((pal[0][ch] + pal[1][ch]) / 2u);
                                    pal[3][ch] = 0u;
                                }
                                pal[2][3] = 255u;
                                pal[3][3] = 0u; // Full transparency RGB=0,A=0 when c0 <= c1 (prevents bilinear black fringe)
                            }
                            for (uint32_t py = 0u; py < max_py; ++py) {
                                const uint8_t row_bits = safe_u8(src, sub_off + 4u + py);
                                for (uint32_t px = 0u; px < max_px; ++px) {
                                    const uint32_t code = (row_bits >> (6u - px * 2u)) & 3u;
                                    write_px(dst, w, tx + sx + px, ty + sy + py,
                                             pal[code][0], pal[code][1], pal[code][2], pal[code][3]);
                                }
                            }
                        }
                    }
                }
            }
            break;
        }
        default:
            return {};
    }

    return out;
}

GcTextureDecodeCache::GcTextureDecodeCache(size_t max_entries) noexcept
    : capacity_(max_entries > 0u ? max_entries : 1u) {}

void GcTextureDecodeCache::clear() noexcept {
    entries_.clear();
    lru_tick_ = 0ull;
}

void GcTextureDecodeCache::set_capacity(size_t max_entries) noexcept {
    capacity_ = (max_entries > 0u) ? max_entries : 1u;
    while (entries_.size() > capacity_) {
        auto oldest = entries_.begin();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->second.last_tick < oldest->second.last_tick) {
                oldest = it;
            }
        }
        entries_.erase(oldest);
        ++evictions_;
    }
}

const std::vector<uint8_t>* GcTextureDecodeCache::get_or_decode(
    const GcTextureDecodeRequest& req,
    uint64_t* out_hash
) {
    if (gc_texture_byte_size(req.width, req.height, req.format) == 0u) {
        return nullptr;
    }
    const uint64_t hash = compute_gc_texture_content_hash(req);
    if (out_hash != nullptr) {
        *out_hash = hash;
    }
    if (auto it = entries_.find(hash); it != entries_.end()) {
        it->second.last_tick = ++lru_tick_;
        ++hits_;
        return &it->second.rgba8;
    }

    std::vector<uint8_t> decoded = decode_gc_texture_rgba8(req);
    if (decoded.empty()) {
        return nullptr;
    }
    ++misses_;

    while (entries_.size() >= capacity_) {
        auto oldest = entries_.begin();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->second.last_tick < oldest->second.last_tick) {
                oldest = it;
            }
        }
        entries_.erase(oldest);
        ++evictions_;
    }

    auto [ins_it, inserted] = entries_.emplace(hash, CacheEntry{std::move(decoded), ++lru_tick_});
    (void)inserted;
    return &ins_it->second.rgba8;
}

GcTextureCacheStats GcTextureDecodeCache::stats() const noexcept {
    return GcTextureCacheStats{entries_.size(), capacity_, hits_, misses_, evictions_};
}

} // namespace vj::runtime
