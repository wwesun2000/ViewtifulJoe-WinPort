#include "vj_decomp_sdk_math_bridge.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_vec_operations() {
    using B = vj::decompiled::VjDecompSdkMathBridge;
    const vj::decompiled::SdkMathVec3 a{1.0f, 2.0f, 3.0f};
    const vj::decompiled::SdkMathVec3 b{4.0f, -5.0f, 6.0f};

    const auto sum = B::ps_vec_add(a, b);
    VJ_EXPECT(std::fabs(sum.x - 5.0f) < 1e-5f && std::fabs(sum.y - (-3.0f)) < 1e-5f && std::fabs(sum.z - 9.0f) < 1e-5f);

    const auto diff = B::ps_vec_subtract(b, a);
    VJ_EXPECT(std::fabs(diff.x - 3.0f) < 1e-5f && std::fabs(diff.y - (-7.0f)) < 1e-5f);

    const auto sc = B::ps_vec_scale(a, 2.5f);
    VJ_EXPECT(std::fabs(sc.x - 2.5f) < 1e-5f && std::fabs(sc.z - 7.5f) < 1e-5f);

    const auto n = B::ps_vec_normalize(vj::decompiled::SdkMathVec3{3.0f, 4.0f, 0.0f});
    VJ_EXPECT(std::fabs(n.x - 0.6f) < 1e-5f && std::fabs(n.y - 0.8f) < 1e-5f);

    VJ_EXPECT(std::fabs(B::ps_vec_dot_product(a, b) - 12.0f) < 1e-5f);

    const auto cx = B::ps_vec_cross_product({1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    VJ_EXPECT(std::fabs(cx.x) < 1e-5f && std::fabs(cx.y) < 1e-5f && std::fabs(cx.z - 1.0f) < 1e-5f);
}

void test_matrix_concat_inverse_and_look_at() {
    using B = vj::decompiled::VjDecompSdkMathBridge;

    const auto view = B::c_mtx_look_at({10.0f, 5.0f, 20.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 2.0f, 0.0f});
    vj::decompiled::SdkMathMtx34 inv{};
    VJ_EXPECT(B::ps_mtx_inverse(view, inv));

    // M * M^-1 == Identity within 1e-4 tolerance
    const auto prod = B::ps_mtx_concat(view, inv);
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            const float expected = (r == c) ? 1.0f : 0.0f;
            VJ_EXPECT(std::fabs(prod.m[r][c] - expected) < 1e-4f);
        }
    }

    // Singular matrix inversion returns false
    vj::decompiled::SdkMathMtx34 singular{};
    VJ_EXPECT(!B::ps_mtx_inverse(singular, inv));
}

void test_perspective_light_ortho_and_be_roundtrip() {
    using B = vj::decompiled::VjDecompSdkMathBridge;

    // 16:9 and 21:9 perspective + light perspective aspect scaling
    const auto p43  = B::c_mtx_perspective(60.0f, 4.0f / 3.0f, 1.0f, 1000.0f);
    const auto p169 = B::c_mtx_perspective(60.0f, 16.0f / 9.0f, 1.0f, 1000.0f);
    VJ_EXPECT(std::fabs(p43.m[1][1] - p169.m[1][1]) < 1e-5f);
    VJ_EXPECT(p169.m[0][0] < p43.m[0][0]); // wider aspect narrows X projection scale
    VJ_EXPECT(std::fabs(p169.m[3][2] - (-1.0f)) < 1e-5f);

    const auto lp169 = B::c_mtx_light_perspective(45.0f, 16.0f / 9.0f, 0.5f, -0.5f, 0.5f, 0.5f);
    const auto lp219 = B::c_mtx_light_perspective(45.0f, 21.0f / 9.0f, 0.5f, -0.5f, 0.5f, 0.5f);
    VJ_EXPECT(lp219.m[0][0] < lp169.m[0][0]);
    VJ_EXPECT(std::fabs(lp169.m[0][2] - (-0.5f)) < 1e-5f);
    VJ_EXPECT(std::fabs(lp169.m[2][2] - (-1.0f)) < 1e-5f);

    // Ortho projection checks
    const auto ortho = B::c_mtx_ortho(0.0f, 480.0f, 0.0f, 640.0f, 0.0f, 100.0f);
    VJ_EXPECT(std::fabs(ortho.m[0][0] - (2.0f / 640.0f)) < 1e-6f);
    VJ_EXPECT(std::fabs(ortho.m[3][3] - 1.0f) < 1e-6f);

    // Big-Endian MEM1 roundtrips for BeMtx34 (48B) & BeMtx44 (64B)
    std::array<uint8_t, 128u> mem{};
    VJ_EXPECT(B::write_be_mtx34(mem, 0u, lp169));
    VJ_EXPECT(B::write_be_mtx44(mem, 64u, p169));

    vj::decompiled::SdkMathMtx34 rt34{};
    vj::decompiled::SdkMathMtx44 rt44{};
    VJ_EXPECT(B::read_be_mtx34(mem, 0u, rt34));
    VJ_EXPECT(B::read_be_mtx44(mem, 64u, rt44));
    VJ_EXPECT(std::fabs(rt34.m[0][0] - lp169.m[0][0]) < 1e-6f);
    VJ_EXPECT(std::fabs(rt34.m[2][2] - lp169.m[2][2]) < 1e-6f);
    VJ_EXPECT(std::fabs(rt44.m[0][0] - p169.m[0][0]) < 1e-6f);
    VJ_EXPECT(std::fabs(rt44.m[2][3] - p169.m[2][3]) < 1e-6f);

    // Out-of-bounds MEM1 write rejected
    VJ_EXPECT(!B::write_be_mtx44(mem, 100u, p169));
}

} // namespace

int main() {
    test_vec_operations();
    test_matrix_concat_inverse_and_look_at();
    test_perspective_light_ortho_and_be_roundtrip();

    std::cout << "test_decomp_sdk_math_bridge: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
