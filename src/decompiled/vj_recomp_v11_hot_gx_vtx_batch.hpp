#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace vj {

// Fast GX FIFO Vertex & Matrix-Palette Skinning Batcher (VjV11).
// Reserve-once buffers for zero steady-state heap reallocations; header-clean.

enum class VjV11GxCompType : uint8_t {
    None = 0u,
    U8 = 1u,
    S16 = 2u,
    U16 = 3u,
    F32 = 4u
};

enum class VjV11GxPrimitive : uint8_t {
    Quads = 0x80u,
    Triangles = 0x90u,
    TriangleStrip = 0x98u,
    TriangleFan = 0xA0u
};

struct VjV11GxVertexFormat {
    bool has_mtx_idx = false;
    VjV11GxCompType pos_type = VjV11GxCompType::F32;
    uint8_t pos_frac = 0u;
    VjV11GxCompType nrm_type = VjV11GxCompType::None;
    uint8_t nrm_frac = 0u;
    VjV11GxCompType uv_type = VjV11GxCompType::None;
    uint8_t uv_frac = 0u;
    bool has_rgba8 = false;

    [[nodiscard]] uint32_t stride_bytes() const noexcept;
};

struct VjV11GxVertex {
    float px = 0.0f, py = 0.0f, pz = 0.0f;
    float nx = 0.0f, ny = 0.0f, nz = 1.0f;
    float u = 0.0f, v = 0.0f;
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
    uint8_t mtx_idx = 0u;
};

struct VjV11GxMatrix3x4 {
    std::array<float, 12> m = {1,0,0,0, 0,1,0,0, 0,0,1,0};
};

class VjV11HotGxVtxBatch {
public:
    explicit VjV11HotGxVtxBatch(size_t initial_vtx_reserve = 4096u, size_t initial_idx_reserve = 8192u);

    void clear_batch() noexcept;

    // Decodes big-endian GX FIFO vertex stream and expands strip/fan/quads into triangle indices.
    [[nodiscard]] bool decode_and_expand(
        VjV11GxPrimitive prim,
        const VjV11GxVertexFormat& fmt,
        const uint8_t* fifo_bytes,
        size_t fifo_size,
        uint16_t vertex_count);

    // Applies 3x4 position & normal matrix-palette transforms to all vertices in the current batch.
    void transform_palette_batch(const VjV11GxMatrix3x4* palette, size_t palette_count) noexcept;

    [[nodiscard]] const std::vector<VjV11GxVertex>& vertices() const noexcept { return vertices_; }
    [[nodiscard]] const std::vector<uint32_t>& indices() const noexcept { return indices_; }
    [[nodiscard]] size_t vertex_capacity() const noexcept { return vertices_.capacity(); }
    [[nodiscard]] size_t index_capacity() const noexcept { return indices_.capacity(); }

private:
    std::vector<VjV11GxVertex> vertices_;
    std::vector<uint32_t> indices_;
};

} // namespace vj
