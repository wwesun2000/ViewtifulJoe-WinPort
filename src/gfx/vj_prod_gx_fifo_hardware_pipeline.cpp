#include "vj_prod_gx_fifo_hardware_pipeline.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace vj::gfx {

namespace {

bool is_ident_char(char c) noexcept {
    return (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') ||
           c == '_';
}

uint8_t clamp_u8(int v) noexcept {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return static_cast<uint8_t>(v);
}

void mat4_mul(const float a[16], const float b[16], float dst[16]) noexcept {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) {
                sum += a[r * 4 + k] * b[k * 4 + c];
            }
            dst[r * 4 + c] = sum;
        }
    }
}

uint32_t fnv1a_mix(uint64_t& h, uint64_t v) noexcept {
    h ^= v;
    h *= 1099511628211ull;
    return static_cast<uint32_t>(h & 0xFFFFFFFFull);
}

} // namespace

VjProdGxFifoHardwarePipeline::VjProdGxFifoHardwarePipeline(std::size_t shader_cache_cap)
    : shader_cache_cap_((std::max)(shader_cache_cap, std::size_t{1u})) {
    reset();
}

void VjProdGxFifoHardwarePipeline::reset() {
    vcd_lo_ = 0x00000200u; // POS Direct (bits 9..10 = 1)
    vcd_hi_ = 0u;
    vat_a_.fill(0u);
    vat_b_.fill(0u);
    vat_c_.fill(0u);
    // Default VAT0: POS = XYZ F32 (cnt=1, fmt=4, shft=0), NRM = F32, CLR0 = RGBA8888, TEX0 = ST F32
    vat_a_[0] = (1u << 0u) | (4u << 1u) | (4u << 10u) | (1u << 13u) | (5u << 14u);
    vat_b_[0] = (1u << 0u) | (4u << 1u);

    pos_mtx_ = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    nrm_mtx_ = {
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f
    };
    proj_mtx_ = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    light0_color_ = {1.0f, 1.0f, 1.0f, 1.0f};
    light0_dir_   = {0.0f, 0.0f, 1.0f};
    mat0_color_   = {1.0f, 1.0f, 1.0f, 1.0f};
    amb0_color_   = {0.2f, 0.2f, 0.2f, 1.0f};
    lighting_en_  = false;

    pe_state_       = ProdGxPeState{};
    num_tev_stages_ = 1u;
    tev_stages_.fill(ProdGxTevStageDesc{});
    tev_konst0_ = {1.0f, 1.0f, 1.0f, 1.0f};
    tev_reg0_   = {1.0f, 1.0f, 1.0f, 1.0f};
    fog_enable_ = false;
    fog_start_  = 0.0f;
    fog_end_    = 1.0f;
    cel_mode_   = 0u;

    vertices_.clear();
    batches_.clear();
    shader_lru_.clear();
    shader_index_.clear();
    shader_compiles_ = 0ull;
    shader_hits_     = 0ull;
    shader_misses_   = 0ull;
}

uint16_t VjProdGxFifoHardwarePipeline::read_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

uint32_t VjProdGxFifoHardwarePipeline::read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}

float VjProdGxFifoHardwarePipeline::read_be_f32(const uint8_t* p) noexcept {
    return std::bit_cast<float>(read_be32(p));
}

void VjProdGxFifoHardwarePipeline::handle_cp_reg(uint8_t reg, uint32_t val) noexcept {
    if (reg == 0x50u) {
        vcd_lo_ = val;
    } else if (reg == 0x60u) {
        vcd_hi_ = val;
    } else if (reg >= 0x70u && reg < 0x78u) {
        vat_a_[reg - 0x70u] = val;
    } else if (reg >= 0x80u && reg < 0x88u) {
        vat_b_[reg - 0x80u] = val;
    } else if (reg >= 0x90u && reg < 0x98u) {
        vat_c_[reg - 0x90u] = val;
    }
}

