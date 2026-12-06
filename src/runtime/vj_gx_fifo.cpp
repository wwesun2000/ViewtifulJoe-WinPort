#include "vj_gx_fifo.hpp"

#include "ngc_logger.hpp"

#ifdef VJ_HAS_GFX

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace vj::runtime {

namespace {

bool same_texture(const GXBoundTexture& a, const GXBoundTexture& b) noexcept {
    return a.data_vaddr == b.data_vaddr && a.width == b.width && a.height == b.height &&
           a.format == b.format && a.wrap_s == b.wrap_s && a.wrap_t == b.wrap_t &&
           a.tlut_name == b.tlut_name && a.max_aniso == b.max_aniso && a.content_hash == b.content_hash;
}

bool same_tlut(const GXTlutSlot& a, const GXTlutSlot& b) noexcept {
    return a.data_vaddr == b.data_vaddr && a.format == b.format &&
           a.num_entries == b.num_entries && a.content_hash == b.content_hash;
}

bool can_coalesce_draws(const GXDrawBatch& a, const GXDrawBatch& b) noexcept {
    // HUD and film effects are classified using each orthographic draw's geometry.
    return a.proj_type == 0u && a.proj_type == b.proj_type &&
           static_cast<uint64_t>(a.index_offset) + a.index_count == b.index_offset &&
           a.tev_mode == b.tev_mode && a.has_texture == b.has_texture &&
           (!a.has_texture || (same_texture(a.texture, b.texture) && same_tlut(a.tlut, b.tlut))) &&
           a.has_stage1_tex == b.has_stage1_tex && a.stage1_op == b.stage1_op &&
           (!a.has_stage1_tex || (same_texture(a.stage1_texture, b.stage1_texture) &&
                                  same_tlut(a.stage1_tlut, b.stage1_tlut))) &&
           a.tev_ksel_c0 == b.tev_ksel_c0 && a.tev_ksel_a0 == b.tev_ksel_a0 &&
           a.z_enable == b.z_enable && a.z_write == b.z_write && a.z_func == b.z_func &&
           a.z_comp_loc == b.z_comp_loc && a.blend_type == b.blend_type &&
           a.blend_src == b.blend_src && a.blend_dst == b.blend_dst &&
           a.blend_subtract == b.blend_subtract && a.blend_logic_en == b.blend_logic_en &&
           a.blend_logic_op == b.blend_logic_op && a.color_update == b.color_update &&
           a.alpha_update == b.alpha_update && a.cull_mode == b.cull_mode &&
           a.alpha_compare.comp0 == b.alpha_compare.comp0 && a.alpha_compare.ref0 == b.alpha_compare.ref0 &&
           a.alpha_compare.op == b.alpha_compare.op &&
           a.alpha_compare.comp1 == b.alpha_compare.comp1 && a.alpha_compare.ref1 == b.alpha_compare.ref1 &&
           std::bit_cast<uint32_t>(a.tev_scale) == std::bit_cast<uint32_t>(b.tev_scale) &&
           std::memcmp(a.proj_mtx, b.proj_mtx, sizeof(a.proj_mtx)) == 0 &&
           std::memcmp(a.tev_color, b.tev_color, sizeof(a.tev_color)) == 0 &&
           std::memcmp(a.konst_color, b.konst_color, sizeof(a.konst_color)) == 0 &&
           std::memcmp(a.konst_colors, b.konst_colors, sizeof(a.konst_colors)) == 0 &&
           std::memcmp(a.viewport, b.viewport, sizeof(a.viewport)) == 0 &&
           std::memcmp(a.scissor, b.scissor, sizeof(a.scissor)) == 0;
}

inline uint16_t read_be16_buf(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
}

inline uint32_t read_be32_buf(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

// Cache the RAM base for the entire attribute, with a per-index bounds check.
struct IndexedVertexArray {
    uint32_t base_va;
    uint32_t stride;
    const uint8_t* base_ptr;
    uint32_t last_offset;

    const uint8_t* element(uint32_t offset) const noexcept {
        return base_ptr && offset <= last_offset ? base_ptr + offset : nullptr;
    }
};

inline float bits_to_f32(uint32_t bits) noexcept {
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(float));
    return f;
}

inline uint8_t expand_5_to_8(uint32_t v) noexcept {
    return static_cast<uint8_t>((v << 3) | (v >> 2));
}

inline uint8_t expand_6_to_8(uint32_t v) noexcept {
    return static_cast<uint8_t>((v << 2) | (v >> 4));
}

inline uint8_t expand_4_to_8(uint32_t v) noexcept {
    return static_cast<uint8_t>((v << 4) | v);
}

inline uint8_t expand_3_to_8(uint32_t v) noexcept {
    return static_cast<uint8_t>((v << 5) | (v << 2) | (v >> 1));
}

inline void decode_rgb565(uint16_t c, uint8_t out[4]) noexcept {
    out[0] = expand_5_to_8((c >> 11) & 0x1Fu);
    out[1] = expand_6_to_8((c >> 5) & 0x3Fu);
    out[2] = expand_5_to_8(c & 0x1Fu);
    out[3] = 255u;
}

inline void decode_rgb5a3(uint16_t c, uint8_t out[4]) noexcept {
    if ((c & 0x8000u) != 0u) {
        out[0] = expand_5_to_8((c >> 10) & 0x1Fu);
        out[1] = expand_5_to_8((c >> 5) & 0x1Fu);
        out[2] = expand_5_to_8(c & 0x1Fu);
        out[3] = 255u;
    } else {
        out[3] = expand_3_to_8((c >> 12) & 0x07u);
        out[0] = expand_4_to_8((c >> 8) & 0x0Fu);
        out[1] = expand_4_to_8((c >> 4) & 0x0Fu);
        out[2] = expand_4_to_8(c & 0x0Fu);
    }
}

inline void decode_tlut_entry(const Memory& mem, const vj::GXTlutSlot& tlut, uint32_t index, uint8_t out[4]) noexcept {
    if (tlut.data_vaddr == 0u) {
        const uint8_t g = static_cast<uint8_t>(index & 0xFFu);
        out[0] = g; out[1] = g; out[2] = g; out[3] = 255u;
        return;
    }
    const uint32_t va = tlut.data_vaddr + index * 2u;
    if (!mem.is_valid_range(va, 2u)) {
        out[0] = 255u; out[1] = 0u; out[2] = 255u; out[3] = 255u;
        return;
    }
    const uint16_t raw = mem.read_u16(va);
    switch (tlut.format & 3u) {
        case 0u: { // IA8
            const uint8_t i = static_cast<uint8_t>(raw & 0xFFu);
            const uint8_t a = static_cast<uint8_t>((raw >> 8) & 0xFFu);
            out[0] = i; out[1] = i; out[2] = i; out[3] = a;
            break;
        }
        case 1u: // RGB565
            decode_rgb565(raw, out);
            break;
        case 2u: // RGB5A3
        default:
            decode_rgb5a3(raw, out);
            break;
    }
}

inline float clamp_s11_norm(uint32_t raw11) noexcept {
    int32_t v = static_cast<int32_t>(raw11 & 0x7FFu);
    if (v & 0x400) v -= 2048;
    if (v < 0) v = 0;
    if (v > 255) v = 255;
    return static_cast<float>(v) / 255.0f;
}

inline void set_default_ortho_512x448(float m[4][4]) noexcept {
    std::memset(m, 0, sizeof(float) * 16u);
    m[0][0] =  2.0f / static_cast<float>(vj::kGvfj08DefaultEfbWidth);
    m[0][3] = -1.0f;
    m[1][1] = -2.0f / static_cast<float>(vj::kGvfj08DefaultEfbHeight);
    m[1][3] =  1.0f;
    m[2][2] =  1.0f / 2000.0f;
    m[2][3] = -0.5f;
    m[3][3] =  1.0f;
}

} // namespace

std::vector<uint8_t> decode_gc_texture_to_rgba8(
    const Memory& mem,
    const vj::GXBoundTexture& tex,
    const vj::GXTlutSlot& tlut) {
    if (tex.width == 0u || tex.height == 0u || tex.width > 1024u || tex.height > 1024u || tex.data_vaddr == 0u) {
        return {};
    }
    const uint32_t w = tex.width;
    const uint32_t h = tex.height;
    std::vector<uint8_t> out(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 0u);

    auto put_pixel = [&](uint32_t x, uint32_t y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
        if (x < w && y < h) {
            uint8_t* dst = out.data() + (static_cast<size_t>(y) * w + x) * 4u;
            dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = a;
        }
    };

    uint32_t src = tex.data_vaddr;
    switch (tex.format) {
        case vj::GX_TF_I4: {
            const uint32_t bw = (w + 7u) / 8u;
            const uint32_t bh = (h + 7u) / 8u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t py = 0u; py < 8u; ++py) {
                        for (uint32_t px = 0u; px < 8u; px += 2u) {
                            const uint8_t byte = mem.read_u8(src++);
                            const uint8_t p0 = expand_4_to_8((byte >> 4) & 0xFu);
                            const uint8_t p1 = expand_4_to_8(byte & 0xFu);
                            put_pixel(tx * 8u + px + 0u, ty * 8u + py, p0, p0, p0, p0);
                            put_pixel(tx * 8u + px + 1u, ty * 8u + py, p1, p1, p1, p1);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_I8: {
            const uint32_t bw = (w + 7u) / 8u;
            const uint32_t bh = (h + 3u) / 4u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t py = 0u; py < 4u; ++py) {
                        for (uint32_t px = 0u; px < 8u; ++px) {
                            const uint8_t v = mem.read_u8(src++);
                            put_pixel(tx * 8u + px, ty * 4u + py, v, v, v, v);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_IA4: {
            const uint32_t bw = (w + 7u) / 8u;
            const uint32_t bh = (h + 3u) / 4u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t py = 0u; py < 4u; ++py) {
                        for (uint32_t px = 0u; px < 8u; ++px) {
                            const uint8_t byte = mem.read_u8(src++);
                            const uint8_t a = expand_4_to_8((byte >> 4) & 0xFu);
                            const uint8_t i = expand_4_to_8(byte & 0xFu);
                            put_pixel(tx * 8u + px, ty * 4u + py, i, i, i, a);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_IA8: {
            const uint32_t bw = (w + 3u) / 4u;
            const uint32_t bh = (h + 3u) / 4u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t py = 0u; py < 4u; ++py) {
                        for (uint32_t px = 0u; px < 4u; ++px) {
                            const uint8_t a = mem.read_u8(src++);
                            const uint8_t i = mem.read_u8(src++);
                            put_pixel(tx * 4u + px, ty * 4u + py, i, i, i, a);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_RGB565: {
            const uint32_t bw = (w + 3u) / 4u;
            const uint32_t bh = (h + 3u) / 4u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t py = 0u; py < 4u; ++py) {
                        for (uint32_t px = 0u; px < 4u; ++px) {
                            const uint16_t c = mem.read_u16(src);
                            src += 2u;
                            uint8_t rgba[4]{};
                            decode_rgb565(c, rgba);
                            put_pixel(tx * 4u + px, ty * 4u + py, rgba[0], rgba[1], rgba[2], rgba[3]);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_RGB5A3: {
            const uint32_t bw = (w + 3u) / 4u;
            const uint32_t bh = (h + 3u) / 4u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t py = 0u; py < 4u; ++py) {
                        for (uint32_t px = 0u; px < 4u; ++px) {
                            const uint16_t c = mem.read_u16(src);
                            src += 2u;
                            uint8_t rgba[4]{};
                            decode_rgb5a3(c, rgba);
                            put_pixel(tx * 4u + px, ty * 4u + py, rgba[0], rgba[1], rgba[2], rgba[3]);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_RGBA8: {
            const uint32_t bw = (w + 3u) / 4u;
            const uint32_t bh = (h + 3u) / 4u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    const uint32_t ar_base = src;
                    const uint32_t gb_base = src + 32u;
                    src += 64u;
                    for (uint32_t py = 0u; py < 4u; ++py) {
                        for (uint32_t px = 0u; px < 4u; ++px) {
                            const uint32_t idx = (py * 4u + px) * 2u;
                            const uint8_t a = mem.read_u8(ar_base + idx + 0u);
                            const uint8_t r = mem.read_u8(ar_base + idx + 1u);
                            const uint8_t g = mem.read_u8(gb_base + idx + 0u);
                            const uint8_t b = mem.read_u8(gb_base + idx + 1u);
                            put_pixel(tx * 4u + px, ty * 4u + py, r, g, b, a);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_C4: {
            const uint32_t bw = (w + 7u) / 8u;
            const uint32_t bh = (h + 7u) / 8u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t py = 0u; py < 8u; ++py) {
                        for (uint32_t px = 0u; px < 8u; px += 2u) {
                            const uint8_t byte = mem.read_u8(src++);
                            uint8_t c0[4]{};
                            uint8_t c1[4]{};
                            decode_tlut_entry(mem, tlut, (byte >> 4) & 0xFu, c0);
                            decode_tlut_entry(mem, tlut, byte & 0xFu, c1);
                            put_pixel(tx * 8u + px + 0u, ty * 8u + py, c0[0], c0[1], c0[2], c0[3]);
                            put_pixel(tx * 8u + px + 1u, ty * 8u + py, c1[0], c1[1], c1[2], c1[3]);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_C8: {
            const uint32_t bw = (w + 7u) / 8u;
            const uint32_t bh = (h + 3u) / 4u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t py = 0u; py < 4u; ++py) {
                        for (uint32_t px = 0u; px < 8u; ++px) {
                            const uint8_t idx = mem.read_u8(src++);
                            uint8_t c[4]{};
                            decode_tlut_entry(mem, tlut, idx, c);
                            put_pixel(tx * 8u + px, ty * 4u + py, c[0], c[1], c[2], c[3]);
                        }
                    }
                }
            }
            break;
        }
        case vj::GX_TF_CMPR: {
            const uint32_t bw = (w + 7u) / 8u;
            const uint32_t bh = (h + 7u) / 8u;
            for (uint32_t ty = 0u; ty < bh; ++ty) {
                for (uint32_t tx = 0u; tx < bw; ++tx) {
                    for (uint32_t sy = 0u; sy < 2u; ++sy) {
                        for (uint32_t sx = 0u; sx < 2u; ++sx) {
                            const uint16_t raw0 = mem.read_u16(src + 0u);
                            const uint16_t raw1 = mem.read_u16(src + 2u);
                            uint8_t pal[4][4]{};
                            decode_rgb565(raw0, pal[0]);
                            decode_rgb565(raw1, pal[1]);
                            if (raw0 > raw1) {
                                for (int k = 0; k < 3; ++k) {
                                    pal[2][k] = static_cast<uint8_t>((2u * pal[0][k] + pal[1][k] + 1u) / 3u);
                                    pal[3][k] = static_cast<uint8_t>((pal[0][k] + 2u * pal[1][k] + 1u) / 3u);
                                }
                                pal[2][3] = 255u;
                                pal[3][3] = 255u;
                            } else {
                                for (int k = 0; k < 3; ++k) {
                                    pal[2][k] = static_cast<uint8_t>((pal[0][k] + pal[1][k]) / 2u);
                                    pal[3][k] = 0u;
                                }
                                pal[2][3] = 255u;
                                pal[3][3] = 0u;
                            }
                            for (uint32_t py = 0u; py < 4u; ++py) {
                                const uint8_t row_bits = mem.read_u8(src + 4u + py);
                                for (uint32_t px = 0u; px < 4u; ++px) {
                                    const uint32_t sel = (row_bits >> (6u - px * 2u)) & 3u;
                                    put_pixel(
                                        tx * 8u + sx * 4u + px,
                                        ty * 8u + sy * 4u + py,
                                        pal[sel][0], pal[sel][1], pal[sel][2], pal[sel][3]);
                                }
                            }
                            src += 8u;
                        }
                    }
                }
            }
            break;
        }
        default: {
            // Unsupported format: fill solid white so geometry remains visible
            for (size_t i = 0; i < out.size(); i += 4u) {
                out[i + 0u] = 255u;
                out[i + 1u] = 255u;
                out[i + 2u] = 255u;
                out[i + 3u] = 255u;
            }
            break;
        }
    }
    return out;
}

VjGxFifoDecoder::VjGxFifoDecoder() {
    reset();
}

void VjGxFifoDecoder::reset() {
    stream_.clear();
    stream_.reserve(65536u);
    cursor_ = 0u;
    min_needed_bytes_ = 0u;
    frame_.clear();
    stats_ = GxFifoStats{};

    vcd_lo_ = 0u;
    vcd_hi_ = 0u;
    vat_a_.fill(0u);
    vat_b_.fill(0u);
    vat_c_.fill(0u);
    cp_matidx_a_ = 0u;
    cp_matidx_b_ = 0u;
    array_base_.fill(0u);
    array_stride_.fill(0u);

    xf_pos_mtx_mem_.fill(0.0f);
    xf_pos_mtx_written_.fill(false);
    xf_nrm_mtx_mem_.fill(0.0f);
    xf_nrm_mtx_written_.fill(false);
    xf_lights_.fill(XfLight{});
    xf_dual_mtx_mem_.fill(0.0f);
    xf_dual_mtx_written_.fill(false);
    // Seed PosMtx 0 with identity 3x4
    xf_pos_mtx_mem_[0] = 1.0f;
    xf_pos_mtx_mem_[5] = 1.0f;
    xf_pos_mtx_mem_[10] = 1.0f;
    xf_mtx_idx_a_ = (60u << 6) | (60u << 12) | (60u << 18) | (60u << 24);
    xf_mtx_idx_b_ = 60u | (60u << 6) | (60u << 12) | (60u << 18);
    xf_dualtex_en_ = 0u;
    xf_texgen_.fill(0u);
    xf_dualtex_.fill(0u);
    xf_vp_.fill(0.0f);
    xf_vp_valid_ = false;
    xf_proj_.fill(0.0f);
    xf_proj_m32_   = -1.0f;
    xf_proj_m33_   = 0.0f;
    xf_proj_type_  = 1u;
    xf_proj_valid_ = false;
    last_proj_analysis_ = GxProjectionAnalysis{};
    xf_mat_color_ = {0xFFFFFFFFu, 0xFFFFFFFFu};
    xf_amb_color_ = {0xFFFFFFFFu, 0xFFFFFFFFu};
    xf_chan_ctrl_.fill(0u);

    cull_mode_      = 0u;
    num_tev_stages_ = 1u;
    z_enable_       = false;
    z_write_        = false;
    z_func_         = 3u;
    z_comp_loc_     = true;
    blend_type_     = 1u;
    blend_src_      = 4u;
    blend_dst_      = 5u;
    blend_subtract_ = false;
    blend_logic_en_ = false;
    blend_logic_op_ = 3u;
    color_update_   = true;
    alpha_update_   = true;
    alpha_compare_  = vj::GXAlphaCompareState{};
    scissor_x0_     = 0;
    scissor_y0_     = 0;
    scissor_x1_     = static_cast<int32_t>(vj::kGvfj08DefaultEfbWidth) - 1;
    scissor_y1_     = static_cast<int32_t>(vj::kGvfj08DefaultEfbHeight) - 1;
    scissor_valid_  = false;
    disp_copy_src_[0] = 0u;
    disp_copy_src_[1] = 0u;
    disp_copy_src_[2] = vj::kGvfj08DefaultEfbWidth;
    disp_copy_src_[3] = vj::kGvfj08DefaultEfbHeight;

    tev_texmap0_    = 0u;
    tev_texcoord0_  = 0u;
    tev_enable0_    = false;
    tev_order_set_  = false;
    tev_texmap1_    = 1u;
    tev_texcoord1_  = 1u;
    tev_enable1_    = false;
    tev_color_env0_ = 0u;
    tev_color_set_  = false;
    tev_color_envs_.fill(0u);
    tev_alpha_envs_.fill(0u);
    diag_3d_sigs_.clear();
    diag_movieland_sigs_.clear();
    frames_taken_ = 0u;
    for (int i = 0; i < 4; ++i) {
        tev_regs_[i][0] = 1.0f;
        tev_regs_[i][1] = 1.0f;
        tev_regs_[i][2] = 1.0f;
        tev_regs_[i][3] = 1.0f;
        konst_colors_[i][0] = 1.0f;
        konst_colors_[i][1] = 1.0f;
        konst_colors_[i][2] = 1.0f;
        konst_colors_[i][3] = 1.0f;
    }
    tev_ksel_c0_ = 12u;
    tev_ksel_a0_ = 28u;

    su_manual_enable_.fill(false);
    su_bp_written_.fill(false);
    su_s_scale_.fill(1u);
    su_t_scale_.fill(1u);
    last_texcoord_diag_ = TexCoordDiag{};
    for (auto& t : tex_slots_) t = vj::GXBoundTexture{};
    tlut_slots_.clear();
}

void VjGxFifoDecoder::clear_frame_geometry() {
    frame_.clear();
}

uint64_t VjGxFifoDecoder::hash_texture_content(
    const Memory& mem,
    uint32_t vaddr,
    uint16_t w,
    uint16_t h,
    uint32_t fmt) noexcept {
    if (vaddr == 0u || w == 0u || h == 0u) return 0ull;
    uint32_t bpp_num = 1u;
    uint32_t bpp_den = 1u;
    switch (fmt) {
        case vj::GX_TF_I4:
        case vj::GX_TF_C4:
        case vj::GX_TF_CMPR: bpp_num = 1u; bpp_den = 2u; break;
        case vj::GX_TF_I8:
        case vj::GX_TF_IA4:
        case vj::GX_TF_C8:   bpp_num = 1u; bpp_den = 1u; break;
        case vj::GX_TF_C14X2:
        case vj::GX_TF_IA8:
        case vj::GX_TF_RGB565:
        case vj::GX_TF_RGB5A3: bpp_num = 2u; bpp_den = 1u; break;
        case vj::GX_TF_RGBA8:  bpp_num = 4u; bpp_den = 1u; break;
        default: break;
    }
    const size_t approx_bytes = (std::max)(static_cast<size_t>(32u),
        (static_cast<size_t>(w) * static_cast<size_t>(h) * bpp_num) / bpp_den);
    const size_t step = (approx_bytes <= 4096u) ? 1u : (approx_bytes / 512u);
    return mem.hash_bytes(vaddr, approx_bytes, step);
}

void VjGxFifoDecoder::set_bound_texture(
    uint32_t map_id,
    uint32_t data_vaddr,
    uint16_t width,
    uint16_t height,
    uint32_t format,
    uint8_t wrap_s,
    uint8_t wrap_t,
    uint32_t tlut_name,
    const Memory& mem) {
    if (map_id >= 8u) return;
    vj::GXBoundTexture& slot = tex_slots_[map_id];
    slot.data_vaddr   = data_vaddr;
    slot.width        = width;
    slot.height       = height;
    slot.format       = format;
    slot.wrap_s       = wrap_s;
    slot.wrap_t       = wrap_t;
    slot.tlut_name    = tlut_name;
    slot.content_hash = hash_texture_content(mem, data_vaddr, width, height, format);
}

void VjGxFifoDecoder::set_tlut_slot(uint32_t tlut_name, uint32_t data_vaddr, uint32_t format, uint16_t num_entries, const Memory* mem) {
    vj::GXTlutSlot slot{};
    slot.data_vaddr  = data_vaddr;
    slot.format      = format;
    slot.num_entries = num_entries;
    if (mem) slot.content_hash = mem->hash_bytes(data_vaddr, static_cast<size_t>(num_entries) * 2u);
    tlut_slots_[tlut_name] = slot;
}

void VjGxFifoDecoder::set_tex_coord_scale_manual(uint32_t coord, bool enabled, uint16_t s_scale, uint16_t t_scale) {
    if (coord >= 8u) return;
    su_manual_enable_[coord] = enabled;
    su_s_scale_[coord]       = (s_scale != 0u) ? s_scale : 1u;
    su_t_scale_[coord]       = (t_scale != 0u) ? t_scale : 1u;
}

void VjGxFifoDecoder::push_fifo_bytes(const uint8_t* data, size_t size, const Memory& mem) {
    if (!data || size == 0u) return;
    stream_.insert(stream_.end(), data, data + size);
    if (stream_.size() - cursor_ < min_needed_bytes_) return;
    min_needed_bytes_ = 0u;
    drain_stream(mem, 0u);
}

void VjGxFifoDecoder::drain_stream(const Memory& mem, uint32_t dl_depth) {
    const size_t before = cursor_;
    (void)decode_buffer(stream_.data(), stream_.size(), cursor_, mem, dl_depth);
    stats_.bytes_parsed += static_cast<uint64_t>(cursor_ - before);
    if (cursor_ >= stream_.size()) {
        stream_.clear();
        cursor_ = 0u;
    } else if (cursor_ >= 4096u) {
        stream_.erase(stream_.begin(), stream_.begin() + static_cast<ptrdiff_t>(cursor_));
        cursor_ = 0u;
    }
}

bool VjGxFifoDecoder::decode_buffer(
    const uint8_t* buf,
    size_t len,
    size_t& cursor,
    const Memory& mem,
    uint32_t dl_depth, DisplayListVertexCache* cache) {
    while (cursor < len) {
        const size_t avail = len - cursor;
        const uint8_t cmd = buf[cursor];
        if (cache && (cmd & 0xc0u) != 0x80u && cmd != 0u) cache->vat = 0xff;

        if (cmd == 0x00u || cmd == 0x48u) { // GX_NOP / GX_INVAL_VTX_CACHE
            cursor += 1u;
            stats_.commands_parsed += 1ull;
            continue;
        }
        if (cmd == 0x08u) { // GX_LOAD_CP_REG
            if (avail < 6u) { if (dl_depth == 0u) min_needed_bytes_ = 6u; return false; }
            const uint8_t reg  = buf[cursor + 1u];
            const uint32_t val = read_be32_buf(buf + cursor + 2u);
            cursor += 6u;
            handle_cp_reg(reg, val);
            stats_.commands_parsed += 1ull;
            continue;
        }
        if (cmd == 0x10u) { // GX_LOAD_XF_REG
            if (avail < 5u) { if (dl_depth == 0u) min_needed_bytes_ = 5u; return false; }
            const uint32_t hdr   = read_be32_buf(buf + cursor + 1u);
            const uint32_t count = ((hdr >> 16) & 0xFFFFu) + 1u;
            const uint16_t addr  = static_cast<uint16_t>(hdr & 0xFFFFu);
            if (count > 256u) {
                cursor += 1u;
                stats_.unknown_opcodes += 1ull;
                continue;
            }
            const size_t need = 5u + static_cast<size_t>(count) * 4u;
            if (avail < need) { if (dl_depth == 0u) min_needed_bytes_ = need; return false; }
            for (uint32_t i = 0u; i < count; ++i) {
                const uint32_t val = read_be32_buf(buf + cursor + 5u + static_cast<size_t>(i) * 4u);
                handle_xf_reg(static_cast<uint16_t>(addr + i), val);
            }
            cursor += need;
            stats_.commands_parsed += 1ull;
            continue;
        }
        if (cmd == 0x20u || cmd == 0x28u || cmd == 0x30u || cmd == 0x38u) { // GX_LOAD_INDX_A..D
            if (avail < 5u) { if (dl_depth == 0u) min_needed_bytes_ = 5u; return false; }
            const uint32_t word    = read_be32_buf(buf + cursor + 1u);
            const uint32_t idx     = (word >> 16) & 0xFFFFu;
            const uint32_t len_m1  = (word >> 12) & 0xFu;
            const uint16_t xf_addr = static_cast<uint16_t>(word & 0xFFFu);
            const uint32_t arr_id  = 12u + ((cmd - 0x20u) >> 3);
            cursor += 5u;
            if (arr_id < 16u && array_base_[arr_id] != 0u) {
                const uint32_t base_va = 0x80000000u | (array_base_[arr_id] & 0x01FFFFFFu);
                const uint32_t stride  = (array_stride_[arr_id] != 0u) ? array_stride_[arr_id] : ((len_m1 + 1u) * 4u);
                const uint32_t src_va  = base_va + idx * stride;
                for (uint32_t i = 0u; i <= len_m1; ++i) {
                    if (mem.is_valid_range(src_va + i * 4u, 4u)) {
                        handle_xf_reg(static_cast<uint16_t>(xf_addr + i), mem.read_u32(src_va + i * 4u));
                    }
                }
            }
            stats_.commands_parsed += 1ull;
            continue;
        }
        if (cmd == 0x40u) { // GX_CALL_DL
            if (avail < 9u) { if (dl_depth == 0u) min_needed_bytes_ = 9u; return false; }
            const uint32_t dl_phys = read_be32_buf(buf + cursor + 1u);
            const uint32_t dl_size = read_be32_buf(buf + cursor + 5u);
            cursor += 9u;
            stats_.commands_parsed += 1ull;
            if (dl_depth < 4u && dl_size > 0u && dl_size <= 0x400000u) {
                const uint32_t dl_off = dl_phys & 0x01FFFFFFu;
                const uint32_t dl_va  = 0x80000000u | dl_off;
                if (mem.is_valid_range(dl_va, dl_size)) {
                    const uint8_t* dl_ptr = mem.raw_ram() + dl_off;
                    stats_.display_list_calls += 1ull;
                    size_t dl_cur = 0u;
                    DisplayListVertexCache vertices;
                    (void)decode_buffer(dl_ptr, dl_size, dl_cur, mem, dl_depth + 1u, &vertices);
                }
            }
            continue;
        }
        if (cmd == 0x61u) { // GX_LOAD_BP_REG
            if (avail < 5u) { if (dl_depth == 0u) min_needed_bytes_ = 5u; return false; }
            const uint32_t word = read_be32_buf(buf + cursor + 1u);
            cursor += 5u;
            handle_bp_reg(static_cast<uint8_t>((word >> 24) & 0xFFu), word & 0x00FFFFFFu);
            stats_.commands_parsed += 1ull;
            continue;
        }
        if ((cmd & 0xC0u) == 0x80u) { // GX_DRAW_* (0x80..0xBF)
            if (avail < 3u) { if (dl_depth == 0u) min_needed_bytes_ = 3u; return false; }
            const uint8_t prim_type  = static_cast<uint8_t>(cmd & 0xF8u);
            const uint8_t vat_idx    = static_cast<uint8_t>(cmd & 0x07u);
            const uint16_t vtx_count = read_be16_buf(buf + cursor + 1u);
            const size_t vtx_stride  = compute_vertex_byte_size(vat_idx);
            const size_t payload_sz  = static_cast<size_t>(vtx_count) * vtx_stride;
            if (avail < 3u + payload_sz) { if (dl_depth == 0u) min_needed_bytes_ = 3u + payload_sz; return false; }
            // Consecutive 3D primitives of the same type in a display list
            // share all GX state. Decode once and restart topology at each header.
            std::array<uint16_t, 64> sizes;
            sizes[0] = vtx_count;
            size_t num_primitives = 1u, end = cursor + 3u + payload_sz;
            uint32_t vertices = vtx_count;
            if (cache && xf_proj_valid_ && xf_proj_type_ == 0u && vtx_count >= 4u && vtx_stride) {
                while (num_primitives < sizes.size() && len - end >= 3u && buf[end] == cmd) {
                    const uint16_t count = read_be16_buf(buf + end + 1u);
                    const size_t bytes = count * vtx_stride;
                    const uint32_t combined = vertices + count;
                    if (count < 4u || combined > UINT16_MAX || bytes > len - end - 3u ||
                        frame_.vertices.size() + combined > kHostMaxDynamicVertices - 4u ||
                        frame_.indices.size() + 3u * combined > kHostMaxDynamicIndices - 6u) break;
                    sizes[num_primitives++] = count;
                    vertices = combined;
                    end += 3u + bytes;
                }
            }
            decode_draw_primitive(prim_type, vat_idx, static_cast<uint16_t>(vertices), buf + cursor + 3u,
                                  vertices * vtx_stride, mem, cache, {sizes.data(), num_primitives});
            cursor = end;
            stats_.commands_parsed += num_primitives;
            continue;
        }

        // Unknown/padding byte: skip 1 byte to resync safely
        cursor += 1u;
        stats_.unknown_opcodes += 1ull;
    }
    return true;
}

void VjGxFifoDecoder::handle_cp_reg(uint8_t reg, uint32_t val) {
    if (reg == 0x30u) {
        cp_matidx_a_  = val;
        xf_mtx_idx_a_ = val;
    } else if (reg == 0x40u) {
        cp_matidx_b_  = val;
        xf_mtx_idx_b_ = val;
    } else if (reg >= 0x50u && reg <= 0x5Fu) {
        vcd_lo_ = val;
    } else if (reg >= 0x60u && reg <= 0x6Fu) {
        vcd_hi_ = val;
    } else if (reg >= 0x70u && reg <= 0x77u) {
        vat_a_[reg & 7u] = val;
    } else if (reg >= 0x80u && reg <= 0x87u) {
        vat_b_[reg & 7u] = val;
    } else if (reg >= 0x90u && reg <= 0x97u) {
        vat_c_[reg & 7u] = val;
    } else if (reg >= 0xA0u && reg <= 0xAFu) {
        array_base_[reg & 0xFu] = val;
    } else if (reg >= 0xB0u && reg <= 0xBFu) {
        array_stride_[reg & 0xFu] = val;
    }
}

void VjGxFifoDecoder::handle_xf_reg(uint16_t addr, uint32_t val) {
    if (addr < 0x0100u) {
        xf_pos_mtx_mem_[addr] = bits_to_f32(val);
        xf_pos_mtx_written_[addr / 4u] = true;
    } else if (addr >= 0x0400u && addr < 0x0460u) {
        const uint32_t off = static_cast<uint32_t>(addr - 0x0400u);
        xf_nrm_mtx_mem_[off] = bits_to_f32(val);
        xf_nrm_mtx_written_[off / 3u] = true;
    } else if (addr >= 0x0500u && addr < 0x0600u) {
        const uint32_t off = static_cast<uint32_t>(addr - 0x0500u);
        xf_dual_mtx_mem_[off] = bits_to_f32(val);
        xf_dual_mtx_written_[off / 4u] = true;
    } else if (addr >= 0x0600u && addr < 0x0680u) {
        const uint32_t li  = (addr - 0x0600u) >> 4u;
        const uint32_t reg = (addr - 0x0600u) & 0xFu;
        XfLight& l = xf_lights_[li];
        switch (reg) {
            case 3u:
                l.color[0] = static_cast<float>((val >> 24) & 0xFFu) / 255.0f;
                l.color[1] = static_cast<float>((val >> 16) & 0xFFu) / 255.0f;
                l.color[2] = static_cast<float>((val >> 8) & 0xFFu) / 255.0f;
                l.color[3] = static_cast<float>(val & 0xFFu) / 255.0f;
                break;
            case 4u: case 5u: case 6u:
                l.cos_att[reg - 4u] = bits_to_f32(val);
                break;
            case 7u: case 8u: case 9u:
                l.dist_att[reg - 7u] = bits_to_f32(val);
                break;
            case 10u: case 11u: case 12u:
                l.pos[reg - 10u] = bits_to_f32(val);
                break;
            case 13u: case 14u: case 15u:
                l.dir[reg - 13u] = bits_to_f32(val);
                break;
            default:
                break;
        }
    } else if (addr == 0x100Au || addr == 0x100Bu) {
        xf_amb_color_[addr - 0x100Au] = val;
    } else if (addr == 0x100Cu || addr == 0x100Du) {
        xf_mat_color_[addr - 0x100Cu] = val;
    } else if (addr >= 0x100Eu && addr <= 0x1011u) {
        xf_chan_ctrl_[addr - 0x100Eu] = val;
    } else if (addr == 0x1012u) {
        xf_dualtex_en_ = val & 1u;
    } else if (addr == 0x1018u) {
        xf_mtx_idx_a_ = val;
    } else if (addr == 0x1019u) {
        xf_mtx_idx_b_ = val;
    } else if (addr >= 0x101Au && addr <= 0x101Fu) {
        xf_vp_[addr - 0x101Au] = bits_to_f32(val);
        if (addr == 0x101Fu) xf_vp_valid_ = true;
    } else if (addr >= 0x1020u && addr <= 0x1025u) {
        xf_proj_[addr - 0x1020u] = bits_to_f32(val);
    } else if (addr == 0x1026u) {
        xf_proj_type_  = val & 1u;
        xf_proj_m32_   = (xf_proj_type_ == 0u) ? -1.0f : 0.0f;
        xf_proj_m33_   = (xf_proj_type_ == 0u) ?  0.0f : 1.0f;
        xf_proj_valid_ = true;
    } else if (addr >= 0x1040u && addr <= 0x1047u) {
        xf_texgen_[addr - 0x1040u] = val;
    } else if (addr >= 0x1050u && addr <= 0x1057u) {
        xf_dualtex_[addr - 0x1050u] = val;
    }
}

void VjGxFifoDecoder::handle_bp_reg(uint8_t reg, uint32_t val) {
    if (reg == 0x00u) { // GENMODE
        cull_mode_      = (val >> 14) & 3u;
        num_tev_stages_ = ((val >> 10) & 0xFu) + 1u;
    } else if (reg == 0x20u) { // SCISSOR_TL
        scissor_y0_    = static_cast<int32_t>(val & 0x7FFu) - 342;
        scissor_x0_    = static_cast<int32_t>((val >> 12) & 0x7FFu) - 342;
        scissor_valid_ = true;
    } else if (reg == 0x21u) { // SCISSOR_BR
        scissor_y1_    = static_cast<int32_t>(val & 0x7FFu) - 342;
        scissor_x1_    = static_cast<int32_t>((val >> 12) & 0x7FFu) - 342;
        scissor_valid_ = true;
    } else if (reg == 0x28u) { // TREF0 (stages 0 & 1)
        tev_texmap0_   = val & 7u;
        tev_texcoord0_ = (val >> 3) & 7u;
        tev_enable0_   = ((val >> 6) & 1u) != 0u;
        tev_texmap1_   = (val >> 12) & 7u;
        tev_texcoord1_ = (val >> 15) & 7u;
        tev_enable1_   = ((val >> 18) & 1u) != 0u;
        tev_order_set_ = true;
    } else if (reg >= 0x30u && reg <= 0x3Fu) { // SU_SSIZE / SU_TSIZE
        // Note: GXLoadTexObj is HLE'd, so native __GXSetSUTexRegs may emit sz=1 (val=0)
        // from stale guest shadow state. Let HLE GXSetTexCoordScaleManually own su_manual_enable_.
        const uint32_t coord = static_cast<uint32_t>(reg - 0x30u) >> 1;
        const uint16_t sz    = static_cast<uint16_t>((val & 0xFFFFu) + 1u);
        if (!su_manual_enable_[coord]) {
            if ((reg & 1u) == 0u) su_s_scale_[coord] = sz;
            else                  su_t_scale_[coord] = sz;
        }
    } else if (reg == 0x40u) { // ZMODE
        z_enable_ = (val & 1u) != 0u;
        z_func_   = (val >> 1) & 7u;
        z_write_  = ((val >> 4) & 1u) != 0u;
    } else if (reg == 0x41u) { // CMODE0 (Blend / ColorUpdate / AlphaUpdate / LogicOp / Subtract)
        blend_type_     = (val & 1u) ? 1u : 0u;
        blend_logic_en_ = ((val >> 1) & 1u) != 0u;
        color_update_   = ((val >> 3) & 1u) != 0u;
        alpha_update_   = ((val >> 4) & 1u) != 0u;
        blend_dst_      = (val >> 5) & 7u;
        blend_src_      = (val >> 8) & 7u;
        blend_subtract_ = ((val >> 11) & 1u) != 0u;
        blend_logic_op_ = (val >> 12) & 0xFu;
    } else if (reg == 0x43u) { // PE_CONTROL (ZCompLoc)
        z_comp_loc_     = ((val >> 6) & 1u) != 0u;
    } else if (reg == 0x49u) { // EFB copy src TL
        disp_copy_src_[0] = static_cast<uint16_t>(val & 0x3FFu);
        disp_copy_src_[1] = static_cast<uint16_t>((val >> 10) & 0x3FFu);
    } else if (reg == 0x4Au) { // EFB copy src WH
        disp_copy_src_[2] = static_cast<uint16_t>((val & 0x3FFu) + 1u);
        disp_copy_src_[3] = static_cast<uint16_t>(((val >> 10) & 0x3FFu) + 1u);
    } else if ((reg >= 0x80u && reg <= 0x83u) || (reg >= 0xA0u && reg <= 0xA3u)) { // TX_SETMODE0
        const uint32_t map_id = (reg >= 0xA0u) ? (4u + (reg - 0xA0u)) : (reg - 0x80u);
        tex_slots_[map_id].wrap_s = static_cast<uint8_t>(val & 3u);
        tex_slots_[map_id].wrap_t = static_cast<uint8_t>((val >> 2) & 3u);
    } else if ((reg >= 0x88u && reg <= 0x8Bu) || (reg >= 0xA8u && reg <= 0xABu)) { // TX_SETIMAGE0
        const uint32_t map_id = (reg >= 0xA8u) ? (4u + (reg - 0xA8u)) : (reg - 0x88u);
        tex_slots_[map_id].width  = static_cast<uint16_t>((val & 0x3FFu) + 1u);
        tex_slots_[map_id].height = static_cast<uint16_t>(((val >> 10) & 0x3FFu) + 1u);
        tex_slots_[map_id].format = (val >> 20) & 0xFu;
    } else if ((reg >= 0x94u && reg <= 0x97u) || (reg >= 0xB4u && reg <= 0xB7u)) { // TX_SETIMAGE3
        const uint32_t map_id = (reg >= 0xB4u) ? (4u + (reg - 0xB4u)) : (reg - 0x94u);
        tex_slots_[map_id].data_vaddr = 0x80000000u | ((val & 0x00FFFFFFu) << 5);
    } else if (reg >= 0xC0u && reg <= 0xC7u) { // TEV_COLOR_ENV_0..3 & TEV_ALPHA_ENV_0..3
        const uint32_t stg = (reg - 0xC0u) >> 1u;
        if ((reg & 1u) == 0u) {
            tev_color_envs_[stg] = val;
            if (stg == 0u) {
                tev_color_env0_ = val;
                tev_color_set_  = true;
            }
        } else {
            tev_alpha_envs_[stg] = val;
        }
    } else if (reg >= 0xE0u && reg <= 0xE7u) { // TEV_REGISTERL / H (CPREV..C2 or Konst K0..K3 via bit 23)
        const uint32_t idx = (reg - 0xE0u) >> 1;
        if ((val & 0x800000u) != 0u) { // Konst color register K0..K3 (unsigned 8-bit channels)
            if ((reg & 1u) == 0u) {
                konst_colors_[idx][0] = static_cast<float>(val & 0xFFu) / 255.0f;         // R
                konst_colors_[idx][3] = static_cast<float>((val >> 12) & 0xFFu) / 255.0f; // A
            } else {
                konst_colors_[idx][2] = static_cast<float>(val & 0xFFu) / 255.0f;         // B
                konst_colors_[idx][1] = static_cast<float>((val >> 12) & 0xFFu) / 255.0f; // G
            }
        } else { // Signed 11-bit TEV color register CPREV/C0/C1/C2
            if ((reg & 1u) == 0u) {
                tev_regs_[idx][0] = clamp_s11_norm(val & 0x7FFu);         // R
                tev_regs_[idx][3] = clamp_s11_norm((val >> 12) & 0x7FFu); // A
            } else {
                tev_regs_[idx][2] = clamp_s11_norm(val & 0x7FFu);         // B
                tev_regs_[idx][1] = clamp_s11_norm((val >> 12) & 0x7FFu); // G
            }
        }
    } else if (reg == 0xF3u) { // TEV_ALPHAFUNC (AlphaCompare)
        alpha_compare_.ref0  = static_cast<uint8_t>(val & 0xFFu);
        alpha_compare_.ref1  = static_cast<uint8_t>((val >> 8) & 0xFFu);
        alpha_compare_.comp0 = static_cast<uint8_t>((val >> 16) & 7u);
        alpha_compare_.comp1 = static_cast<uint8_t>((val >> 19) & 7u);
        alpha_compare_.op    = static_cast<uint8_t>((val >> 22) & 3u);
    } else if (reg == 0xF6u) { // TEV_KSEL_0 (stage 0 Konst RGB/Alpha selector)
        tev_ksel_c0_ = static_cast<uint8_t>((val >> 4) & 0x1Fu);
        tev_ksel_a0_ = static_cast<uint8_t>((val >> 9) & 0x1Fu);
    }
}

uint32_t VjGxFifoDecoder::component_byte_size(uint8_t fmt) noexcept {
    switch (fmt & 7u) {
        case 0u: // U8
        case 1u: return 1u; // S8
        case 2u: // U16
        case 3u: return 2u; // S16
        case 4u: return 4u; // F32
        default: return 4u;
    }
}

uint32_t VjGxFifoDecoder::color_byte_size(uint8_t fmt) noexcept {
    switch (fmt & 7u) {
        case 0u: return 2u; // RGB565
        case 1u: return 3u; // RGB888
        case 2u: return 4u; // RGBX8888
        case 3u: return 2u; // RGBA4444
        case 4u: return 3u; // RGBA6666
        case 5u: return 4u; // RGBA8888
        default: return 4u;
    }
}

VjGxFifoDecoder::VertexAttrSpec VjGxFifoDecoder::get_tex_vat(uint8_t vat_idx, uint32_t tex_idx) const noexcept {
    const uint32_t va = vat_a_[vat_idx & 7u];
    const uint32_t vb = vat_b_[vat_idx & 7u];
    const uint32_t vc = vat_c_[vat_idx & 7u];
    VertexAttrSpec s{};
    switch (tex_idx) {
        case 0u: s = {static_cast<uint8_t>((va >> 21) & 1u), static_cast<uint8_t>((va >> 22) & 7u), static_cast<uint8_t>((va >> 25) & 0x1Fu)}; break;
        case 1u: s = {static_cast<uint8_t>((vb >> 0) & 1u),  static_cast<uint8_t>((vb >> 1) & 7u),  static_cast<uint8_t>((vb >> 4) & 0x1Fu)}; break;
        case 2u: s = {static_cast<uint8_t>((vb >> 9) & 1u),  static_cast<uint8_t>((vb >> 10) & 7u), static_cast<uint8_t>((vb >> 13) & 0x1Fu)}; break;
        case 3u: s = {static_cast<uint8_t>((vb >> 18) & 1u), static_cast<uint8_t>((vb >> 19) & 7u), static_cast<uint8_t>((vb >> 22) & 0x1Fu)}; break;
        case 4u: s = {static_cast<uint8_t>((vb >> 27) & 1u), static_cast<uint8_t>((vb >> 28) & 7u), static_cast<uint8_t>(vc & 0x1Fu)}; break;
        case 5u: s = {static_cast<uint8_t>((vc >> 5) & 1u),  static_cast<uint8_t>((vc >> 6) & 7u),  static_cast<uint8_t>((vc >> 9) & 0x1Fu)}; break;
        case 6u: s = {static_cast<uint8_t>((vc >> 14) & 1u), static_cast<uint8_t>((vc >> 15) & 7u), static_cast<uint8_t>((vc >> 18) & 0x1Fu)}; break;
        case 7u: s = {static_cast<uint8_t>((vc >> 23) & 1u), static_cast<uint8_t>((vc >> 24) & 7u), static_cast<uint8_t>((vc >> 27) & 0x1Fu)}; break;
        default: break;
    }
    return s;
}

size_t VjGxFifoDecoder::compute_vertex_byte_size(uint8_t vat_idx) const noexcept {
    const uint32_t va = vat_a_[vat_idx & 7u];
    size_t sz = 0u;
    // Matrix indices (9 single bits: PMIDX + T0..T7MIDX)
    for (uint32_t bit = 0u; bit < 9u; ++bit) {
        if ((vcd_lo_ >> bit) & 1u) sz += 1u;
    }
    // POS
    const uint32_t pos_t = (vcd_lo_ >> 9) & 3u;
    if (pos_t == 1u) {
        const uint32_t cnt = (va & 1u) ? 3u : 2u;
        sz += cnt * component_byte_size(static_cast<uint8_t>((va >> 1) & 7u));
    } else if (pos_t == 2u) {
        sz += 1u;
    } else if (pos_t == 3u) {
        sz += 2u;
    }
    // NRM
    const uint32_t nrm_t   = (vcd_lo_ >> 11) & 3u;
    const bool nrm_nbt     = ((va >> 9) & 1u) != 0u;
    const bool nrm_idx3    = ((va >> 31) & 1u) != 0u;
    if (nrm_t == 1u) {
        const uint32_t elems = nrm_nbt ? 9u : 3u;
        sz += elems * component_byte_size(static_cast<uint8_t>((va >> 10) & 7u));
    } else if (nrm_t == 2u) {
        sz += (nrm_nbt && nrm_idx3) ? 3u : 1u;
    } else if (nrm_t == 3u) {
        sz += (nrm_nbt && nrm_idx3) ? 6u : 2u;
    }
    // CLR0 & CLR1
    for (uint32_t c = 0u; c < 2u; ++c) {
        const uint32_t ct = (vcd_lo_ >> (13u + c * 2u)) & 3u;
        if (ct == 1u) {
            const uint8_t cfmt = static_cast<uint8_t>((va >> (14u + c * 4u)) & 7u);
            sz += color_byte_size(cfmt);
        } else if (ct == 2u) {
            sz += 1u;
        } else if (ct == 3u) {
            sz += 2u;
        }
    }
    // TEX0..TEX7
    for (uint32_t t = 0u; t < 8u; ++t) {
        const uint32_t tt = (vcd_hi_ >> (t * 2u)) & 3u;
        if (tt == 1u) {
            const VertexAttrSpec ts = get_tex_vat(vat_idx, t);
            const uint32_t cnt = ts.cnt ? 2u : 1u;
            sz += cnt * component_byte_size(ts.fmt);
        } else if (tt == 2u) {
            sz += 1u;
        } else if (tt == 3u) {
            sz += 2u;
        }
    }
    return sz;
}

namespace {
constexpr float kInvPow2Table[32] = {
    1.0f,
    0.5f,
    0.25f,
    0.125f,
    0.0625f,
    0.03125f,
    0.015625f,
    0.0078125f,
    0.00390625f,
    0.001953125f,
    0.0009765625f,
    0.00048828125f,
    0.000244140625f,
    0.0001220703125f,
    6.103515625e-5f,
    3.0517578125e-5f,
    1.52587890625e-5f,
    7.62939453125e-6f,
    3.814697265625e-6f,
    1.9073486328125e-6f,
    9.5367431640625e-7f,
    4.76837158203125e-7f,
    2.384185791015625e-7f,
    1.1920928955078125e-7f,
    5.9604644775390625e-8f,
    2.98023223876953125e-8f,
    1.490116119384765625e-8f,
    7.450580596923828125e-9f,
    3.7252902984619140625e-9f,
    1.86264514923095703125e-9f,
    9.31322574615478515625e-10f,
    4.656612873077392578125e-10f,
};
} // namespace

float VjGxFifoDecoder::read_component_from_buf(const uint8_t* p, uint8_t fmt, uint8_t shft, bool byte_dequant) noexcept {
    const float scale = (fmt == 4u) ? 1.0f : kInvPow2Table[shft & 31u];
    switch (fmt & 7u) {
        case 0u: return static_cast<float>(p[0]) * (byte_dequant ? scale : 1.0f);
        case 1u: return static_cast<float>(static_cast<int8_t>(p[0])) * (byte_dequant ? scale : 1.0f);
        case 2u: return static_cast<float>(read_be16_buf(p)) * scale;
        case 3u: return static_cast<float>(static_cast<int16_t>(read_be16_buf(p))) * scale;
        case 4u: return bits_to_f32(read_be32_buf(p));
        default: return 0.0f;
    }
}

float VjGxFifoDecoder::read_component_from_mem(const Memory& mem, uint32_t va, uint8_t fmt, uint8_t shft, bool byte_dequant) noexcept {
    const uint32_t off = va - kGcRamBase;
    if (off <= kGcRamSize - 4u) {
        return read_component_from_buf(mem.raw_ram() + off, fmt, shft, byte_dequant);
    }
    const float scale = (fmt == 4u) ? 1.0f : kInvPow2Table[shft & 31u];
    switch (fmt & 7u) {
        case 0u: return static_cast<float>(mem.read_u8(va)) * (byte_dequant ? scale : 1.0f);
        case 1u: return static_cast<float>(mem.read_s8(va)) * (byte_dequant ? scale : 1.0f);
        case 2u: return static_cast<float>(mem.read_u16(va)) * scale;
        case 3u: return static_cast<float>(mem.read_s16(va)) * scale;
        case 4u: return mem.read_f32(va);
        default: return 0.0f;
    }
}

void VjGxFifoDecoder::decode_color_bytes(const uint8_t* p, uint8_t fmt, float out_rgba[4]) noexcept {
    switch (fmt & 7u) {
        case 0u: { // RGB565
            uint8_t c[4]{};
            decode_rgb565(read_be16_buf(p), c);
            for (int i = 0; i < 4; ++i) out_rgba[i] = static_cast<float>(c[i]) / 255.0f;
            break;
        }
        case 1u: // RGB888
            out_rgba[0] = static_cast<float>(p[0]) / 255.0f;
            out_rgba[1] = static_cast<float>(p[1]) / 255.0f;
            out_rgba[2] = static_cast<float>(p[2]) / 255.0f;
            out_rgba[3] = 1.0f;
            break;
        case 2u: // RGBX8888
            out_rgba[0] = static_cast<float>(p[0]) / 255.0f;
            out_rgba[1] = static_cast<float>(p[1]) / 255.0f;
            out_rgba[2] = static_cast<float>(p[2]) / 255.0f;
            out_rgba[3] = 1.0f;
            break;
        case 3u: { // RGBA4444
            const uint16_t raw = read_be16_buf(p);
            out_rgba[0] = static_cast<float>(expand_4_to_8((raw >> 12) & 0xFu)) / 255.0f;
            out_rgba[1] = static_cast<float>(expand_4_to_8((raw >> 8) & 0xFu)) / 255.0f;
            out_rgba[2] = static_cast<float>(expand_4_to_8((raw >> 4) & 0xFu)) / 255.0f;
            out_rgba[3] = static_cast<float>(expand_4_to_8(raw & 0xFu)) / 255.0f;
            break;
        }
        case 4u: { // RGBA6666
            const uint32_t raw = (static_cast<uint32_t>(p[0]) << 16) | (static_cast<uint32_t>(p[1]) << 8) | p[2];
            out_rgba[0] = static_cast<float>(expand_6_to_8((raw >> 18) & 0x3Fu)) / 255.0f;
            out_rgba[1] = static_cast<float>(expand_6_to_8((raw >> 12) & 0x3Fu)) / 255.0f;
            out_rgba[2] = static_cast<float>(expand_6_to_8((raw >> 6) & 0x3Fu)) / 255.0f;
            out_rgba[3] = static_cast<float>(expand_6_to_8(raw & 0x3Fu)) / 255.0f;
            break;
        }
        case 5u: // RGBA8888
        default:
            out_rgba[0] = static_cast<float>(p[0]) / 255.0f;
            out_rgba[1] = static_cast<float>(p[1]) / 255.0f;
            out_rgba[2] = static_cast<float>(p[2]) / 255.0f;
            out_rgba[3] = static_cast<float>(p[3]) / 255.0f;
            break;
    }
}

void VjGxFifoDecoder::decode_color_mem(const Memory& mem, uint32_t va, uint8_t fmt, float out_rgba[4]) noexcept {
    const uint32_t sz = color_byte_size(fmt);
    const uint32_t off = va - kGcRamBase;
    if (off <= kGcRamSize - sz) {
        decode_color_bytes(mem.raw_ram() + off, fmt, out_rgba);
        return;
    }
    uint8_t tmp[4]{255u, 255u, 255u, 255u};
    if (mem.is_valid_range(va, sz)) {
        for (uint32_t i = 0u; i < sz; ++i) tmp[i] = mem.read_u8(va + i);
    }
    decode_color_bytes(tmp, fmt, out_rgba);
}

void VjGxFifoDecoder::set_target_aspect_ratio(float aspect) noexcept {
    if (std::isfinite(aspect) && aspect >= 0.5f && aspect <= 4.0f) {
        target_aspect_ = aspect;
    } else {
        target_aspect_ = vj::kBase43AspectRatio;
    }
}

void VjGxFifoDecoder::set_raw_projection_mtx44(const float mtx[4][4], uint32_t proj_type) noexcept {
    xf_proj_type_ = proj_type & 1u;
    if (xf_proj_type_ == 0u) {
        xf_proj_[0] = mtx[0][0];
        xf_proj_[1] = mtx[0][2];
        xf_proj_[2] = mtx[1][1];
        xf_proj_[3] = mtx[1][2];
        xf_proj_[4] = mtx[2][2];
        xf_proj_[5] = mtx[2][3];
        xf_proj_m32_ = mtx[3][2];
        xf_proj_m33_ = mtx[3][3];
    } else {
        xf_proj_[0] = mtx[0][0];
        xf_proj_[1] = mtx[0][3];
        xf_proj_[2] = mtx[1][1];
        xf_proj_[3] = mtx[1][3];
        xf_proj_[4] = mtx[2][2];
        xf_proj_[5] = mtx[2][3];
        xf_proj_m32_ = mtx[3][2];
        xf_proj_m33_ = mtx[3][3];
    }
    xf_proj_valid_ = true;
}

GxProjectionAnalysis VjGxFifoDecoder::classify_projection_matrix(
    const float mtx[4][4],
    uint32_t proj_type,
    float target_aspect,
    vj::PresentationSurfaceKind surface,
    bool is_square_small_viewport
) noexcept {
    GxProjectionAnalysis res{};
    res.proj_type = proj_type & 1u;
    if (res.proj_type != 0u) {
        res.kind = GxProjectionClass::Ortho2DUI;
        return res;
    }

    const float m00 = mtx[0][0];
    const float m02 = mtx[0][2];
    const float m11 = mtx[1][1];
    const float m12 = mtx[1][2];
    const float m22 = mtx[2][2];
    const float m23 = mtx[2][3];
    const float m32 = mtx[3][2];
    const float m33 = mtx[3][3];

    if (!std::isfinite(m00) || !std::isfinite(m11) || !std::isfinite(m22) ||
        !std::isfinite(m23) || !std::isfinite(m32) || !std::isfinite(m33)) {
        res.kind = GxProjectionClass::Unknown;
        return res;
    }

    // Strict GameCube GX perspective check: p[3][2] == -1.0f within tight precision and p[3][3] == 0.0f
    if (std::fabs(m32 + 1.0f) > 1e-3f || std::fabs(m33) > 1e-3f) {
        res.kind = GxProjectionClass::Unknown;
        return res;
    }
    if (std::fabs(m00) < 1e-4f || std::fabs(m11) < 1e-4f) {
        res.kind = GxProjectionClass::Unknown;
        return res;
    }

    // Reject mirrored/reflection matrices (negative axis scale or heavy off-axis reflection skew)
    if (m00 < 0.0f || m11 < 0.0f || std::fabs(m02) > 0.25f || std::fabs(m12) > 0.25f) {
        res.kind = GxProjectionClass::ReflectionOrMirrored;
        return res;
    }

    constexpr float kRadToDeg = 180.0f / 3.14159265358979323846f;
    res.fovy_deg        = 2.0f * std::atan(1.0f / m11) * kRadToDeg;
    res.inferred_aspect = m11 / m00;

    // Extract near/far clip planes from GX NDC Z: m22 = -n/(f-n), m23 = -(f*n)/(f-n)
    if (m22 < -1e-7f && m23 < -1e-7f) {
        res.far_z  = m23 / m22;
        res.near_z = m23 / (m22 - 1.0f);
    }

    // Protect 1:1 square shadow maps / projected light frustums (C_MTXLightPerspective) & tiny offscreen render targets
    if (res.inferred_aspect <= 1.08f || is_square_small_viewport) {
        res.kind = GxProjectionClass::ShadowOrLightMap;
        return res;
    }

    // Protect pre-rendered FMV movies and fixed 4:3 cards per DEC-022
    if (surface == vj::PresentationSurfaceKind::PrerenderedFmvMovie ||
        surface == vj::PresentationSurfaceKind::FixedAspectCard2D) {
        res.kind = GxProjectionClass::FmvOrFixedCard;
        return res;
    }

    // Reject physically implausible FOVs or inverted clip planes
    if (res.fovy_deg < 10.0f || res.fovy_deg > 120.0f) {
        res.kind = GxProjectionClass::Unknown;
        return res;
    }
    if (res.far_z > 0.0f && (res.near_z <= 0.0f || res.far_z <= res.near_z)) {
        res.kind = GxProjectionClass::Unknown;
        return res;
    }

    // Anti-double-widening guard when Card 1 hot-patch already produced target_aspect
    if (target_aspect > vj::kBase43AspectRatio + 0.001f &&
        std::fabs(res.inferred_aspect - target_aspect) <= 0.03f) {
        res.kind = GxProjectionClass::AlreadyWidened3D;
        return res;
    }

    // Main 3D gameplay / realtime cutscene camera (4:3 = 1.3333 or native 512x448 PAR = 1.1429)
    if (res.inferred_aspect >= 1.10f && res.inferred_aspect <= 1.55f) {
        res.kind = GxProjectionClass::MainCamera3D;
        res.eligible_widen = (target_aspect > vj::kBase43AspectRatio + 0.001f);
        return res;
    }

    res.kind = GxProjectionClass::Unknown;
    return res;
}

bool VjGxFifoDecoder::build_projection_matrix(
    float out_mtx[4][4],
    uint32_t& out_type,
    GxProjectionAnalysis* out_analysis
) const noexcept {
    if (!xf_proj_valid_) {
        set_default_ortho_512x448(out_mtx);
        out_type = 1u;
        if (out_analysis) {
            GxProjectionAnalysis a{};
            a.kind = GxProjectionClass::Ortho2DUI;
            a.proj_type = 1u;
            *out_analysis = a;
        }
        return false;
    }
    std::memset(out_mtx, 0, sizeof(float) * 16u);
    out_type = xf_proj_type_ & 1u;
    if (out_type == 0u) {
        // Flipper Perspective: [p0, 0, p1, 0; 0, p2, p3, 0; 0, 0, p4, p5; 0, 0, m32, m33]
        out_mtx[0][0] = xf_proj_[0];
        out_mtx[0][2] = xf_proj_[1];
        out_mtx[1][1] = xf_proj_[2];
        out_mtx[1][2] = xf_proj_[3];
        out_mtx[2][2] = xf_proj_[4];
        out_mtx[2][3] = xf_proj_[5];
        out_mtx[3][2] = xf_proj_m32_;
        out_mtx[3][3] = xf_proj_m33_;

        const bool small_square_vp =
            xf_vp_valid_ &&
            std::fabs(std::fabs(xf_vp_[0]) - std::fabs(xf_vp_[1])) < 1.0f &&
            (std::fabs(xf_vp_[0]) * 2.0f) <= 256.5f;

        GxProjectionAnalysis analysis = classify_projection_matrix(
            out_mtx, out_type, target_aspect_, presentation_surface_, small_square_vp);

        if (auto_widen_custom_3d_proj_ && analysis.eligible_widen) {
            const float base_for_scale =
                (std::fabs(analysis.inferred_aspect - vj::kBase43AspectRatio) <= 0.15f)
                    ? analysis.inferred_aspect
                    : vj::kBase43AspectRatio;
            const float h_scale = base_for_scale / target_aspect_;
            out_mtx[0][0] *= h_scale;
            out_mtx[0][2] *= h_scale;
            analysis.widened = true;
            if (out_analysis) *out_analysis = analysis;
            return true;
        }
        if (out_analysis) *out_analysis = analysis;
        return false;
    }
    // Flipper Orthographic: [p0, 0, 0, p1; 0, p2, 0, p3; 0, 0, p4, p5; 0, 0, 0, 1]
    out_mtx[0][0] = xf_proj_[0];
    out_mtx[0][3] = xf_proj_[1];
    out_mtx[1][1] = xf_proj_[2];
    out_mtx[1][3] = xf_proj_[3];
    out_mtx[2][2] = xf_proj_[4];
    out_mtx[2][3] = xf_proj_[5];
    out_mtx[3][3] = 1.0f;
    if (out_analysis) {
        GxProjectionAnalysis a{};
        a.kind = GxProjectionClass::Ortho2DUI;
        a.proj_type = 1u;
        *out_analysis = a;
    }
    return false;
}

void VjGxFifoDecoder::resolve_konst_color(uint8_t kcsel, uint8_t kasel, float out_rgba[4]) const noexcept {
    if (kcsel <= 7u) {
        const float f = static_cast<float>(8u - kcsel) / 8.0f;
        out_rgba[0] = f;
        out_rgba[1] = f;
        out_rgba[2] = f;
    } else if (kcsel >= 12u && kcsel <= 15u) {
        const uint32_t slot = static_cast<uint32_t>(kcsel - 12u);
        out_rgba[0] = konst_colors_[slot][0];
        out_rgba[1] = konst_colors_[slot][1];
        out_rgba[2] = konst_colors_[slot][2];
    } else if (kcsel >= 16u && kcsel <= 31u) {
        const uint32_t slot = static_cast<uint32_t>(kcsel & 3u);
        const uint32_t ch   = static_cast<uint32_t>((kcsel - 16u) >> 2u);
        const float v = konst_colors_[slot][ch];
        out_rgba[0] = v;
        out_rgba[1] = v;
        out_rgba[2] = v;
    } else {
        out_rgba[0] = konst_colors_[0][0];
        out_rgba[1] = konst_colors_[0][1];
        out_rgba[2] = konst_colors_[0][2];
    }

    if (kasel <= 7u) {
        out_rgba[3] = static_cast<float>(8u - kasel) / 8.0f;
    } else if (kasel >= 16u && kasel <= 31u) {
        const uint32_t slot = static_cast<uint32_t>(kasel & 3u);
        const uint32_t ch   = static_cast<uint32_t>((kasel - 16u) >> 2u);
        out_rgba[3] = konst_colors_[slot][ch];
    } else {
        out_rgba[3] = konst_colors_[0][3];
    }
}

void VjGxFifoDecoder::resolve_tev_mode(
    uint32_t& out_mode,
    float out_tev_color[4],
    float& out_scale,
    bool& out_has_tex0) const noexcept {
    out_tev_color[0] = tev_regs_[1][0];
    out_tev_color[1] = tev_regs_[1][1];
    out_tev_color[2] = tev_regs_[1][2];
    out_tev_color[3] = tev_regs_[1][3];
    out_scale        = 1.0f;

    const vj::GXBoundTexture& t0 = tex_slots_[tev_texmap0_ & 7u];
    const bool tex0_bound = (t0.width > 0u && t0.height > 0u && t0.data_vaddr != 0u);
    out_has_tex0 = tev_order_set_ ? (tev_enable0_ && tex0_bound) : tex0_bound;

    if (!tev_color_set_) {
        out_mode = out_has_tex0 ? 0u : 4u;
        return;
    }

    const uint32_t a = tev_color_env0_ & 0xFu;
    const uint32_t b = (tev_color_env0_ >> 4) & 0xFu;
    const uint32_t c = (tev_color_env0_ >> 8) & 0xFu;
    const uint32_t d = (tev_color_env0_ >> 12) & 0xFu;
    const uint32_t sc = (tev_color_env0_ >> 20) & 3u;
    if (sc == 1u) out_scale = 2.0f;
    else if (sc == 2u) out_scale = 4.0f;
    else if (sc == 3u) out_scale = 0.5f;

    auto is_tex = [](uint32_t x) noexcept { return x == 8u || x == 9u; };
    auto is_ras = [](uint32_t x) noexcept { return x == 10u || x == 11u; };
    auto is_reg = [](uint32_t x) noexcept { return x == 0u || x == 2u || x == 4u || x == 6u; };
    auto copy_reg = [&](uint32_t x) {
        const uint32_t ridx = (x >> 1) & 3u;
        for (int k = 0; k < 4; ++k) out_tev_color[k] = tev_regs_[ridx][k];
    };

    if (a == 15u && b == 15u && c == 15u) {
        if (is_tex(d) && out_has_tex0) { out_mode = 3u; return; } // Replace
        if (is_ras(d)) { out_has_tex0 = false; out_mode = 4u; return; } // PassClr
        if (is_reg(d)) { copy_reg(d); out_has_tex0 = false; out_mode = 7u; return; } // Solid TEV reg
    }
    if (b == 15u && c == 15u && d == 15u) {
        if (is_tex(a) && out_has_tex0) { out_mode = 3u; return; } // Replace via d+(1-0)*a+0
        if (is_ras(a)) { out_has_tex0 = false; out_mode = 4u; return; }
        if (is_reg(a)) { copy_reg(a); out_has_tex0 = false; out_mode = 7u; return; }
    }
    if (out_has_tex0) {
        if (is_ras(a) && b == 8u && c == 9u && d == 15u) { out_mode = 1u; return; } // Decal
        if (is_ras(a) && b == 12u && is_tex(c) && d == 15u) { out_mode = 2u; return; } // Blend
        if (a == 15u && ((is_tex(b) && is_reg(c)) || (is_reg(b) && is_tex(c))) && d == 15u) {
            copy_reg(is_reg(b) ? b : c);
            out_mode = 5u; // texColor * uTevColor0
            return;
        }
        if (is_ras(a) && is_reg(b) && is_tex(c) && d == 15u) {
            copy_reg(b);
            out_mode = 6u;
            return;
        }
        if (is_reg(a) && is_reg(b) && is_tex(c) && d == 15u) {
            copy_reg(b);
            out_mode = 5u;
            return;
        }
        if (a == 15u && ((is_tex(b) && c == 12u) || (b == 12u && is_tex(c))) && d == 15u) {
            out_mode = 3u;
            return;
        }
        out_mode = 0u; // Modulate (texColor * vertex color0)
    } else {
        if (is_reg(b) || is_reg(c) || is_reg(d)) {
            if (is_reg(d)) copy_reg(d);
            else if (is_reg(b)) copy_reg(b);
            else copy_reg(c);
            out_mode = 7u;
        } else {
            out_mode = 4u;
        }
    }
}

void VjGxFifoDecoder::decode_draw_primitive(
    uint8_t prim_type,
    uint8_t vat_idx,
    uint16_t vtx_count,
    const uint8_t* vtx_data,
    size_t vtx_bytes,
    const Memory& mem, DisplayListVertexCache* cache, std::span<const uint16_t> primitive_sizes) {
    if (vtx_count == 0u || vtx_bytes == 0u) return;
    stats_.total_draw_calls += primitive_sizes.size();
    stats_.total_vertices   += static_cast<uint64_t>(vtx_count);

    // Non-area primitives are consumed cleanly for stream sync without emitting triangles
    if (prim_type != vj::GX_QUADS &&
        prim_type != vj::GX_TRIANGLES &&
        prim_type != vj::GX_TRIANGLESTRIP &&
        prim_type != vj::GX_TRIANGLEFAN) {
        return;
    }

    const uint32_t va       = vat_a_[vat_idx & 7u];
    const bool byte_dequant = ((va >> 30) & 1u) != 0u;
    const uint32_t pos_t    = (vcd_lo_ >> 9) & 3u;
    const uint32_t nrm_t    = (vcd_lo_ >> 11) & 3u;
    const uint32_t clr0_t   = (vcd_lo_ >> 13) & 3u;
    const uint32_t clr1_t   = (vcd_lo_ >> 15) & 3u;
    const bool pos_xyz      = (va & 1u) != 0u;
    const uint8_t pos_fmt   = static_cast<uint8_t>((va >> 1) & 7u);
    const uint8_t pos_shft  = static_cast<uint8_t>((va >> 4) & 0x1Fu);
    const bool nrm_nbt      = ((va >> 9) & 1u) != 0u;
    const uint8_t nrm_fmt   = static_cast<uint8_t>((va >> 10) & 7u);
    const uint8_t clr0_fmt  = static_cast<uint8_t>((va >> 14) & 7u);
    const uint8_t clr1_fmt  = static_cast<uint8_t>((va >> 18) & 7u);
    const bool nrm_idx3     = ((va >> 31) & 1u) != 0u;

    const auto make_array = [&](uint32_t slot, uint32_t width) {
        const uint32_t stride = array_stride_[slot] != 0u ? array_stride_[slot] : width;
        if (array_base_[slot] == 0u) return IndexedVertexArray{0u, stride, nullptr, 0u};
        const uint32_t base_off = array_base_[slot] & 0x01FFFFFFu;
        const uint32_t base_va = kGcRamBase | base_off;
        if (base_off > kGcRamSize - width) return IndexedVertexArray{base_va, stride, nullptr, 0u};
        return IndexedVertexArray{base_va, stride, mem.raw_ram() + base_off, kGcRamSize - width - base_off};
    };
    const uint32_t pos_csz = component_byte_size(pos_fmt);
    const uint32_t nrm_csz = component_byte_size(nrm_fmt);
    const uint32_t pos_bytes = (pos_xyz ? 3u : 2u) * pos_csz;
    const uint32_t clr0_bytes = color_byte_size(clr0_fmt);
    const uint32_t clr1_bytes = clr1_t == 1u ? color_byte_size(clr1_fmt) : (clr1_t == 3u ? 2u : (clr1_t == 2u ? 1u : 0u));
    const auto pos_array = make_array(0u, pos_bytes);
    const auto nrm_array = make_array(1u, 3u * nrm_csz);
    const auto clr0_array = make_array(2u, clr0_bytes);
    const uint8_t nrm_shift = nrm_fmt == 1u ? 6u : (nrm_fmt == 3u ? 14u : 0u);
    const uint32_t nrm_index_bytes = (nrm_t == 2u ? 1u : 2u) * ((nrm_nbt && nrm_idx3) ? 3u : 1u);
    const uint32_t nrm_bytes = (nrm_nbt ? 9u : 3u) * nrm_csz;

    const auto pos_matrix = [&](uint32_t index) -> const float* {
        return index < 60u && xf_pos_mtx_written_[index]
            ? xf_pos_mtx_mem_.data() + index * 4u : nullptr;
    };
    const auto nrm_matrix = [&](uint32_t index) -> const float* {
        const uint32_t base = index * 3u;
        return index < xf_nrm_mtx_written_.size() &&
               base + 8u < xf_nrm_mtx_mem_.size() && xf_nrm_mtx_written_[index]
            ? xf_nrm_mtx_mem_.data() + base : nullptr;
    };
    const bool has_pmidx = (vcd_lo_ & 1u) != 0u;
    const uint32_t tex_mtx_mask = (vcd_lo_ >> 1) & 0xFFu;
    const bool has_tex_mtx_idx = tex_mtx_mask != 0u;
    const uint32_t mtx_prefix_bytes = static_cast<uint32_t>(has_pmidx) + static_cast<uint32_t>(std::popcount(tex_mtx_mask));
    const uint32_t default_pos_mtx_idx = xf_mtx_idx_a_ & 0x3Fu;
    const float* const default_pos_mtx_ptr = pos_matrix(default_pos_mtx_idx);
    const float* const default_nrm_mtx_ptr = nrm_matrix(default_pos_mtx_idx);

    const uint32_t cc_rgb   = xf_chan_ctrl_[0];
    const uint32_t cc_alpha = xf_chan_ctrl_[2];
    const uint32_t mc = xf_mat_color_[0];
    const uint32_t ac = xf_amb_color_[0];
    const float mat_reg[4]{
        static_cast<float>((mc >> 24) & 0xFFu) / 255.0f,
        static_cast<float>((mc >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((mc >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(mc & 0xFFu) / 255.0f
    };
    const float amb_reg[4]{
        static_cast<float>((ac >> 24) & 0xFFu) / 255.0f,
        static_cast<float>((ac >> 16) & 0xFFu) / 255.0f,
        static_cast<float>((ac >> 8) & 0xFFu) / 255.0f,
        static_cast<float>(ac & 0xFFu) / 255.0f
    };

    const bool light_rgb = ((cc_rgb & 2u) != 0u);
    const bool mat_src_rgb = ((cc_rgb & 1u) != 0u) || (!light_rgb && clr0_t != 0u);
    const bool amb_src_rgb = (cc_rgb & (1u << 6)) != 0u;
    const uint32_t lmask = ((cc_rgb >> 2) & 0xFu) | (((cc_rgb >> 11) & 0xFu) << 4u);
    const uint32_t diff_fn = (cc_rgb >> 7) & 3u;
    const bool attn_en = (cc_rgb & (1u << 9)) != 0u;
    const bool attn_spot = (cc_rgb & (1u << 10)) != 0u;
    const bool light_a = (cc_alpha & 2u) != 0u;
    const bool mat_src_a = ((cc_alpha & 1u) != 0u) || (!light_a && clr0_t != 0u);
    const bool amb_src_a = (cc_alpha & (1u << 6)) != 0u;
    const uint32_t amask = ((cc_alpha >> 2) & 0xFu) | (((cc_alpha >> 11) & 0xFu) << 4u);
    const auto active_lights = [&](uint32_t mask) {
        std::array<const XfLight*, 8> lights{};
        size_t count = 0u;
        while (mask != 0u) {
            lights[count++] = &xf_lights_[static_cast<size_t>(std::countr_zero(mask))];
            mask &= mask - 1u;
        }
        return lights;
    };
    const auto rgb_lights = active_lights(light_rgb ? lmask : 0u);
    const auto alpha_lights = active_lights(light_a ? amask : 0u);
    const size_t rgb_light_count = light_rgb ? static_cast<size_t>(std::popcount(lmask)) : 0u;
    const size_t alpha_light_count = light_a ? static_cast<size_t>(std::popcount(amask)) : 0u;

    // With CLR0 disabled, retain the XF material-color fallback for the vertex source.
    const float white[4]{1.0f, 1.0f, 1.0f, 1.0f};
    const float* const default_color = clr0_t == 0u && (cc_rgb & 1u) == 0u ? mat_reg : white;

    uint32_t tev_mode = 0u;
    float tev_color[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float tev_scale = 1.0f;
    bool has_tex0 = false;
    resolve_tev_mode(tev_mode, tev_color, tev_scale, has_tex0);

    const uint32_t tex0_map   = tev_texmap0_ & 7u;
    const uint32_t tex0_coord = tev_texcoord0_ & 7u;
    const vj::GXBoundTexture& bound_tex0 = tex_slots_[tex0_map];

    const uint32_t base_v = static_cast<uint32_t>(frame_.vertices.size());
    const uint32_t base_i = static_cast<uint32_t>(frame_.indices.size());
    const size_t vertex_stride = vtx_bytes / vtx_count;

    struct TexAttr {
        VertexAttrSpec spec;
        uint32_t type;
        uint32_t component_size;
        uint32_t offset;
        IndexedVertexArray array;
    };
    TexAttr selected_tex{};
    const uint32_t max_enabled_tex = (static_cast<uint32_t>(std::bit_width(vcd_hi_ & 0xFFFFu)) + 1u) / 2u;
    uint32_t tex_bytes = 0u;
    for (uint32_t t = 0u; t < max_enabled_tex && t <= tex0_coord; ++t) {
        const uint32_t type = (vcd_hi_ >> (t * 2u)) & 3u;
        if (type == 0u) continue;
        const VertexAttrSpec spec = get_tex_vat(vat_idx, t);
        const uint32_t csz = component_byte_size(spec.fmt);
        const uint32_t width = (spec.cnt ? 2u : 1u) * csz;
        if (t == tex0_coord) selected_tex = {spec, type, csz, tex_bytes, make_array(4u + t, width)};
        tex_bytes += type == 1u ? width : type - 1u;
    }
    // The emitted vertex contains only the first TEV stage's selected coordinate.
    const uint32_t tg = xf_texgen_[tex0_coord];
    const bool use_tex_mtx = ((tg >> 4) & 7u) == 0u;
    const bool is_stq = (tg & 2u) != 0u;
    const uint32_t default_tex_mtx_idx = (tex0_coord < 4u
        ? xf_mtx_idx_a_ >> ((tex0_coord + 1u) * 6u)
        : xf_mtx_idx_b_ >> ((tex0_coord - 4u) * 6u)) & 0x3Fu;
    const bool has_selected_tex_mtx = has_tex_mtx_idx && (tex_mtx_mask & (1u << tex0_coord)) != 0u;
    const uint32_t tex_mtx_offset = static_cast<uint32_t>(has_pmidx) +
        static_cast<uint32_t>(std::popcount(tex_mtx_mask & ((1u << tex0_coord) - 1u)));
    const float* const default_tex_mtx_ptr = use_tex_mtx ? pos_matrix(default_tex_mtx_idx) : nullptr;
    const uint32_t dual_idx = xf_dualtex_[tex0_coord] & 0x3Fu;
    const uint32_t dual_base = dual_idx * 4u;
    const float* const dual_mtx_ptr = xf_dualtex_en_ != 0u && dual_idx < 60u &&
        dual_base + 7u < xf_dual_mtx_mem_.size() && xf_dual_mtx_written_[dual_idx]
        ? xf_dual_mtx_mem_.data() + dual_base : nullptr;
    const bool scale_uv = has_tex0 && (su_manual_enable_[tex0_coord] || su_bp_written_[tex0_coord]) &&
        bound_tex0.width > 0u && bound_tex0.height > 0u;
    const float scale_s = static_cast<float>(su_s_scale_[tex0_coord]);
    const float scale_t = static_cast<float>(su_t_scale_[tex0_coord]);
    const float tex_width = static_cast<float>(bound_tex0.width);
    const float tex_height = static_cast<float>(bound_tex0.height);

    frame_.vertices.resize(frame_.vertices.size() + vtx_count);
    vj::GXVertex* dst_vtx = frame_.vertices.data() + base_v;
    if (cache && cache->vat != vat_idx) {
        cache->entries.fill({});
        cache->vat = vat_idx;
    }
    const bool reuse_vertices = cache && pos_t >= 2u && vertex_stride >= 4u;
    const uint8_t* vertex = vtx_data;
    size_t next_header = primitive_sizes[0], part = 0u;
    for (uint32_t vi = 0u; vi < vtx_count; ++vi, ++dst_vtx, vertex += vertex_stride) {
        if (vi == next_header) {
            vertex += 3u;
            next_header += primitive_sizes[++part];
        }
        vj::GXVertex& vtx = *dst_vtx;
        if (reuse_vertices) {
            const uint32_t first = read_be32_buf(vertex);
            const uint32_t last = read_be32_buf(vertex + vertex_stride - 4u);
            const uint32_t hash = (first * 0x9e3779b1u) ^ (last * 0x85ebca6bu);
            auto& entry = cache->entries[hash >> 25];
            if (entry.key && std::memcmp(entry.key, vertex, vertex_stride) == 0) {
                vtx = frame_.vertices[entry.vertex];
                continue;
            }
            entry = {vertex, base_v + vi};
        }
        const uint32_t pos_mtx_idx = has_pmidx ? vertex[0] & 0x3Fu : default_pos_mtx_idx;
        const float* const pm = has_pmidx ? pos_matrix(pos_mtx_idx) : default_pos_mtx_ptr;
        const uint8_t* attr = vertex + mtx_prefix_bytes;

        // POS
        float px = 0.0f, py = 0.0f, pz = 0.0f;
        if (pos_t == 1u) {
            px = read_component_from_buf(attr, pos_fmt, pos_shft, byte_dequant);
            py = read_component_from_buf(attr + pos_csz, pos_fmt, pos_shft, byte_dequant);
            if (pos_xyz) pz = read_component_from_buf(attr + 2u * pos_csz, pos_fmt, pos_shft, byte_dequant);
            attr += pos_bytes;
        } else if (pos_t >= 2u) {
            const uint32_t idx = pos_t == 2u ? *attr : read_be16_buf(attr);
            attr += pos_t - 1u;
            if (pos_array.base_va != 0u) {
                const uint32_t offset = idx * pos_array.stride;
                if (const uint8_t* p = pos_array.element(offset)) {
                    px = read_component_from_buf(p, pos_fmt, pos_shft, byte_dequant);
                    py = read_component_from_buf(p + pos_csz, pos_fmt, pos_shft, byte_dequant);
                    if (pos_xyz) pz = read_component_from_buf(p + 2u * pos_csz, pos_fmt, pos_shft, byte_dequant);
                } else {
                    const uint32_t addr = pos_array.base_va + offset;
                    px = read_component_from_mem(mem, addr, pos_fmt, pos_shft, byte_dequant);
                    py = read_component_from_mem(mem, addr + pos_csz, pos_fmt, pos_shft, byte_dequant);
                    if (pos_xyz) pz = read_component_from_mem(mem, addr + 2u * pos_csz, pos_fmt, pos_shft, byte_dequant);
                }
            }
        }

        if (pm) {
            vtx.pos[0] = pm[0] * px + pm[1] * py + pm[2] * pz + pm[3];
            vtx.pos[1] = pm[4] * px + pm[5] * py + pm[6] * pz + pm[7];
            vtx.pos[2] = pm[8] * px + pm[9] * py + pm[10] * pz + pm[11];
        } else {
            vtx.pos[0] = px;
            vtx.pos[1] = py;
            vtx.pos[2] = pz;
        }

        // NRM
        if (nrm_t == 1u) {
            vtx.nrm[0] = read_component_from_buf(attr, nrm_fmt, nrm_shift, true);
            vtx.nrm[1] = read_component_from_buf(attr + nrm_csz, nrm_fmt, nrm_shift, true);
            vtx.nrm[2] = read_component_from_buf(attr + 2u * nrm_csz, nrm_fmt, nrm_shift, true);
            attr += nrm_bytes;
        } else if (nrm_t >= 2u) {
            const uint32_t idx = nrm_t == 2u ? *attr : read_be16_buf(attr);
            attr += nrm_index_bytes;
            if (nrm_array.base_va != 0u) {
                const uint32_t offset = idx * nrm_array.stride;
                if (const uint8_t* p = nrm_array.element(offset)) {
                    vtx.nrm[0] = read_component_from_buf(p, nrm_fmt, nrm_shift, true);
                    vtx.nrm[1] = read_component_from_buf(p + nrm_csz, nrm_fmt, nrm_shift, true);
                    vtx.nrm[2] = read_component_from_buf(p + 2u * nrm_csz, nrm_fmt, nrm_shift, true);
                } else {
                    const uint32_t addr = nrm_array.base_va + offset;
                    vtx.nrm[0] = read_component_from_mem(mem, addr, nrm_fmt, nrm_shift, true);
                    vtx.nrm[1] = read_component_from_mem(mem, addr + nrm_csz, nrm_fmt, nrm_shift, true);
                    vtx.nrm[2] = read_component_from_mem(mem, addr + 2u * nrm_csz, nrm_fmt, nrm_shift, true);
                }
            }
        }

        // NRM -> transform object-space normal to view space via NormalMtx or upper 3x3 PosMtx
        if (nrm_t != 0u) {
            const float onx = vtx.nrm[0], ony = vtx.nrm[1], onz = vtx.nrm[2];
            if (const float* nm = has_pmidx ? nrm_matrix(pos_mtx_idx) : default_nrm_mtx_ptr) {
                vtx.nrm[0] = nm[0] * onx + nm[1] * ony + nm[2] * onz;
                vtx.nrm[1] = nm[3] * onx + nm[4] * ony + nm[5] * onz;
                vtx.nrm[2] = nm[6] * onx + nm[7] * ony + nm[8] * onz;
            } else if (pm) {
                vtx.nrm[0] = pm[0] * onx + pm[1] * ony + pm[2] * onz;
                vtx.nrm[1] = pm[4] * onx + pm[5] * ony + pm[6] * onz;
                vtx.nrm[2] = pm[8] * onx + pm[9] * ony + pm[10] * onz;
            }
            const float nlen2 = vtx.nrm[0] * vtx.nrm[0] + vtx.nrm[1] * vtx.nrm[1] + vtx.nrm[2] * vtx.nrm[2];
            if (nlen2 > 1e-12f) {
                const float inv_nlen = 1.0f / std::sqrt(nlen2);
                vtx.nrm[0] *= inv_nlen;
                vtx.nrm[1] *= inv_nlen;
                vtx.nrm[2] *= inv_nlen;
            }
        }

        // CLR0
        float clr0_attr[4]{default_color[0], default_color[1], default_color[2], default_color[3]};
        if (clr0_t == 1u) {
            decode_color_bytes(attr, clr0_fmt, clr0_attr);
            attr += clr0_bytes;
        } else if (clr0_t >= 2u) {
            const uint32_t idx = clr0_t == 2u ? *attr : read_be16_buf(attr);
            attr += clr0_t - 1u;
            if (clr0_array.base_va != 0u) {
                const uint32_t offset = idx * clr0_array.stride;
                if (const uint8_t* p = clr0_array.element(offset)) {
                    decode_color_bytes(p, clr0_fmt, clr0_attr);
                } else {
                    decode_color_mem(mem, clr0_array.base_va + offset, clr0_fmt, clr0_attr);
                }
            }
        }

        // Evaluate Flipper XF channel0 RGB & Alpha0 hardware lighting
        {
            const float* mat_rgb = mat_src_rgb ? clr0_attr : mat_reg;
            if (!light_rgb) {
                vtx.color0[0] = mat_rgb[0];
                vtx.color0[1] = mat_rgb[1];
                vtx.color0[2] = mat_rgb[2];
            } else {
                const float* amb_rgb = amb_src_rgb ? clr0_attr : amb_reg;
                float accum[3]{amb_rgb[0], amb_rgb[1], amb_rgb[2]};
                for (size_t li = 0u; li < rgb_light_count; ++li) {
                    const XfLight& l = *rgb_lights[li];
                    float lx = l.pos[0] - vtx.pos[0];
                    float ly = l.pos[1] - vtx.pos[1];
                    float lz = l.pos[2] - vtx.pos[2];
                    float dist2 = lx * lx + ly * ly + lz * lz;
                    float dist = 0.0f;
                    if (dist2 > 1e-10f) {
                        dist = std::sqrt(dist2);
                        const float inv_d = 1.0f / dist;
                        lx *= inv_d; ly *= inv_d; lz *= inv_d;
                    } else {
                        const float dl2 = l.dir[0] * l.dir[0] + l.dir[1] * l.dir[1] + l.dir[2] * l.dir[2];
                        if (dl2 > 1e-10f) {
                            const float inv_dl = 1.0f / std::sqrt(dl2);
                            lx = -l.dir[0] * inv_dl; ly = -l.dir[1] * inv_dl; lz = -l.dir[2] * inv_dl;
                        }
                    }
                    float ndotl = 1.0f;
                    if (diff_fn != 0u && nrm_t != 0u) {
                        ndotl = vtx.nrm[0] * lx + vtx.nrm[1] * ly + vtx.nrm[2] * lz;
                        if (diff_fn == 2u) ndotl = (std::max)(0.0f, ndotl);
                    }
                    float attn = 1.0f;
                    if (attn_en) {
                        if (attn_spot) {
                            const float dl2 = l.dir[0] * l.dir[0] + l.dir[1] * l.dir[1] + l.dir[2] * l.dir[2];
                            float cos_a = 1.0f;
                            if (dl2 > 1e-10f) {
                                const float inv_dl = 1.0f / std::sqrt(dl2);
                                cos_a = (std::max)(0.0f, -(lx * l.dir[0] + ly * l.dir[1] + lz * l.dir[2]) * inv_dl);
                            }
                            const float ac_v = (std::max)(0.0f, l.cos_att[0] + l.cos_att[1] * cos_a + l.cos_att[2] * cos_a * cos_a);
                            const float ad_v = l.dist_att[0] + l.dist_att[1] * dist + l.dist_att[2] * dist * dist;
                            attn = (ad_v > 1e-6f) ? (ac_v / ad_v) : ac_v;
                        } else if (diff_fn != 0u && nrm_t != 0u && ndotl < 0.0f) {
                            attn = 0.0f;
                        }
                    }
                    accum[0] += l.color[0] * ndotl * attn;
                    accum[1] += l.color[1] * ndotl * attn;
                    accum[2] += l.color[2] * ndotl * attn;
                }
                vtx.color0[0] = mat_rgb[0] * std::clamp(accum[0], 0.0f, 1.0f);
                vtx.color0[1] = mat_rgb[1] * std::clamp(accum[1], 0.0f, 1.0f);
                vtx.color0[2] = mat_rgb[2] * std::clamp(accum[2], 0.0f, 1.0f);
            }

            const float mat_a_val = mat_src_a ? clr0_attr[3] : mat_reg[3];
            if (!light_a) {
                vtx.color0[3] = mat_a_val;
            } else {
                float accum_a = amb_src_a ? clr0_attr[3] : amb_reg[3];
                for (size_t li = 0u; li < alpha_light_count; ++li) {
                    accum_a += alpha_lights[li]->color[3];
                }
                vtx.color0[3] = mat_a_val * std::clamp(accum_a, 0.0f, 1.0f);
            }
        }

        if (selected_tex.type != 0u) {
            const TexAttr& tex = selected_tex;
            const VertexAttrSpec& ts = tex.spec;
            const uint8_t* coord = attr + clr1_bytes + tex.offset;
            float u = 0.0f, v = 0.0f;
            if (tex.type == 1u) {
                u = read_component_from_buf(coord, ts.fmt, ts.shft, byte_dequant);
                if (ts.cnt) v = read_component_from_buf(coord + tex.component_size, ts.fmt, ts.shft, byte_dequant);
            } else if (tex.array.base_va != 0u) {
                const uint32_t idx = tex.type == 2u ? *coord : read_be16_buf(coord);
                const uint32_t offset = idx * tex.array.stride;
                if (const uint8_t* p = tex.array.element(offset)) {
                    u = read_component_from_buf(p, ts.fmt, ts.shft, byte_dequant);
                    if (ts.cnt) v = read_component_from_buf(p + tex.component_size, ts.fmt, ts.shft, byte_dequant);
                } else {
                    const uint32_t addr = tex.array.base_va + offset;
                    u = read_component_from_mem(mem, addr, ts.fmt, ts.shft, byte_dequant);
                    if (ts.cnt) v = read_component_from_mem(mem, addr + tex.component_size, ts.fmt, ts.shft, byte_dequant);
                }
            }

            const uint32_t tm_idx = has_selected_tex_mtx ? vertex[tex_mtx_offset] & 0x3Fu : default_tex_mtx_idx;
            const float* const m = has_selected_tex_mtx && use_tex_mtx ? pos_matrix(tm_idx) : default_tex_mtx_ptr;
            if (m) {
                if (is_stq) {
                    const float nu = m[0] * u + m[1] * v + m[2] + m[3];
                    const float nv = m[4] * u + m[5] * v + m[6] + m[7];
                    const float nq = m[8] * u + m[9] * v + m[10] + m[11];
                    if (std::fabs(nq) > 1e-6f) {
                        u = nu / nq;
                        v = nv / nq;
                    } else {
                        u = nu;
                        v = nv;
                    }
                } else {
                    u = m[0] * u + m[1] * v + m[3];
                    v = m[4] * u + m[5] * v + m[7];
                }
            }
            if (const float* dm = dual_mtx_ptr) {
                const float du = dm[0] * u + dm[1] * v + dm[3];
                const float dv = dm[4] * u + dm[5] * v + dm[7];
                u = du;
                v = dv;
            }
            if (scale_uv) {
                u = u * scale_s / tex_width;
                v = v * scale_t / tex_height;
            }
            vtx.uv0[0] = u;
            vtx.uv0[1] = v;
        }
    }

    if (selected_tex.type != 0u) {
        // Retain the last vertex's diagnostic when matrix indices vary within a draw.
        const uint8_t* const last_vertex = vertex - vertex_stride;
        const uint32_t tm_idx = has_selected_tex_mtx ? last_vertex[tex_mtx_offset] & 0x3Fu : default_tex_mtx_idx;
        last_texcoord_diag_ = {
            selected_tex.spec.fmt, selected_tex.spec.shft, su_manual_enable_[tex0_coord], su_bp_written_[tex0_coord],
            su_s_scale_[tex0_coord], su_t_scale_[tex0_coord], tm_idx, tg, use_tex_mtx && pos_matrix(tm_idx) != nullptr
        };
    }

    // Grow once and fill the allocated triangle list in place.
    const auto index_count = [prim_type](uint32_t count) {
        if (prim_type == vj::GX_QUADS) return (count / 4u) * 6u;
        if (prim_type == vj::GX_TRIANGLES) return (count / 3u) * 3u;
        return count > 2u ? (count - 2u) * 3u : 0u;
    };
    uint32_t emitted_idx = 0u;
    for (const auto count : primitive_sizes) emitted_idx += index_count(count);
    if (!emitted_idx) return;
    frame_.indices.resize(frame_.indices.size() + emitted_idx);
    uint32_t* dst = frame_.indices.data() + base_i;
    uint32_t first_vertex = base_v;
    for (const uint32_t count : primitive_sizes) {
        if (prim_type == vj::GX_QUADS) {
            for (uint32_t i = 0u; i + 3u < count; i += 4u, dst += 6u) {
                dst[0] = first_vertex + i;
                dst[1] = first_vertex + i + 1u;
                dst[2] = first_vertex + i + 2u;
                dst[3] = dst[0];
                dst[4] = dst[2];
                dst[5] = first_vertex + i + 3u;
            }
        } else if (prim_type == vj::GX_TRIANGLES) {
            for (uint32_t i = 0u; i < index_count(count); ++i) *dst++ = first_vertex + i;
        } else if (prim_type == vj::GX_TRIANGLESTRIP) {
            for (uint32_t i = 2u; i < count; ++i, dst += 3u) {
                const uint32_t parity = i & 1u;
                dst[0] = first_vertex + i - 2u + parity;
                dst[1] = first_vertex + i - 1u - parity;
                dst[2] = first_vertex + i;
            }
        } else {
            for (uint32_t i = 2u; i < count; ++i, dst += 3u) {
                dst[0] = first_vertex;
                dst[1] = first_vertex + i - 1u;
                dst[2] = first_vertex + i;
            }
        }
        first_vertex += count;
    }

    stats_.total_triangles += static_cast<uint64_t>(emitted_idx / 3u);

    vj::GXDrawBatch batch{};
    batch.index_offset = base_i;
    batch.index_count  = emitted_idx;
    GxProjectionAnalysis proj_analysis{};
    if (build_projection_matrix(batch.proj_mtx, batch.proj_type, &proj_analysis)) {
        stats_.custom_3d_proj_widened += primitive_sizes.size();
    }
    last_proj_analysis_ = proj_analysis;
    if (proj_analysis.kind == GxProjectionClass::MainCamera3D ||
        proj_analysis.kind == GxProjectionClass::AlreadyWidened3D) {
        stats_.last_camera_fovy_deg = proj_analysis.fovy_deg;
    } else if (proj_analysis.kind == GxProjectionClass::ShadowOrLightMap) {
        stats_.shadow_or_light_proj_skipped += primitive_sizes.size();
    } else if (proj_analysis.kind == GxProjectionClass::ReflectionOrMirrored) {
        stats_.reflection_proj_skipped += primitive_sizes.size();
    } else if (proj_analysis.kind == GxProjectionClass::Ortho2DUI) {
        stats_.ortho_2d_proj_count += primitive_sizes.size();
    }
    std::memcpy(batch.tev_color, tev_color, sizeof(batch.tev_color));
    batch.tev_mode     = tev_mode;
    batch.tev_scale    = tev_scale;
    batch.has_texture  = has_tex0;
    if (has_tex0) {
        batch.texture = bound_tex0;
        if (auto tit = tlut_slots_.find(bound_tex0.tlut_name); tit != tlut_slots_.end()) {
            batch.tlut = tit->second;
        }
    }
    if (num_tev_stages_ >= 2u && tev_enable1_) {
        const vj::GXBoundTexture& t1 = tex_slots_[tev_texmap1_ & 7u];
        if (t1.width > 0u && t1.height > 0u && t1.data_vaddr != 0u) {
            batch.has_stage1_tex = true;
            const uint32_t tg1_type = (xf_texgen_[tev_texcoord1_ & 7u] >> 4) & 7u;
            batch.stage1_op      = (tg1_type == 2u || tg1_type == 3u) ? 4u : 2u;
            batch.stage1_texture = t1;
            if (auto tit1 = tlut_slots_.find(t1.tlut_name); tit1 != tlut_slots_.end()) {
                batch.stage1_tlut = tit1->second;
            }
        }
    }
    std::memcpy(batch.konst_colors, konst_colors_, sizeof(batch.konst_colors));
    batch.tev_ksel_c0    = tev_ksel_c0_;
    batch.tev_ksel_a0    = tev_ksel_a0_;
    resolve_konst_color(tev_ksel_c0_, tev_ksel_a0_, batch.konst_color);
    batch.z_enable       = z_enable_;
    batch.z_write        = z_write_;
    batch.z_func         = z_func_;
    batch.z_comp_loc     = z_comp_loc_;
    batch.blend_type     = blend_type_;
    batch.blend_src      = blend_src_;
    batch.blend_dst      = blend_dst_;
    batch.blend_subtract = blend_subtract_;
    batch.blend_logic_en = blend_logic_en_;
    batch.blend_logic_op = blend_logic_op_;
    batch.color_update   = color_update_;
    batch.alpha_update   = alpha_update_;
    batch.alpha_compare  = alpha_compare_;
    batch.cull_mode      = cull_mode_;

    if (batch.proj_type == 0u && diag_3d_sigs_.size() < 24u && stats_.total_triangles >= 500ull) {
        const uint64_t sig =
            (static_cast<uint64_t>(tev_color_envs_[0]) << 32) |
            (static_cast<uint64_t>(tev_color_envs_[1] & 0xFFFFu) << 16) |
            (static_cast<uint64_t>(xf_chan_ctrl_[0] & 0xFFFu) << 4) |
            static_cast<uint64_t>(num_tev_stages_ & 0xFu);
        if (std::find(diag_3d_sigs_.begin(), diag_3d_sigs_.end(), sig) == diag_3d_sigs_.end()) {
            diag_3d_sigs_.push_back(sig);
            const auto& v0 = frame_.vertices[base_v];
            ngc::global_logger().logf(
                ngc::LogLevel::Info,
                "GX_3D_DIAG",
                "stgs=%u env=(0x%06X,0x%06X,0x%06X) aenv=(0x%06X,0x%06X) "
                "cc0=0x%04X amb0=0x%08X mat0=0x%08X t0=(%u %ux%u f=%u) t1=(%u %ux%u f=%u) "
                "clr0_t=%u tevm=%u v0c=(%.2f,%.2f,%.2f,%.2f) ksel=(0x%02X,0x%02X) c1=(%.2f,%.2f,%.2f)",
                num_tev_stages_,
                tev_color_envs_[0] & 0xFFFFFFu, tev_color_envs_[1] & 0xFFFFFFu, tev_color_envs_[2] & 0xFFFFFFu,
                tev_alpha_envs_[0] & 0xFFFFFFu, tev_alpha_envs_[1] & 0xFFFFFFu,
                xf_chan_ctrl_[0] & 0xFFFFu, xf_amb_color_[0], xf_mat_color_[0],
                batch.has_texture ? 1u : 0u, static_cast<unsigned>(batch.texture.width), static_cast<unsigned>(batch.texture.height), batch.texture.format,
                batch.has_stage1_tex ? 1u : 0u, static_cast<unsigned>(batch.stage1_texture.width), static_cast<unsigned>(batch.stage1_texture.height), batch.stage1_texture.format,
                clr0_t, batch.tev_mode,
                v0.color0[0], v0.color0[1], v0.color0[2], v0.color0[3],
                static_cast<unsigned>(tev_ksel_c0_), static_cast<unsigned>(tev_ksel_a0_),
                tev_regs_[1][0], tev_regs_[1][1], tev_regs_[1][2]);
        }
    }
    if (batch.proj_type == 0u && frames_taken_ >= 1860u &&
        ((xf_chan_ctrl_[0] & 0xFFFu) != 0x0400u || diag_movieland_sigs_.size() < 4u) &&
        diag_movieland_sigs_.size() < 32u) {
        const uint64_t msig =
            (static_cast<uint64_t>(tev_color_envs_[0] & 0xFFFFu) << 48) |
            (static_cast<uint64_t>(xf_mat_color_[0]) << 16) |
            static_cast<uint64_t>(xf_chan_ctrl_[0] & 0xFFFFu) ^
            (static_cast<uint64_t>(batch.texture.data_vaddr) << 1);
        if (std::find(diag_movieland_sigs_.begin(), diag_movieland_sigs_.end(), msig) == diag_movieland_sigs_.end()) {
            diag_movieland_sigs_.push_back(msig);
            const auto& v0 = frame_.vertices[base_v];
            ngc::global_logger().logf(
                ngc::LogLevel::Info,
                "GX_ML_DIAG",
                "fr=%u stgs=%u env=(0x%06X,0x%06X,0x%06X) cc0=0x%04X cc2=0x%04X amb0=0x%08X mat0=0x%08X "
                "l0col=(%.2f,%.2f,%.2f) l0pos=(%.1f,%.1f,%.1f) clr0_t=%u tevm=%u "
                "t0=(%u %ux%u f=%u) t1=(%u %ux%u f=%u) nrm=(%.2f,%.2f,%.2f) v0c=(%.2f,%.2f,%.2f,%.2f)",
                frames_taken_, num_tev_stages_,
                tev_color_envs_[0] & 0xFFFFFFu, tev_color_envs_[1] & 0xFFFFFFu, tev_color_envs_[2] & 0xFFFFFFu,
                xf_chan_ctrl_[0] & 0xFFFFu, xf_chan_ctrl_[2] & 0xFFFFu, xf_amb_color_[0], xf_mat_color_[0],
                xf_lights_[0].color[0], xf_lights_[0].color[1], xf_lights_[0].color[2],
                xf_lights_[0].pos[0], xf_lights_[0].pos[1], xf_lights_[0].pos[2],
                clr0_t, batch.tev_mode,
                batch.has_texture ? 1u : 0u, static_cast<unsigned>(batch.texture.width), static_cast<unsigned>(batch.texture.height), batch.texture.format,
                batch.has_stage1_tex ? 1u : 0u, static_cast<unsigned>(batch.stage1_texture.width), static_cast<unsigned>(batch.stage1_texture.height), batch.stage1_texture.format,
                v0.nrm[0], v0.nrm[1], v0.nrm[2],
                v0.color0[0], v0.color0[1], v0.color0[2], v0.color0[3]);
        }
    }

    const float fallback_w = (disp_copy_src_[2] > 1u)
        ? static_cast<float>(disp_copy_src_[2])
        : static_cast<float>(vj::kGvfj08DefaultEfbWidth);
    const float fallback_h = (disp_copy_src_[3] > 1u)
        ? static_cast<float>(disp_copy_src_[3])
        : static_cast<float>(vj::kGvfj08DefaultEfbHeight);

    if (xf_vp_valid_) {
        const float w  = 2.0f * std::fabs(xf_vp_[0]);
        const float h  = 2.0f * std::fabs(xf_vp_[1]);
        const float ox = xf_vp_[3] - 342.0f - w * 0.5f;
        const float oy = xf_vp_[4] - 342.0f - h * 0.5f;
        const float fz = std::clamp(xf_vp_[5] / 16777215.0f, 0.0f, 1.0f);
        const float nz = std::clamp((xf_vp_[5] - xf_vp_[2]) / 16777215.0f, 0.0f, 1.0f);
        batch.viewport[0] = ox;
        batch.viewport[1] = oy;
        batch.viewport[2] = (w > 1.0f) ? w : fallback_w;
        batch.viewport[3] = (h > 1.0f) ? h : fallback_h;
        batch.viewport[4] = (std::min)(nz, fz);
        batch.viewport[5] = (std::max)(nz, fz);
    } else {
        batch.viewport[0] = 0.0f;
        batch.viewport[1] = 0.0f;
        batch.viewport[2] = fallback_w;
        batch.viewport[3] = fallback_h;
        batch.viewport[4] = 0.0f;
        batch.viewport[5] = 1.0f;
    }
    if (scissor_valid_) {
        const int32_t sx0 = (std::max)(0, scissor_x0_);
        const int32_t sy0 = (std::max)(0, scissor_y0_);
        const int32_t sw  = (std::max)(1, scissor_x1_ - sx0 + 1);
        const int32_t sh  = (std::max)(1, scissor_y1_ - sy0 + 1);
        batch.scissor[0] = static_cast<uint32_t>(sx0);
        batch.scissor[1] = static_cast<uint32_t>(sy0);
        batch.scissor[2] = static_cast<uint32_t>(sw);
        batch.scissor[3] = static_cast<uint32_t>(sh);
    } else {
        batch.scissor[0] = 0u;
        batch.scissor[1] = 0u;
        batch.scissor[2] = disp_copy_src_[2];
        batch.scissor[3] = disp_copy_src_[3];
    }

    // Keep complete draws on either side of the host upload limits, including an XFB quad.
    if (!frame_.draw_batches.empty() &&
        frame_.vertices.size() <= kHostMaxDynamicVertices - 4u &&
        frame_.indices.size() <= kHostMaxDynamicIndices - 6u) {
        auto& previous = frame_.draw_batches.back();
        if (can_coalesce_draws(previous, batch)) {
            previous.index_count += batch.index_count;
            return;
        }
    }
    frame_.draw_batches.push_back(batch);
}

const vj::GXFrameData& VjGxFifoDecoder::pending_copy_frame(uint32_t clear_rgba_be) noexcept {
    frame_.clear_rgba[0]    = static_cast<uint8_t>((clear_rgba_be >> 24) & 0xFFu);
    frame_.clear_rgba[1]    = static_cast<uint8_t>((clear_rgba_be >> 16) & 0xFFu);
    frame_.clear_rgba[2]    = static_cast<uint8_t>((clear_rgba_be >> 8) & 0xFFu);
    frame_.clear_rgba[3]    = static_cast<uint8_t>(clear_rgba_be & 0xFFu);
    frame_.disp_copy_src[0] = disp_copy_src_[0];
    frame_.disp_copy_src[1] = disp_copy_src_[1];
    frame_.disp_copy_src[2] = disp_copy_src_[2];
    frame_.disp_copy_src[3] = disp_copy_src_[3];
    return frame_;
}

vj::GXFrameData VjGxFifoDecoder::take_frame(uint32_t clear_rgba_be, uint32_t disp_gamma, vj::GXFrameData spare) {
    pending_copy_frame(clear_rgba_be);
    frames_taken_ += 1u;
    vj::GXFrameData out = std::move(frame_);
    frame_ = std::move(spare);
    frame_.clear();
    out.disp_copy_gamma  = disp_gamma;

    stats_.last_frame_batches = static_cast<uint32_t>(out.draw_batches.size());
    stats_.last_frame_tris    = static_cast<uint32_t>(out.indices.size() / 3u);
    return out;
}

} // namespace vj::runtime

#endif // VJ_HAS_GFX
