#include "vj_recomp_v11_hot_gx_vtx_batch.hpp"

#include <bit>
#include <cmath>

namespace vj {
namespace {

[[nodiscard]] uint32_t comp_size(VjV11GxCompType t) noexcept {
    switch (t) {
        case VjV11GxCompType::None: return 0u;
        case VjV11GxCompType::U8: return 1u;
        case VjV11GxCompType::S16: return 2u;
        case VjV11GxCompType::U16: return 2u;
        case VjV11GxCompType::F32: return 4u;
    }
    return 0u;
}

[[nodiscard]] float read_comp(const uint8_t*& p, VjV11GxCompType t, float scale) noexcept {
    switch (t) {
        case VjV11GxCompType::U8: {
            const float v = static_cast<float>(p[0]) * scale;
            p += 1u;
            return v;
        }
        case VjV11GxCompType::S16: {
            const uint16_t raw = static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | p[1]);
            p += 2u;
            return static_cast<float>(static_cast<int16_t>(raw)) * scale;
        }
        case VjV11GxCompType::U16: {
            const uint16_t raw = static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | p[1]);
            p += 2u;
            return static_cast<float>(raw) * scale;
        }
        case VjV11GxCompType::F32: {
            const uint32_t bits =
                (static_cast<uint32_t>(p[0]) << 24u) |
                (static_cast<uint32_t>(p[1]) << 16u) |
                (static_cast<uint32_t>(p[2]) << 8u) |
                static_cast<uint32_t>(p[3]);
            p += 4u;
            return std::bit_cast<float>(bits);
        }
        case VjV11GxCompType::None:
            return 0.0f;
    }
    return 0.0f;
}

[[nodiscard]] float frac_scale(uint8_t frac) noexcept {
    const uint8_t clamped = (frac > 24u) ? 24u : frac;
    return 1.0f / static_cast<float>(1u << clamped);
}

} // namespace

uint32_t VjV11GxVertexFormat::stride_bytes() const noexcept {
    uint32_t s = has_mtx_idx ? 1u : 0u;
    s += comp_size(pos_type) * 3u;
    s += comp_size(nrm_type) * 3u;
    s += comp_size(uv_type) * 2u;
    s += has_rgba8 ? 4u : 0u;
    return s;
}

VjV11HotGxVtxBatch::VjV11HotGxVtxBatch(size_t initial_vtx_reserve, size_t initial_idx_reserve) {
    vertices_.reserve(initial_vtx_reserve);
    indices_.reserve(initial_idx_reserve);
}

void VjV11HotGxVtxBatch::clear_batch() noexcept {
    vertices_.clear();
    indices_.clear();
}