void VjProdGxFifoHardwarePipeline::handle_xf_reg(uint16_t addr, uint32_t val) noexcept {
    if (addr < 12u) {
        // Position matrix 0 (3x4 row-major)
        pos_mtx_[addr] = std::bit_cast<float>(val);
    } else if (addr >= 0x0400u && addr < 0x0409u) {
        nrm_mtx_[addr - 0x0400u] = std::bit_cast<float>(val);
    } else if (addr == 0x0603u) {
        // Light 0 RGBA8888 color
        light0_color_[0] = static_cast<float>((val >> 24u) & 0xFFu) / 255.0f;
        light0_color_[1] = static_cast<float>((val >> 16u) & 0xFFu) / 255.0f;
        light0_color_[2] = static_cast<float>((val >> 8u) & 0xFFu) / 255.0f;
        light0_color_[3] = static_cast<float>(val & 0xFFu) / 255.0f;
    } else if (addr >= 0x060Du && addr <= 0x060Fu) {
        light0_dir_[addr - 0x060Du] = std::bit_cast<float>(val);
    } else if (addr == 0x100Au) {
        amb0_color_[0] = static_cast<float>((val >> 24u) & 0xFFu) / 255.0f;
        amb0_color_[1] = static_cast<float>((val >> 16u) & 0xFFu) / 255.0f;
        amb0_color_[2] = static_cast<float>((val >> 8u) & 0xFFu) / 255.0f;
        amb0_color_[3] = static_cast<float>(val & 0xFFu) / 255.0f;
    } else if (addr == 0x100Cu) {
        mat0_color_[0] = static_cast<float>((val >> 24u) & 0xFFu) / 255.0f;
        mat0_color_[1] = static_cast<float>((val >> 16u) & 0xFFu) / 255.0f;
        mat0_color_[2] = static_cast<float>((val >> 8u) & 0xFFu) / 255.0f;
        mat0_color_[3] = static_cast<float>(val & 0xFFu) / 255.0f;
    } else if (addr == 0x100Eu) {
        lighting_en_ = ((val & 0x02u) != 0u);
    } else if (addr >= 0x1020u && addr < 0x1030u) {
        proj_mtx_[addr - 0x1020u] = std::bit_cast<float>(val);
    }
}

void VjProdGxFifoHardwarePipeline::handle_bp_reg(uint8_t reg, uint32_t val) noexcept {
    if (reg == 0x00u) {
        // GenMode: num_tev_stages = ((val >> 10) & 0xF) + 1
        num_tev_stages_ = static_cast<uint8_t>(((val >> 10u) & 0xFu) + 1u);
    } else if (reg == 0x40u) {
        // PE ZMode
        pe_state_.z_compare_enable = (val & 0x01u) != 0u;
        pe_state_.z_func           = static_cast<ProdGxCompareOp>((val >> 1u) & 0x07u);
        pe_state_.z_update_enable  = ((val >> 4u) & 0x01u) != 0u;
    } else if (reg == 0x41u) {
        // PE CMode0 (blend mode)
        const bool blend_en = (val & 0x01u) != 0u;
        const bool logic_en = ((val >> 1u) & 0x01u) != 0u;
        const bool sub_en   = ((val >> 11u) & 0x01u) != 0u;
        if (sub_en)        pe_state_.blend_mode = ProdGxBlendMode::Subtract;
        else if (blend_en) pe_state_.blend_mode = ProdGxBlendMode::Blend;
        else if (logic_en) pe_state_.blend_mode = ProdGxBlendMode::Logic;
        else               pe_state_.blend_mode = ProdGxBlendMode::None;
        pe_state_.color_update = ((val >> 3u) & 0x01u) != 0u;
        pe_state_.alpha_update = ((val >> 4u) & 0x01u) != 0u;
        pe_state_.blend_dst    = static_cast<uint8_t>((val >> 5u) & 0x07u);
        pe_state_.blend_src    = static_cast<uint8_t>((val >> 8u) & 0x07u);
    } else if (reg == 0x43u) {
        pe_state_.z_comp_before_tex = ((val >> 6u) & 0x01u) != 0u;
    } else if (reg == 0xF3u) {
        // Alpha compare: ref0[0..7], ref1[8..15], comp0[16..18], comp1[19..21], logic[22..23]
        pe_state_.alpha_ref0  = static_cast<uint8_t>(val & 0xFFu);
        pe_state_.alpha_ref1  = static_cast<uint8_t>((val >> 8u) & 0xFFu);
        pe_state_.alpha_comp0 = static_cast<ProdGxCompareOp>((val >> 16u) & 0x07u);
        pe_state_.alpha_comp1 = static_cast<ProdGxCompareOp>((val >> 19u) & 0x07u);
        pe_state_.alpha_logic = static_cast<ProdGxAlphaLogic>((val >> 22u) & 0x03u);
    } else if (reg >= 0xC0u && reg < 0xE0u) {
        const std::size_t stage = static_cast<std::size_t>((reg - 0xC0u) / 2u);
        if ((reg & 1u) == 0u) tev_stages_[stage].color_env = val;
        else                  tev_stages_[stage].alpha_env = val;
    } else if (reg == 0xE0u) {
        // TEV reg 0 low (R, A)
        tev_reg0_[0] = static_cast<float>(val & 0xFFu) / 255.0f;
        tev_reg0_[3] = static_cast<float>((val >> 12u) & 0xFFu) / 255.0f;
    } else if (reg == 0xE1u) {
        // TEV reg 0 high (B, G)
        tev_reg0_[2] = static_cast<float>(val & 0xFFu) / 255.0f;
        tev_reg0_[1] = static_cast<float>((val >> 12u) & 0xFFu) / 255.0f;
    } else if (reg == 0xEEu) {
        // Fog control
        fog_enable_ = (val & 0x07u) != 0u;
        cel_mode_   = static_cast<uint8_t>((val >> 8u) & 0x03u);
    }
}

