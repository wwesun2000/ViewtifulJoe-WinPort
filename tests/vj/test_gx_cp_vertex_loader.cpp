#include "runtime/vj_gx_cp_vertex_loader.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

bool near_f(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

void push_be16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void test_fixed_point_and_stride_alignment() {
    using namespace vj::runtime;
    CHECK(sizeof(vj::GXVertex) == 48u);
    CHECK(alignof(vj::GXVertex) == 4u);

    GxCpVtxLayout layout{};
    layout.pos = {true, 3u, GxCpVtxCompType::S16, 4u};  // 6 bytes
    layout.nrm = {true, 3u, GxCpVtxCompType::S8, 6u};   // 3 bytes (S8/64)
    layout.color0 = GxCpVtxColorFmt::Rgb565;            // 2 bytes
    layout.uv0 = {true, 2u, GxCpVtxCompType::U16, 8u};  // 4 bytes
    CHECK(VjGxCpVertexLoader::compute_vertex_stride(layout) == 15u);

    std::vector<uint8_t> raw;
    // Vertex 0
    push_be16(raw, static_cast<uint16_t>(int16_t{24}));  // 1.5
    push_be16(raw, static_cast<uint16_t>(int16_t{-40})); // -2.5
    push_be16(raw, static_cast<uint16_t>(int16_t{8}));   // 0.5
    raw.push_back(static_cast<uint8_t>(int8_t{64}));     // 1.0
    raw.push_back(static_cast<uint8_t>(int8_t{-32}));    // -0.5
    raw.push_back(static_cast<uint8_t>(int8_t{0}));      // 0.0
    push_be16(raw, 0xF800u);                             // RGB565 pure red
    push_be16(raw, 128u);                                // 0.5
    push_be16(raw, 256u);                                // 1.0

    // Vertex 1
    push_be16(raw, static_cast<uint16_t>(int16_t{-16})); // -1.0
    push_be16(raw, static_cast<uint16_t>(int16_t{32}));  // 2.0
    push_be16(raw, static_cast<uint16_t>(int16_t{0}));   // 0.0
    raw.push_back(static_cast<uint8_t>(int8_t{0}));
    raw.push_back(static_cast<uint8_t>(int8_t{64}));     // 1.0
    raw.push_back(static_cast<uint8_t>(int8_t{0}));
    push_be16(raw, 0x07E0u);                             // RGB565 pure green
    push_be16(raw, 64u);                                 // 0.25
    push_be16(raw, 192u);                                // 0.75

    std::vector<vj::GXVertex> verts;
    const auto res = VjGxCpVertexLoader::decode_stream(raw, layout, 2u, verts);
    CHECK(res.ok);
    CHECK(res.vertices_decoded == 2u);
    CHECK(res.bytes_consumed == 30u);
    CHECK(res.stride_bytes == 15u);
    CHECK(verts.size() == 2u);

    CHECK(near_f(verts[0].pos[0], 1.5f));
    CHECK(near_f(verts[0].pos[1], -2.5f));
    CHECK(near_f(verts[0].pos[2], 0.5f));
    CHECK(near_f(verts[0].nrm[0], 1.0f));
    CHECK(near_f(verts[0].nrm[1], -0.5f));
    CHECK(near_f(verts[0].color0[0], 1.0f) && near_f(verts[0].color0[1], 0.0f) && near_f(verts[0].color0[2], 0.0f) && near_f(verts[0].color0[3], 1.0f));
    CHECK(near_f(verts[0].uv0[0], 0.5f) && near_f(verts[0].uv0[1], 1.0f));

    CHECK(near_f(verts[1].pos[0], -1.0f) && near_f(verts[1].pos[1], 2.0f));
    CHECK(near_f(verts[1].color0[0], 0.0f) && near_f(verts[1].color0[1], 1.0f) && near_f(verts[1].color0[2], 0.0f));
    CHECK(near_f(verts[1].uv0[0], 0.25f) && near_f(verts[1].uv0[1], 0.75f));

    // Truncated stream rejected cleanly
    const auto fail_res = VjGxCpVertexLoader::decode_stream(std::span<const uint8_t>(raw.data(), 20u), layout, 2u, verts);
    CHECK(!fail_res.ok);
    CHECK(verts.size() == 2u);
}

void test_color_formats_expansion() {
    using namespace vj::runtime;
    float rgba[4]{};

    // RGBA4444: 0xF05A -> R=1.0, G=0.0, B=5/15=1/3, A=10/15=2/3
    const uint8_t c4444[2] = {0xF0u, 0x5Au};
    VjGxCpVertexLoader::decode_color_rgba(c4444, GxCpVtxColorFmt::Rgba4444, rgba);
    CHECK(near_f(rgba[0], 1.0f));
    CHECK(near_f(rgba[1], 0.0f));
    CHECK(near_f(rgba[2], 1.0f / 3.0f));
    CHECK(near_f(rgba[3], 2.0f / 3.0f));

    // RGBA8888
    const uint8_t c8888[4] = {0xFFu, 0x80u, 0x00u, 0x40u};
    VjGxCpVertexLoader::decode_color_rgba(c8888, GxCpVtxColorFmt::Rgba8888, rgba);
    CHECK(near_f(rgba[0], 1.0f));
    CHECK(near_f(rgba[1], 128.0f / 255.0f));
    CHECK(near_f(rgba[2], 0.0f));
    CHECK(near_f(rgba[3], 64.0f / 255.0f));

    // RGBX8888 ignores trailing byte and sets alpha=1.0
    const uint8_t crgbx[4] = {0x00u, 0xFFu, 0x00u, 0x00u};
    VjGxCpVertexLoader::decode_color_rgba(crgbx, GxCpVtxColorFmt::Rgbx8888, rgba);
    CHECK(near_f(rgba[1], 1.0f) && near_f(rgba[3], 1.0f));

    // RGBA6666: max 6-bit R (63), 0 G, 63 B, 0 A -> 0xFC0FC0
    const uint8_t c6666[3] = {0xFCu, 0x0Fu, 0xC0u};
    VjGxCpVertexLoader::decode_color_rgba(c6666, GxCpVtxColorFmt::Rgba6666, rgba);
    CHECK(near_f(rgba[0], 1.0f) && near_f(rgba[1], 0.0f) && near_f(rgba[2], 1.0f) && near_f(rgba[3], 0.0f));

    // U8 with frac_bits=2: 100 / 4 = 25.0
    const uint8_t u8v[1] = {100u};
    CHECK(near_f(VjGxCpVertexLoader::dequantize_scalar(u8v, GxCpVtxCompType::U8, 2u), 25.0f));
}

} // namespace

int main() {
    test_fixed_point_and_stride_alignment();
    test_color_formats_expansion();

    std::cout << "VjGxCpVertexLoader tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