bool VjV11HotGxVtxBatch::decode_and_expand(
    VjV11GxPrimitive prim,
    const VjV11GxVertexFormat& fmt,
    const uint8_t* fifo_bytes,
    size_t fifo_size,
    uint16_t vertex_count) {
    const uint32_t stride = fmt.stride_bytes();
    if (stride == 0u || fmt.pos_type == VjV11GxCompType::None) {
        return false;
    }
    if (vertex_count == 0u) {
        return true;
    }
    if (fifo_bytes == nullptr) {
        return false;
    }
    const size_t required = static_cast<size_t>(vertex_count) * static_cast<size_t>(stride);
    if (required > fifo_size) {
        return false;
    }

    const uint32_t base_vtx = static_cast<uint32_t>(vertices_.size());
    const float pos_scale = frac_scale(fmt.pos_frac);
    const float nrm_scale = frac_scale(fmt.nrm_frac);
    const float uv_scale = frac_scale(fmt.uv_frac);

    const uint8_t* p = fifo_bytes;
    for (uint16_t i = 0u; i < vertex_count; ++i) {
        VjV11GxVertex v{};
        if (fmt.has_mtx_idx) {
            v.mtx_idx = *p++;
        }
        v.px = read_comp(p, fmt.pos_type, pos_scale);
        v.py = read_comp(p, fmt.pos_type, pos_scale);
        v.pz = read_comp(p, fmt.pos_type, pos_scale);
        if (fmt.nrm_type != VjV11GxCompType::None) {
            v.nx = read_comp(p, fmt.nrm_type, nrm_scale);
            v.ny = read_comp(p, fmt.nrm_type, nrm_scale);
            v.nz = read_comp(p, fmt.nrm_type, nrm_scale);
        }
        if (fmt.uv_type != VjV11GxCompType::None) {
            v.u = read_comp(p, fmt.uv_type, uv_scale);
            v.v = read_comp(p, fmt.uv_type, uv_scale);
        }
        if (fmt.has_rgba8) {
            constexpr float kInv255 = 1.0f / 255.0f;
            v.r = static_cast<float>(p[0]) * kInv255;
            v.g = static_cast<float>(p[1]) * kInv255;
            v.b = static_cast<float>(p[2]) * kInv255;
            v.a = static_cast<float>(p[3]) * kInv255;
            p += 4u;
        }
        vertices_.push_back(v);
    }

    switch (prim) {
        case VjV11GxPrimitive::Triangles: {
            const uint32_t n = (vertex_count / 3u) * 3u;
            for (uint32_t i = 0u; i < n; ++i) {
                indices_.push_back(base_vtx + i);
            }
            break;
        }
        case VjV11GxPrimitive::TriangleStrip: {
            for (uint32_t i = 2u; i < vertex_count; ++i) {
                if ((i & 1u) == 0u) {
                    indices_.push_back(base_vtx + i - 2u);
                    indices_.push_back(base_vtx + i - 1u);
                    indices_.push_back(base_vtx + i);
                } else {
                    indices_.push_back(base_vtx + i - 1u);
                    indices_.push_back(base_vtx + i - 2u);
                    indices_.push_back(base_vtx + i);
                }
            }
            break;
        }
        case VjV11GxPrimitive::TriangleFan: {
            for (uint32_t i = 2u; i < vertex_count; ++i) {
                indices_.push_back(base_vtx);
                indices_.push_back(base_vtx + i - 1u);
                indices_.push_back(base_vtx + i);
            }
            break;
        }
        case VjV11GxPrimitive::Quads: {
            const uint32_t quads = vertex_count / 4u;
            for (uint32_t q = 0u; q < quads; ++q) {
                const uint32_t b = base_vtx + q * 4u;
                indices_.push_back(b + 0u);
                indices_.push_back(b + 1u);
                indices_.push_back(b + 2u);
                indices_.push_back(b + 0u);
                indices_.push_back(b + 2u);
                indices_.push_back(b + 3u);
            }
            break;
        }
    }
    return true;
}

void VjV11HotGxVtxBatch::transform_palette_batch(const VjV11GxMatrix3x4* palette, size_t palette_count) noexcept {
    if (palette == nullptr || palette_count == 0u) {
        return;
    }
    for (auto& v : vertices_) {
        const size_t idx = (static_cast<size_t>(v.mtx_idx) < palette_count) ? static_cast<size_t>(v.mtx_idx) : 0u;
        const auto& m = palette[idx].m;
        const float px = m[0] * v.px + m[1] * v.py + m[2] * v.pz + m[3];
        const float py = m[4] * v.px + m[5] * v.py + m[6] * v.pz + m[7];
        const float pz = m[8] * v.px + m[9] * v.py + m[10] * v.pz + m[11];
        v.px = px;
        v.py = py;
        v.pz = pz;

        const float nx = m[0] * v.nx + m[1] * v.ny + m[2] * v.nz;
        const float ny = m[4] * v.nx + m[5] * v.ny + m[6] * v.nz;
        const float nz = m[8] * v.nx + m[9] * v.ny + m[10] * v.nz;
        const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len > 1.0e-6f) {
            v.nx = nx / len;
            v.ny = ny / len;
            v.nz = nz / len;
        }
    }
}

} // namespace vj
