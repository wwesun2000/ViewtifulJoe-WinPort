#include "runtime/vj_gx_cp_vertex_loader.hpp"

#include <bit>
#include <cmath>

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

[[nodiscard]] float expand_bits_to_norm(uint32_t val, uint32_t bits) noexcept {
    const uint32_t max_val = (uint32_t{1u} << bits) - 1u;
    return static_cast<float>(val & max_val) / static_cast<float>(max_val);
}

} // namespace

size_t VjGxCpVertexLoader::comp_size_bytes(GxCpVtxCompType t) noexcept {
    switch (t) {
        case GxCpVtxCompType::U8:
        case GxCpVtxCompType::S8:
            return 1u;
        case GxCpVtxCompType::U16:
        case GxCpVtxCompType::S16:
            return 2u;
        case GxCpVtxCompType::F32:
            return 4u;
    }
    return 4u;
}

size_t VjGxCpVertexLoader::color_size_bytes(GxCpVtxColorFmt fmt) noexcept {
    switch (fmt) {
        case GxCpVtxColorFmt::None:     return 0u;
        case GxCpVtxColorFmt::Rgb565:   return 2u;
        case GxCpVtxColorFmt::Rgb888:   return 3u;
        case GxCpVtxColorFmt::Rgbx8888: return 4u;
        case GxCpVtxColorFmt::Rgba4444: return 2u;
        case GxCpVtxColorFmt::Rgba6666: return 3u;
        case GxCpVtxColorFmt::Rgba8888: return 4u;
    }
    return 0u;
}

size_t VjGxCpVertexLoader::compute_vertex_stride(const GxCpVtxLayout& layout) noexcept {
    size_t stride = 0u;
    if (layout.pos.enabled) {
        stride += static_cast<size_t>(layout.pos.comp_count) * comp_size_bytes(layout.pos.comp_type);
    }
    if (layout.nrm.enabled) {
        stride += static_cast<size_t>(layout.nrm.comp_count) * comp_size_bytes(layout.nrm.comp_type);
    }
    stride += color_size_bytes(layout.color0);
    if (layout.uv0.enabled) {
        stride += static_cast<size_t>(layout.uv0.comp_count) * comp_size_bytes(layout.uv0.comp_type);
    }
    return stride;
}

float VjGxCpVertexLoader::dequantize_scalar(
    const uint8_t* be_bytes,
    GxCpVtxCompType comp_type,
    uint8_t frac_bits
) noexcept {
    if (comp_type == GxCpVtxCompType::F32) {
        return std::bit_cast<float>(read_be32(be_bytes));
    }
    const float scale = (frac_bits == 0u) ? 1.0f : std::ldexp(1.0f, -static_cast<int>(frac_bits & 31u));
    switch (comp_type) {
        case GxCpVtxCompType::U8:
            return static_cast<float>(be_bytes[0]) * scale;
        case GxCpVtxCompType::S8:
            return static_cast<float>(static_cast<int8_t>(be_bytes[0])) * scale;
        case GxCpVtxCompType::U16:
            return static_cast<float>(read_be16(be_bytes)) * scale;
        case GxCpVtxCompType::S16:
            return static_cast<float>(static_cast<int16_t>(read_be16(be_bytes))) * scale;
        case GxCpVtxCompType::F32:
            break;
    }
    return 0.0f;
}

void VjGxCpVertexLoader::decode_color_rgba(
    const uint8_t* be_bytes,
    GxCpVtxColorFmt fmt,
    float out_rgba[4]
) noexcept {
    out_rgba[0] = 1.0f;
    out_rgba[1] = 1.0f;
    out_rgba[2] = 1.0f;
    out_rgba[3] = 1.0f;

    switch (fmt) {
        case GxCpVtxColorFmt::None:
            break;
        case GxCpVtxColorFmt::Rgb565: {
            const uint16_t v = read_be16(be_bytes);
            out_rgba[0] = expand_bits_to_norm((v >> 11u) & 0x1Fu, 5u);
            out_rgba[1] = expand_bits_to_norm((v >> 5u) & 0x3Fu, 6u);
            out_rgba[2] = expand_bits_to_norm(v & 0x1Fu, 5u);
            out_rgba[3] = 1.0f;
            break;
        }
        case GxCpVtxColorFmt::Rgb888: {
            out_rgba[0] = static_cast<float>(be_bytes[0]) / 255.0f;
            out_rgba[1] = static_cast<float>(be_bytes[1]) / 255.0f;
            out_rgba[2] = static_cast<float>(be_bytes[2]) / 255.0f;
            out_rgba[3] = 1.0f;
            break;
        }
        case GxCpVtxColorFmt::Rgbx8888: {
            out_rgba[0] = static_cast<float>(be_bytes[0]) / 255.0f;
            out_rgba[1] = static_cast<float>(be_bytes[1]) / 255.0f;
            out_rgba[2] = static_cast<float>(be_bytes[2]) / 255.0f;
            out_rgba[3] = 1.0f;
            break;
        }
        case GxCpVtxColorFmt::Rgba4444: {
            const uint16_t v = read_be16(be_bytes);
            out_rgba[0] = expand_bits_to_norm((v >> 12u) & 0xFu, 4u);
            out_rgba[1] = expand_bits_to_norm((v >> 8u) & 0xFu, 4u);
            out_rgba[2] = expand_bits_to_norm((v >> 4u) & 0xFu, 4u);
            out_rgba[3] = expand_bits_to_norm(v & 0xFu, 4u);
            break;
        }
        case GxCpVtxColorFmt::Rgba6666: {
            const uint32_t v = (static_cast<uint32_t>(be_bytes[0]) << 16u) |
                               (static_cast<uint32_t>(be_bytes[1]) << 8u) |
                               static_cast<uint32_t>(be_bytes[2]);
            out_rgba[0] = expand_bits_to_norm((v >> 18u) & 0x3Fu, 6u);
            out_rgba[1] = expand_bits_to_norm((v >> 12u) & 0x3Fu, 6u);
            out_rgba[2] = expand_bits_to_norm((v >> 6u) & 0x3Fu, 6u);
            out_rgba[3] = expand_bits_to_norm(v & 0x3Fu, 6u);
            break;
        }
        case GxCpVtxColorFmt::Rgba8888: {
            out_rgba[0] = static_cast<float>(be_bytes[0]) / 255.0f;
            out_rgba[1] = static_cast<float>(be_bytes[1]) / 255.0f;
            out_rgba[2] = static_cast<float>(be_bytes[2]) / 255.0f;
            out_rgba[3] = static_cast<float>(be_bytes[3]) / 255.0f;
            break;
        }
    }
}

