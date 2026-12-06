#include "../../src/decompiled/vj_recomp_v11_hot_gx_vtx_batch.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

void push_be_s16(std::vector<uint8_t>& buf, int16_t v) {
    const uint16_t u = static_cast<uint16_t>(v);
    buf.push_back(static_cast<uint8_t>((u >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(u & 0xFFu));
}

void test_strip_fan_quad_winding_and_palette() {
    vj::VjV11HotGxVtxBatch batch(256u, 512u);
    const size_t init_vcap = batch.vertex_capacity();
    const size_t init_icap = batch.index_capacity();

    vj::VjV11GxVertexFormat fmt{};
    fmt.has_mtx_idx = true;
    fmt.pos_type = vj::VjV11GxCompType::S16;
    fmt.pos_frac = 0u;
    fmt.has_rgba8 = true;
    assert(fmt.stride_bytes() == 11u);

    // 4 vertices -> TriangleStrip produces 2 triangles (0,1,2) and (2,1,3)
    std::vector<uint8_t> fifo;
    for (int i = 0; i < 4; ++i) {
        fifo.push_back(static_cast<uint8_t>(i < 2 ? 0 : 1)); // mtx_idx
        push_be_s16(fifo, static_cast<int16_t>(i));
        push_be_s16(fifo, 0);
        push_be_s16(fifo, 0);
        fifo.push_back(255u); fifo.push_back(128u); fifo.push_back(0u); fifo.push_back(255u);
    }

    assert(batch.decode_and_expand(vj::VjV11GxPrimitive::TriangleStrip, fmt, fifo.data(), fifo.size(), 4u));
    assert(batch.vertices().size() == 4u);
    assert(batch.indices().size() == 6u);
    assert(batch.indices()[0] == 0u && batch.indices()[1] == 1u && batch.indices()[2] == 2u);
    assert(batch.indices()[3] == 2u && batch.indices()[4] == 1u && batch.indices()[5] == 3u);

    // Matrix palette transform: mtx 0 translates +10 X, mtx 1 translates +20 Y
    vj::VjV11GxMatrix3x4 pal[2]{};
    pal[0].m[3] = 10.0f;
    pal[1].m[7] = 20.0f;
    batch.transform_palette_batch(pal, 2u);
    assert(std::fabs(batch.vertices()[0].px - 10.0f) < 1.0e-5f);
    assert(std::fabs(batch.vertices()[2].py - 20.0f) < 1.0e-5f);

    // Truncated FIFO bounds rejection
    assert(!batch.decode_and_expand(vj::VjV11GxPrimitive::Quads, fmt, fifo.data(), fifo.size() - 1u, 4u));

    // Steady-state reuse: zero heap reallocations
    batch.clear_batch();
    assert(batch.decode_and_expand(vj::VjV11GxPrimitive::Quads, fmt, fifo.data(), fifo.size(), 4u));
    assert(batch.indices().size() == 6u);
    assert(batch.indices()[3] == 0u && batch.indices()[4] == 2u && batch.indices()[5] == 3u);
    assert(batch.vertex_capacity() == init_vcap);
    assert(batch.index_capacity() == init_icap);

    batch.clear_batch();
    assert(batch.decode_and_expand(vj::VjV11GxPrimitive::TriangleFan, fmt, fifo.data(), fifo.size(), 4u));
    assert(batch.indices()[3] == 0u && batch.indices()[4] == 2u && batch.indices()[5] == 3u);
}

} // namespace

int main() {
    test_strip_fan_quad_winding_and_palette();
    std::cout << "[PASS] test_recomp_v11_hot_gx_vtx_batch (all suites passed)\n";
    return 0;
}
