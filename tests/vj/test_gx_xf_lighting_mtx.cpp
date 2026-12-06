#include "runtime/vj_gx_xf_lighting_mtx.hpp"

#include <cmath>
#include <iostream>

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

void test_matrix_memory_and_tangent_basis() {
    using namespace vj::runtime;
    VjGxXfLightingMtx xf;

    // Load 3x4 translation + scale matrix into row 12 (slot 4)
    const std::array<float, 12u> m34 = {
        2.0f, 0.0f, 0.0f, 10.0f,
        0.0f, 3.0f, 0.0f, -5.0f,
        0.0f, 0.0f, 4.0f, 2.0f
    };
    CHECK(xf.load_pos_mtx_3x4(12u, m34));
    CHECK(!xf.load_pos_mtx_3x4(254u, m34)); // out-of-bounds guard

    const auto row13 = xf.read_pos_mtx_row(13u);
    CHECK(near_f(row13[1], 3.0f) && near_f(row13[3], -5.0f));

    const auto p = xf.transform_position(12u, GxXfVec3{1.0f, 2.0f, 3.0f});
    CHECK(near_f(p.x, 12.0f));
    CHECK(near_f(p.y, 1.0f));
    CHECK(near_f(p.z, 14.0f));

    // Load 90-degree Z rotation scaled by 5 into normal matrix row 9 -> normalized output must have unit length
    const std::array<float, 9u> m33 = {
        0.0f, -5.0f, 0.0f,
        5.0f,  0.0f, 0.0f,
        0.0f,  0.0f, 5.0f
    };
    CHECK(xf.load_nrm_mtx_3x3(9u, m33));
    CHECK(!xf.load_nrm_mtx_3x3(94u, m33));

    const auto basis = xf.transform_tangent_basis(
        9u,
        GxXfVec3{1.0f, 0.0f, 0.0f},
        GxXfVec3{0.0f, 1.0f, 0.0f},
        GxXfVec3{0.0f, 0.0f, 1.0f},
        true
    );
    CHECK(near_f(basis.normal.x, 0.0f) && near_f(basis.normal.y, 1.0f) && near_f(basis.normal.z, 0.0f));
    CHECK(near_f(basis.tangent.x, -1.0f) && near_f(basis.tangent.y, 0.0f) && near_f(basis.tangent.z, 0.0f));
    CHECK(near_f(basis.binormal.x, 0.0f) && near_f(basis.binormal.y, 0.0f) && near_f(basis.binormal.z, 1.0f));

    // Check unnormalized normal preserves scale 5
    const auto raw_n = xf.transform_normal(9u, GxXfVec3{1.0f, 0.0f, 0.0f}, false);
    CHECK(near_f(raw_n.y, 5.0f));
}

