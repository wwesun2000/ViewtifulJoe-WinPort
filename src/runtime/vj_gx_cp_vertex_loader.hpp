#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Flipper GX CP Quantized Vertex Loader
// Converts U8/S8/U16/S16/F32 fixed-point attributes + RGBA565/4444/6666/8888
// colors into 48-byte aligned vj::GXVertex records.
// Standalone C++20; uses distinct GxCpVtx* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "gfx/vj_gx_types.hpp"

namespace vj::runtime {

static_assert(sizeof(vj::GXVertex) == 48u, "vj::GXVertex must remain 48-byte stride");

enum class GxCpVtxCompType : uint8_t {
    U8 = 0u,
    S8 = 1u,
    U16 = 2u,
    S16 = 3u,
    F32 = 4u
};

enum class GxCpVtxColorFmt : uint8_t {
    None = 0u,
    Rgb565 = 1u,
    Rgb888 = 2u,
    Rgbx8888 = 3u,
    Rgba4444 = 4u,
    Rgba6666 = 5u,
    Rgba8888 = 6u
};

struct GxCpVtxAttrDesc {
    bool enabled = false;
    uint8_t comp_count = 3u;
    GxCpVtxCompType comp_type = GxCpVtxCompType::F32;
    uint8_t frac_bits = 0u;
};

struct GxCpVtxLayout {
    GxCpVtxAttrDesc pos{true, 3u, GxCpVtxCompType::F32, 0u};
    GxCpVtxAttrDesc nrm{false, 3u, GxCpVtxCompType::S8, 6u};
    GxCpVtxColorFmt color0 = GxCpVtxColorFmt::None;
    GxCpVtxAttrDesc uv0{false, 2u, GxCpVtxCompType::U16, 8u};
};

struct GxCpVtxLoadResult {
    bool ok = false;
    size_t vertices_decoded = 0u;
    size_t bytes_consumed = 0u;
    size_t stride_bytes = 0u;
};

class VjGxCpVertexLoader {
public:
    [[nodiscard]] static size_t comp_size_bytes(GxCpVtxCompType t) noexcept;
    [[nodiscard]] static size_t color_size_bytes(GxCpVtxColorFmt fmt) noexcept;
    [[nodiscard]] static size_t compute_vertex_stride(const GxCpVtxLayout& layout) noexcept;

    [[nodiscard]] static float dequantize_scalar(
        const uint8_t* be_bytes,
        GxCpVtxCompType comp_type,
        uint8_t frac_bits
    ) noexcept;

    static void decode_color_rgba(
        const uint8_t* be_bytes,
        GxCpVtxColorFmt fmt,
        float out_rgba[4]
    ) noexcept;

    [[nodiscard]] static bool decode_vertex(
        std::span<const uint8_t> src,
        const GxCpVtxLayout& layout,
        vj::GXVertex& out_vtx
    ) noexcept;

    [[nodiscard]] static GxCpVtxLoadResult decode_stream(
        std::span<const uint8_t> src,
        const GxCpVtxLayout& layout,
        size_t vertex_count,
        std::vector<vj::GXVertex>& out_vertices
    );
};

} // namespace vj::runtime