void VjProdGxFifoHardwarePipeline::transform_and_light_vertex(ProdGxVertex& v) const noexcept {
    const float px = v.pos[0];
    const float py = v.pos[1];
    const float pz = v.pos[2];
    v.pos[0] = pos_mtx_[0] * px + pos_mtx_[1] * py + pos_mtx_[2] * pz + pos_mtx_[3];
    v.pos[1] = pos_mtx_[4] * px + pos_mtx_[5] * py + pos_mtx_[6] * pz + pos_mtx_[7];
    v.pos[2] = pos_mtx_[8] * px + pos_mtx_[9] * py + pos_mtx_[10] * pz + pos_mtx_[11];

    const float nx = nrm_mtx_[0] * v.nrm[0] + nrm_mtx_[1] * v.nrm[1] + nrm_mtx_[2] * v.nrm[2];
    const float ny = nrm_mtx_[3] * v.nrm[0] + nrm_mtx_[4] * v.nrm[1] + nrm_mtx_[5] * v.nrm[2];
    const float nz = nrm_mtx_[6] * v.nrm[0] + nrm_mtx_[7] * v.nrm[1] + nrm_mtx_[8] * v.nrm[2];
    const float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (nlen > 1e-6f) {
        v.nrm[0] = nx / nlen;
        v.nrm[1] = ny / nlen;
        v.nrm[2] = nz / nlen;
    }

    if (lighting_en_) {
        const float ldot = (std::max)(
            0.0f,
            v.nrm[0] * light0_dir_[0] + v.nrm[1] * light0_dir_[1] + v.nrm[2] * light0_dir_[2]
        );
        for (int ch = 0; ch < 3; ++ch) {
            const float lit = (amb0_color_[ch] + ldot * light0_color_[ch]) * mat0_color_[ch];
            v.color[ch] = std::clamp(lit * v.color[ch], 0.0f, 1.0f);
        }
    }
}