bool VjGxCpVertexLoader::decode_vertex(
    std::span<const uint8_t> src,
    const GxCpVtxLayout& layout,
    vj::GXVertex& out_vtx
) noexcept {
    const size_t stride = compute_vertex_stride(layout);
    if (src.size() < stride) {
        return false;
    }

    out_vtx = vj::GXVertex{};
    size_t cursor = 0u;

    if (layout.pos.enabled) {
        const size_t elem = comp_size_bytes(layout.pos.comp_type);
        const uint8_t cnt = (layout.pos.comp_count < 3u) ? layout.pos.comp_count : 3u;
        for (uint8_t c = 0u; c < cnt; ++c) {
            out_vtx.pos[c] = dequantize_scalar(src.data() + cursor + static_cast<size_t>(c) * elem,
                                               layout.pos.comp_type, layout.pos.frac_bits);
        }
        cursor += static_cast<size_t>(layout.pos.comp_count) * elem;
    }

    if (layout.nrm.enabled) {
        const size_t elem = comp_size_bytes(layout.nrm.comp_type);
        const uint8_t cnt = (layout.nrm.comp_count < 3u) ? layout.nrm.comp_count : 3u;
        for (uint8_t c = 0u; c < cnt; ++c) {
            out_vtx.nrm[c] = dequantize_scalar(src.data() + cursor + static_cast<size_t>(c) * elem,
                                               layout.nrm.comp_type, layout.nrm.frac_bits);
        }
        cursor += static_cast<size_t>(layout.nrm.comp_count) * elem;
    }

    if (layout.color0 != GxCpVtxColorFmt::None) {
        decode_color_rgba(src.data() + cursor, layout.color0, out_vtx.color0);
        cursor += color_size_bytes(layout.color0);
    }

    if (layout.uv0.enabled) {
        const size_t elem = comp_size_bytes(layout.uv0.comp_type);
        const uint8_t cnt = (layout.uv0.comp_count < 2u) ? layout.uv0.comp_count : 2u;
        for (uint8_t c = 0u; c < cnt; ++c) {
            out_vtx.uv0[c] = dequantize_scalar(src.data() + cursor + static_cast<size_t>(c) * elem,
                                               layout.uv0.comp_type, layout.uv0.frac_bits);
        }
    }

    return true;
}

GxCpVtxLoadResult VjGxCpVertexLoader::decode_stream(
    std::span<const uint8_t> src,
    const GxCpVtxLayout& layout,
    size_t vertex_count,
    std::vector<vj::GXVertex>& out_vertices
) {
    GxCpVtxLoadResult res{};
    const size_t stride = compute_vertex_stride(layout);
    res.stride_bytes = stride;

    if (stride == 0u || vertex_count == 0u) {
        res.ok = (vertex_count == 0u);
        return res;
    }

    const size_t total_needed = stride * vertex_count;
    if (src.size() < total_needed) {
        res.ok = false;
        return res;
    }

    out_vertices.reserve(out_vertices.size() + vertex_count);
    for (size_t i = 0u; i < vertex_count; ++i) {
        vj::GXVertex v{};
        if (!decode_vertex(src.subspan(i * stride, stride), layout, v)) {
            res.ok = false;
            return res;
        }
        out_vertices.push_back(v);
    }

    res.ok = true;
    res.vertices_decoded = vertex_count;
    res.bytes_consumed = total_needed;
    return res;
}

} // namespace vj::runtime