void test_multi_light_diffuse_and_spot_attenuation() {
    using namespace vj::runtime;
    VjGxXfLightingMtx xf;

    // Light 0: red point light directly above at (0, 2, 0), distance attenuation 1 / (1 + 0.5*d) -> at d=2, attn=0.5
    GxXfLight l0{};
    l0.color = {1.0f, 0.0f, 0.0f, 1.0f};
    l0.position = {0.0f, 2.0f, 0.0f};
    l0.direction = {0.0f, -1.0f, 0.0f};
    l0.a0 = 1.0f; l0.a1 = 0.0f; l0.a2 = 0.0f;
    l0.k0 = 1.0f; l0.k1 = 0.5f; l0.k2 = 0.0f;
    CHECK(xf.set_light(0u, l0));

    // Light 1: green light at (0, 2, 0) with cosine spot a1=1, pointing straight down -> cos=1 -> attn=1.0
    GxXfLight l1{};
    l1.color = {0.0f, 0.8f, 0.0f, 1.0f};
    l1.position = {0.0f, 2.0f, 0.0f};
    l1.direction = {0.0f, -1.0f, 0.0f};
    l1.a0 = 0.0f; l1.a1 = 1.0f; l1.a2 = 0.0f;
    l1.k0 = 1.0f; l1.k1 = 0.0f; l1.k2 = 0.0f;
    CHECK(xf.set_light(1u, l1));

    // Light 2: blue light behind surface (0, -2, 0) -> clamped to 0 by DiffuseFn::Clamp
    GxXfLight l2{};
    l2.color = {0.0f, 0.0f, 1.0f, 1.0f};
    l2.position = {0.0f, -2.0f, 0.0f};
    l2.direction = {0.0f, 1.0f, 0.0f};
    CHECK(xf.set_light(2u, l2));
    CHECK(!xf.set_light(8u, l2));

    GxXfColorChannel ch0{};
    ch0.lighting_enabled = true;
    ch0.light_mask = 0x07u; // lights 0, 1, 2
    ch0.diffuse_fn = GxXfDiffuseFn::Clamp;
    ch0.attn_fn = GxXfAttnFn::Spot;
    ch0.ambient = {0.1f, 0.1f, 0.1f, 1.0f};
    ch0.material = {1.0f, 1.0f, 1.0f, 1.0f};
    CHECK(xf.set_channel(0u, ch0));
    CHECK(!xf.set_channel(2u, ch0));

    const auto c = xf.evaluate_channel_color(0u, GxXfVec3{0.0f, 0.0f, 0.0f}, GxXfVec3{0.0f, 1.0f, 0.0f});
    CHECK(near_f(c.r, 0.6f)); // 0.1 ambient + 1.0 * 0.5
    CHECK(near_f(c.g, 0.9f)); // 0.1 ambient + 0.8 * 1.0
    CHECK(near_f(c.b, 0.1f)); // 0.1 ambient + 0 (backfacing clamped)
    CHECK(near_f(c.a, 1.0f));

    // Material modulation scales final lit color
    ch0.material = {0.5f, 0.5f, 1.0f, 0.75f};
    CHECK(xf.set_channel(0u, ch0));
    const auto cm = xf.evaluate_channel_color(0u, GxXfVec3{0.0f, 0.0f, 0.0f}, GxXfVec3{0.0f, 1.0f, 0.0f});
    CHECK(near_f(cm.r, 0.3f));
    CHECK(near_f(cm.g, 0.45f));
    CHECK(near_f(cm.b, 0.1f));
    CHECK(near_f(cm.a, 0.75f));

    // Lighting disabled returns raw material color directly
    ch0.lighting_enabled = false;
    CHECK(xf.set_channel(0u, ch0));
    const auto cd = xf.evaluate_channel_color(0u, GxXfVec3{0.0f, 0.0f, 0.0f}, GxXfVec3{0.0f, 1.0f, 0.0f});
    CHECK(near_f(cd.r, 0.5f) && near_f(cd.g, 0.5f) && near_f(cd.b, 1.0f) && near_f(cd.a, 0.75f));

    // Specular attenuation mode check
    GxXfColorChannel ch1{};
    ch1.lighting_enabled = true;
    ch1.light_mask = 0x02u; // light 1
    ch1.diffuse_fn = GxXfDiffuseFn::None;
    ch1.attn_fn = GxXfAttnFn::Specular;
    ch1.ambient = {0.0f, 0.0f, 0.0f, 1.0f};
    ch1.material = {1.0f, 1.0f, 1.0f, 1.0f};
    CHECK(xf.set_channel(1u, ch1));
    const auto cs = xf.evaluate_channel_color(1u, GxXfVec3{0.0f, 0.0f, 0.0f}, GxXfVec3{0.0f, -1.0f, 0.0f});
    CHECK(near_f(cs.g, 0.8f));
}

} // namespace

int main() {
    test_matrix_memory_and_tangent_basis();
    test_multi_light_diffuse_and_spot_attenuation();

    std::cout << "VjGxXfLightingMtx tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