bool VjProdGxFifoHardwarePipeline::decode_draw_vertices(
    uint8_t prim_opcode,
    uint8_t vat_idx,
    uint16_t vtx_count,
    std::span<const uint8_t> bytes,
    std::size_t& cursor
) {
    const uint8_t pos_mode = static_cast<uint8_t>((vcd_lo_ >> 9u) & 0x03u);
    const uint8_t nrm_mode = static_cast<uint8_t>((vcd_lo_ >> 11u) & 0x03u);
    const uint8_t clr_mode = static_cast<uint8_t>((vcd_lo_ >> 13u) & 0x03u);
    const uint8_t tex_mode = static_cast<uint8_t>(vcd_hi_ & 0x03u);

    const std::size_t pos_bytes = (pos_mode == 1u) ? 12u : 0u;
    const std::size_t nrm_bytes = (nrm_mode == 1u) ? 12u : 0u;
    const std::size_t clr_bytes = (clr_mode == 1u) ? 4u : 0u;
    const std::size_t tex_bytes = (tex_mode == 1u) ? 8u : 0u;
    const std::size_t stride    = pos_bytes + nrm_bytes + clr_bytes + tex_bytes;

    if (cursor + (static_cast<std::size_t>(vtx_count) * stride) > bytes.size()) {
        return false;
    }

    const std::size_t first_vtx = vertices_.size();
    for (uint16_t i = 0u; i < vtx_count; ++i) {
        ProdGxVertex v{};
        if (pos_mode == 1u) {
            v.pos[0] = read_be_f32(bytes.data() + cursor);
            v.pos[1] = read_be_f32(bytes.data() + cursor + 4u);
            v.pos[2] = read_be_f32(bytes.data() + cursor + 8u);
            cursor += 12u;
        }
        if (nrm_mode == 1u) {
            v.nrm[0] = read_be_f32(bytes.data() + cursor);
            v.nrm[1] = read_be_f32(bytes.data() + cursor + 4u);
            v.nrm[2] = read_be_f32(bytes.data() + cursor + 8u);
            cursor += 12u;
        }
        if (clr_mode == 1u) {
            v.color[0] = static_cast<float>(bytes[cursor + 0u]) / 255.0f;
            v.color[1] = static_cast<float>(bytes[cursor + 1u]) / 255.0f;
            v.color[2] = static_cast<float>(bytes[cursor + 2u]) / 255.0f;
            v.color[3] = static_cast<float>(bytes[cursor + 3u]) / 255.0f;
            cursor += 4u;
        }
        if (tex_mode == 1u) {
            v.uv[0] = read_be_f32(bytes.data() + cursor);
            v.uv[1] = read_be_f32(bytes.data() + cursor + 4u);
            cursor += 8u;
        }
        transform_and_light_vertex(v);
        vertices_.push_back(v);
    }

    const ProdGxCompiledShader prog = compile_or_get_shader(current_shader_desc());
    ProdGxDrawBatch batch{};
    batch.prim_opcode  = prim_opcode;
    batch.vat_index    = vat_idx;
    batch.first_vertex = first_vtx;
    batch.vertex_count = static_cast<std::size_t>(vtx_count);
    batch.shader_hash  = prog.hash;
    batch.ubo          = build_current_ubo();
    batches_.push_back(batch);
    return true;
}

ProdGxFifoStatus VjProdGxFifoHardwarePipeline::decode_stream_recursive(
    std::span<const uint8_t> bytes,
    const ProdGxReadMemFn& read_mem,
    uint32_t dl_depth,
    ProdGxFifoReport& rep,
    std::size_t& local_consumed
) {
    std::size_t cursor = 0u;
    while (cursor < bytes.size()) {
        const uint8_t op = bytes[cursor++];
        ++rep.commands_parsed;

        if (op == 0x00u) {
            // NOP
            continue;
        }
        if (op == 0x08u) {
            // CP Reg Write: 1B reg + 4B BE32
            if (cursor + 5u > bytes.size()) {
                local_consumed = cursor;
                return ProdGxFifoStatus::TruncatedPacket;
            }
            const uint8_t reg  = bytes[cursor];
            const uint32_t val = read_be32(bytes.data() + cursor + 1u);
            cursor += 5u;
            handle_cp_reg(reg, val);
            ++rep.cp_writes;
            continue;
        }
        if (op == 0x10u) {
            // XF Reg Write: 2B count_minus_1 + 2B base_addr + N*4B BE32
            if (cursor + 4u > bytes.size()) {
                local_consumed = cursor;
                return ProdGxFifoStatus::TruncatedPacket;
            }
            const uint16_t count = static_cast<uint16_t>(read_be16(bytes.data() + cursor) + 1u);
            const uint16_t base  = read_be16(bytes.data() + cursor + 2u);
            cursor += 4u;
            if (cursor + static_cast<std::size_t>(count) * 4u > bytes.size()) {
                local_consumed = cursor;
                return ProdGxFifoStatus::TruncatedPacket;
            }
            for (uint16_t i = 0u; i < count; ++i) {
                const uint32_t val = read_be32(bytes.data() + cursor);
                cursor += 4u;
                handle_xf_reg(static_cast<uint16_t>(base + i), val);
                ++rep.xf_writes;
            }
            continue;
        }
        if (op == 0x61u) {
            // BP Reg Write: 4B BE32 (top 8 bits = reg, low 24 bits = val)
            if (cursor + 4u > bytes.size()) {
                local_consumed = cursor;
                return ProdGxFifoStatus::TruncatedPacket;
            }
            const uint32_t word = read_be32(bytes.data() + cursor);
            cursor += 4u;
            handle_bp_reg(static_cast<uint8_t>((word >> 24u) & 0xFFu), word & 0x00FFFFFFu);
            ++rep.bp_writes;
            continue;
        }
        if (op == 0x40u) {
            // Call Display List: 4B addr + 4B size
            if (cursor + 8u > bytes.size()) {
                local_consumed = cursor;
                return ProdGxFifoStatus::TruncatedPacket;
            }
            const uint32_t dl_addr = read_be32(bytes.data() + cursor);
            const uint32_t dl_size = read_be32(bytes.data() + cursor + 4u);
            cursor += 8u;
            if (dl_depth >= kProdGxMaxDlDepth) {
                local_consumed = cursor;
                return ProdGxFifoStatus::MaxDlDepthExceeded;
            }
            if (!read_mem || dl_size == 0u) {
                local_consumed = cursor;
                return ProdGxFifoStatus::DlMemoryReadFailed;
            }
            std::vector<uint8_t> dl_buf(dl_size, 0u);
            if (!read_mem(dl_addr, dl_buf.data(), dl_buf.size())) {
                local_consumed = cursor;
                return ProdGxFifoStatus::DlMemoryReadFailed;
            }
            ++rep.display_list_calls;
            std::size_t nested_consumed = 0u;
            const ProdGxFifoStatus nested_st =
                decode_stream_recursive(dl_buf, read_mem, dl_depth + 1u, rep, nested_consumed);
            if (nested_st != ProdGxFifoStatus::Ok) {
                local_consumed = cursor;
                return nested_st;
            }
            continue;
        }
        if (op >= 0x80u && op <= 0xBFu) {
            // Draw Primitive
            if (cursor + 2u > bytes.size()) {
                local_consumed = cursor;
                return ProdGxFifoStatus::TruncatedPacket;
            }
            const uint16_t vtx_count = read_be16(bytes.data() + cursor);
            cursor += 2u;
            const uint8_t vat_idx = static_cast<uint8_t>(op & 0x07u);
            if (!decode_draw_vertices(op & 0xF8u, vat_idx, vtx_count, bytes, cursor)) {
                local_consumed = cursor;
                return ProdGxFifoStatus::TruncatedPacket;
            }
            ++rep.draw_batches_emitted;
            rep.vertices_decoded += static_cast<uint32_t>(vtx_count);
            continue;
        }

        local_consumed = cursor;
        return ProdGxFifoStatus::UnknownOpcode;
    }

    local_consumed = cursor;
    return ProdGxFifoStatus::Ok;
}

ProdGxFifoReport VjProdGxFifoHardwarePipeline::process_fifo_stream(
    std::span<const uint8_t> fifo_bytes,
    const ProdGxReadMemFn& read_mem
) {
    ProdGxFifoReport rep{};
    std::size_t consumed = 0u;
    rep.status         = decode_stream_recursive(fifo_bytes, read_mem, 0u, rep, consumed);
    rep.bytes_consumed = consumed;
    return rep;
}

bool VjProdGxFifoHardwarePipeline::eval_cmp(ProdGxCompareOp op, uint32_t lhs, uint32_t rhs) noexcept {
    switch (op) {
        case ProdGxCompareOp::Never:   return false;
        case ProdGxCompareOp::Less:    return lhs < rhs;
        case ProdGxCompareOp::Equal:   return lhs == rhs;
        case ProdGxCompareOp::LEqual:  return lhs <= rhs;
        case ProdGxCompareOp::Greater: return lhs > rhs;
        case ProdGxCompareOp::NEqual:  return lhs != rhs;
        case ProdGxCompareOp::GEqual:  return lhs >= rhs;
        case ProdGxCompareOp::Always:  return true;
    }
    return false;
}

ProdGxPixelEvalResult VjProdGxFifoHardwarePipeline::evaluate_pe_pixel(
    const ProdGxPeState& st,
    ProdGxPixel src,
    ProdGxPixel dst
) noexcept {
    ProdGxPixelEvalResult res{};
    res.out_pixel = dst;

    const bool c0 = eval_cmp(st.alpha_comp0, src.a, st.alpha_ref0);
    const bool c1 = eval_cmp(st.alpha_comp1, src.a, st.alpha_ref1);
    switch (st.alpha_logic) {
        case ProdGxAlphaLogic::And:  res.passed_alpha = (c0 && c1); break;
        case ProdGxAlphaLogic::Or:   res.passed_alpha = (c0 || c1); break;
        case ProdGxAlphaLogic::Xor:  res.passed_alpha = (c0 != c1); break;
        case ProdGxAlphaLogic::Xnor: res.passed_alpha = (c0 == c1); break;
    }

    const uint32_t sz = src.z24 & kProdGxZ24Mask;
    const uint32_t dz = dst.z24 & kProdGxZ24Mask;
    res.passed_z = !st.z_compare_enable || eval_cmp(st.z_func, sz, dz);

    if (!res.passed_z || !res.passed_alpha) {
        return res;
    }

    if (st.z_update_enable) {
        res.out_pixel.z24 = sz;
        res.wrote_z       = true;
    }

    uint8_t out_r = src.r;
    uint8_t out_g = src.g;
    uint8_t out_b = src.b;
    uint8_t out_a = src.a;

    if (st.blend_mode == ProdGxBlendMode::Blend) {
        const int sa = static_cast<int>(src.a);
        const int isa = 255 - sa;
        out_r = clamp_u8((static_cast<int>(src.r) * sa + static_cast<int>(dst.r) * isa) / 255);
        out_g = clamp_u8((static_cast<int>(src.g) * sa + static_cast<int>(dst.g) * isa) / 255);
        out_b = clamp_u8((static_cast<int>(src.b) * sa + static_cast<int>(dst.b) * isa) / 255);
    } else if (st.blend_mode == ProdGxBlendMode::Subtract) {
        out_r = clamp_u8(static_cast<int>(dst.r) - static_cast<int>(src.r));
        out_g = clamp_u8(static_cast<int>(dst.g) - static_cast<int>(src.g));
        out_b = clamp_u8(static_cast<int>(dst.b) - static_cast<int>(src.b));
    }

    if (st.color_update) {
        res.out_pixel.r = out_r;
        res.out_pixel.g = out_g;
        res.out_pixel.b = out_b;
        res.wrote_color = true;
    }
    if (st.alpha_update) {
        res.out_pixel.a = out_a;
    }
    return res;
}

ProdGxUniformBlock192 VjProdGxFifoHardwarePipeline::build_current_ubo() const noexcept {
    ProdGxUniformBlock192 ubo{};
    mat4_mul(proj_mtx_.data(), pos_mtx_.data(), ubo.mvp_mtx);
    for (int i = 0; i < 4; ++i) {
        ubo.tev_konst0[i] = tev_konst0_[i];
        ubo.tev_reg0[i]   = tev_reg0_[i];
    }
    ubo.alpha_z_params[0] = static_cast<float>(pe_state_.alpha_ref0) / 255.0f;
    ubo.alpha_z_params[1] = static_cast<float>(pe_state_.alpha_ref1) / 255.0f;
    ubo.alpha_z_params[2] = static_cast<float>(static_cast<uint8_t>(pe_state_.alpha_comp0));
    ubo.alpha_z_params[3] = static_cast<float>(static_cast<uint8_t>(pe_state_.alpha_comp1));

    ubo.fog_cel_params[0] = fog_enable_ ? 1.0f : 0.0f;
    ubo.fog_cel_params[1] = fog_start_;
    ubo.fog_cel_params[2] = fog_end_;
    ubo.fog_cel_params[3] = static_cast<float>(cel_mode_);
    return ubo;
}

ProdGxShaderDesc VjProdGxFifoHardwarePipeline::current_shader_desc() const noexcept {
    ProdGxShaderDesc d{};
    d.num_tev_stages = num_tev_stages_;
    d.stages         = tev_stages_;
    d.pe_state       = pe_state_;
    d.fog_enable     = fog_enable_;
    d.cel_mode       = cel_mode_;
    return d;
}

uint64_t VjProdGxFifoHardwarePipeline::hash_shader_desc(const ProdGxShaderDesc& desc) noexcept {
    uint64_t h = 14695981039346656037ull;
    fnv1a_mix(h, desc.num_tev_stages);
    for (uint8_t s = 0u; s < (std::min)(desc.num_tev_stages, uint8_t{16u}); ++s) {
        fnv1a_mix(h, desc.stages[s].color_env);
        fnv1a_mix(h, desc.stages[s].alpha_env);
        fnv1a_mix(h, desc.stages[s].tex_map);
        fnv1a_mix(h, desc.stages[s].tex_enable ? 1ull : 0ull);
    }
    fnv1a_mix(h, static_cast<uint64_t>(desc.pe_state.alpha_comp0));
    fnv1a_mix(h, static_cast<uint64_t>(desc.pe_state.alpha_comp1));
    fnv1a_mix(h, static_cast<uint64_t>(desc.pe_state.alpha_logic));
    fnv1a_mix(h, desc.fog_enable ? 1ull : 0ull);
    fnv1a_mix(h, desc.cel_mode);
    return h;
}

bool VjProdGxFifoHardwarePipeline::find_forbidden_hlsl_keyword(
    std::string_view hlsl_src,
    std::string& out_token
) {
    out_token.clear();
    constexpr std::string_view kForbidden[] = {"pass", "in", "out", "sample"};
    std::size_t i = 0u;
    const std::size_t n = hlsl_src.size();
    while (i < n) {
        if (!is_ident_char(hlsl_src[i])) {
            ++i;
            continue;
        }
        std::size_t j = i;
        while (j < n && is_ident_char(hlsl_src[j])) {
            ++j;
        }
        const std::string_view tok = hlsl_src.substr(i, j - i);
        for (const auto bad : kForbidden) {
            if (tok == bad) {
                out_token = std::string(tok);
                return true;
            }
        }
        i = j;
    }
    return false;
}

std::string VjProdGxFifoHardwarePipeline::emit_hlsl_ps50(
    const ProdGxShaderDesc& desc,
    uint64_t hash,
    bool has_alpha
) {
    // Strictly avoids HLSL reserved keywords: "pass", "in", "out", "sample".
    std::ostringstream os{};
    char hash_hex[24] = {};
    (void)std::snprintf(hash_hex, sizeof(hash_hex), "0x%016llX", static_cast<unsigned long long>(hash));
    os << "// VJ Flipper TEV HLSL PS_5_0 hash=" << hash_hex << "\n"
       << "cbuffer VjGxUbo192 : register(b0) {\n"
       << "    float4x4 u_mvp_mtx;\n"
       << "    float4x4 u_tex_mtx;\n"
       << "    float4   u_tev_konst0;\n"
       << "    float4   u_tev_reg0;\n"
       << "    float4   u_alpha_z_params;\n"
       << "    float4   u_fog_cel_params;\n"
       << "};\n"
       << "Texture2D u_tex0 : register(t0);\n"
       << "SamplerState u_sampler0 : register(s0);\n"
       << "struct PsVertexData {\n"
       << "    float4 clip_pos : SV_Position;\n"
       << "    float4 vtx_col  : COLOR0;\n"
       << "    float2 vtx_uv   : TEXCOORD0;\n"
       << "};\n"
       << "float4 ps_main(PsVertexData vtx_data) : SV_Target0 {\n"
       << "    float4 prev_col = vtx_data.vtx_col;\n"
       << "    float4 tex_col  = u_tex0.Sample(u_sampler0, vtx_data.vtx_uv);\n";
    const uint8_t stages = (std::max)(uint8_t{1u}, (std::min)(desc.num_tev_stages, uint8_t{16u}));
    for (uint8_t s = 0u; s < stages; ++s) {
        os << "    prev_col = saturate(prev_col * tex_col * u_tev_konst0 + u_tev_reg0 * 0.0);\n";
    }
    if (has_alpha) {
        os << "    if (prev_col.a < u_alpha_z_params.x) { discard; }\n";
    }
    if (desc.fog_enable) {
        os << "    prev_col.rgb = lerp(prev_col.rgb, u_tev_reg0.rgb, saturate(u_fog_cel_params.x));\n";
    }
    os << "    return prev_col;\n"
       << "}\n";
    return os.str();
}

std::string VjProdGxFifoHardwarePipeline::emit_glsl_vk450(
    const ProdGxShaderDesc& desc,
    uint64_t hash,
    bool has_alpha
) {
    std::ostringstream os{};
    char hash_hex[24] = {};
    (void)std::snprintf(hash_hex, sizeof(hash_hex), "0x%016llX", static_cast<unsigned long long>(hash));
    os << "#version 450\n"
       << "// VJ Flipper TEV GLSL 450 hash=" << hash_hex << "\n"
       << "layout(std140, binding = 0) uniform VjGxUbo192 {\n"
       << "    mat4 u_mvp_mtx;\n"
       << "    mat4 u_tex_mtx;\n"
       << "    vec4 u_tev_konst0;\n"
       << "    vec4 u_tev_reg0;\n"
       << "    vec4 u_alpha_z_params;\n"
       << "    vec4 u_fog_cel_params;\n"
       << "};\n"
       << "layout(binding = 1) uniform sampler2D u_tex0;\n"
       << "layout(location = 0) in vec4 v_col;\n"
       << "layout(location = 1) in vec2 v_uv;\n"
       << "layout(location = 0) out vec4 frag_col;\n"
       << "void main() {\n"
       << "    vec4 prev_col = v_col;\n"
       << "    vec4 tex_col = texture(u_tex0, v_uv);\n";
    const uint8_t stages = (std::max)(uint8_t{1u}, (std::min)(desc.num_tev_stages, uint8_t{16u}));
    for (uint8_t s = 0u; s < stages; ++s) {
        os << "    prev_col = clamp(prev_col * tex_col * u_tev_konst0, 0.0, 1.0);\n";
    }
    if (has_alpha) {
        os << "    if (prev_col.a < u_alpha_z_params.x) { discard; }\n";
    }
    if (desc.fog_enable) {
        os << "    prev_col.rgb = mix(prev_col.rgb, u_tev_reg0.rgb, clamp(u_fog_cel_params.x, 0.0, 1.0));\n";
    }
    os << "    frag_col = prev_col;\n"
       << "}\n";
    return os.str();
}

ProdGxCompiledShader VjProdGxFifoHardwarePipeline::compile_or_get_shader(const ProdGxShaderDesc& desc) {
    ++shader_compiles_;
    const uint64_t h = hash_shader_desc(desc);
    const auto it = shader_index_.find(h);
    if (it != shader_index_.end()) {
        ++shader_hits_;
        shader_lru_.splice(shader_lru_.begin(), shader_lru_, it->second);
        ProdGxCompiledShader hit = it->second->program;
        hit.from_cache = true;
        return hit;
    }

    ++shader_misses_;
    const bool has_alpha =
        (desc.pe_state.alpha_comp0 != ProdGxCompareOp::Always) ||
        (desc.pe_state.alpha_comp1 != ProdGxCompareOp::Always);

    ProdGxCompiledShader prog{};
    prog.hash              = h;
    prog.active_tev_stages = (std::max)(uint8_t{1u}, (std::min)(desc.num_tev_stages, uint8_t{16u}));
    prog.has_alpha_compare = has_alpha;
    prog.has_fog           = desc.fog_enable;
    prog.from_cache        = false;
    prog.hlsl_source       = emit_hlsl_ps50(desc, h, has_alpha);
    prog.glsl_source       = emit_glsl_vk450(desc, h, has_alpha);

    if (shader_lru_.size() >= shader_cache_cap_) {
        const uint64_t victim = shader_lru_.back().hash;
        shader_index_.erase(victim);
        shader_lru_.pop_back();
    }
    shader_lru_.push_front(LruShaderNode{h, prog});
    shader_index_[h] = shader_lru_.begin();
    return prog;
}

ProdGxShaderCacheStats VjProdGxFifoHardwarePipeline::shader_cache_stats() const noexcept {
    ProdGxShaderCacheStats st{};
    st.capacity       = shader_cache_cap_;
    st.entries        = shader_lru_.size();
    st.total_compiles = shader_compiles_;
    st.cache_hits     = shader_hits_;
    st.cache_misses   = shader_misses_;
    return st;
}

} // namespace vj::gfx
