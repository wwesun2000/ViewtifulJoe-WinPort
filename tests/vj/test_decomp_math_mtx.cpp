// ============================================================================
// Viewtiful Joe WinPort — GX Projection & Matrix Invariant Tests for
// vj_decomp_math_mtx
// ============================================================================

#include "decompiled/vj_decomp_math_mtx.hpp"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

bool near_eq(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

using namespace vj::decompiled;

void test_gx_perspective_and_widescreen_invariants() {
    Mtx44 p43{};
    C_MTXPerspective(p43, 60.0f, kAspect4x3, 1.0f, 1000.0f);

    VJ_CHECK(is_perspective_mtx44(p43));
    VJ_CHECK(near_eq(p43[3][2], -1.0f));
    VJ_CHECK(near_eq(p43[3][3], 0.0f));

    // Flipper GX depth invariant: view-space z=-near -> NDC z=-1.0, z=-far -> NDC z=0.0
    const Vec4 clip_near = MTX44MultVec3(p43, Vec3{0.0f, 0.0f, -1.0f});
    const Vec4 clip_far  = MTX44MultVec3(p43, Vec3{0.0f, 0.0f, -1000.0f});
    VJ_CHECK(near_eq(clip_near.z / clip_near.w, -1.0f));
    VJ_CHECK(near_eq(clip_far.z / clip_far.w, 0.0f));

    // Widen 4:3 -> 16:9 must match direct C_MTXPerspective(60, 16:9, 1, 1000) exactly
    Mtx44 p169_direct{};
    C_MTXPerspective(p169_direct, 60.0f, kAspect16x9, 1.0f, 1000.0f);

    Mtx44 p169_widened = p43;
    VJ_CHECK(widen_perspective_43_to_aspect(p169_widened, kAspect16x9, kAspect4x3));
    for (size_t r = 0u; r < 4u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            VJ_CHECK(near_eq(p169_widened[r][c], p169_direct[r][c], 1e-5f));
        }
    }
}

void test_gx_ortho_invariants_and_widescreen_guard() {
    Mtx44 ortho{};
    C_MTXOrtho(ortho, 0.0f, 480.0f, 0.0f, 640.0f, 0.0f, 100.0f);

    VJ_CHECK(!is_perspective_mtx44(ortho));
    VJ_CHECK(near_eq(ortho[3][3], 1.0f));

    // Top-left (0, 0) -> (-1, +1), bottom-right (640, 480) -> (+1, -1)
    const Vec4 tl = MTX44MultVec3(ortho, Vec3{0.0f, 0.0f, 0.0f});
    const Vec4 br = MTX44MultVec3(ortho, Vec3{640.0f, 480.0f, -100.0f});
    VJ_CHECK(near_eq(tl.x, -1.0f) && near_eq(tl.y, 1.0f) && near_eq(tl.z, -1.0f));
    VJ_CHECK(near_eq(br.x, 1.0f) && near_eq(br.y, -1.0f) && near_eq(br.z, 0.0f));

    // Widescreen scaler must refuse to mutate ortho matrices
    VJ_CHECK(!widen_perspective_43_to_aspect(ortho, kAspect16x9));
}

void test_mtx34_concat_inverse_rot_and_lookat() {
    Mtx34 trans{}, rot{}, combined{}, inv{}, check_id{};
    PSMTXTrans(trans, 10.0f, -5.0f, 20.0f);
    PSMTXRotRad(rot, 'y', kPi * 0.5f);
    PSMTXConcat(trans, rot, combined);

    // Point (1, 0, 0) rotated +90deg around Y -> (0, 0, -1), then translated -> (10, -5, 19)
    const Vec3 p = PSMTXMultVec(combined, Vec3{1.0f, 0.0f, 0.0f});
    VJ_CHECK(near_eq(p.x, 10.0f) && near_eq(p.y, -5.0f) && near_eq(p.z, 19.0f));

    VJ_CHECK(PSMTXInverse(combined, inv) == 1u);
    PSMTXConcat(combined, inv, check_id);
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            const float expected = (r == c) ? 1.0f : 0.0f;
            VJ_CHECK(near_eq(check_id[r][c], expected, 1e-4f));
        }
    }

    // LookAt: camera at (0, 0, 10) looking at origin -> origin maps to (0, 0, -10)
    Mtx34 view{};
    C_MTXLookAt(view, Vec3{0.0f, 0.0f, 10.0f}, Vec3{0.0f, 1.0f, 0.0f}, Vec3{0.0f, 0.0f, 0.0f});
    const Vec3 origin_view = PSMTXMultVec(view, Vec3{0.0f, 0.0f, 0.0f});
    VJ_CHECK(near_eq(origin_view.x, 0.0f) && near_eq(origin_view.y, 0.0f) && near_eq(origin_view.z, -10.0f));
}

void test_vec_and_quat_ops() {
    const Vec3 x{1.0f, 0.0f, 0.0f};
    const Vec3 y{0.0f, 1.0f, 0.0f};
    const Vec3 z = PSVECCrossProduct(x, y);
    VJ_CHECK(near_eq(z.x, 0.0f) && near_eq(z.y, 0.0f) && near_eq(z.z, 1.0f));
    VJ_CHECK(near_eq(PSVECDotProduct(x, y), 0.0f));
    VJ_CHECK(near_eq(PSVECDotProduct(z, z), 1.0f));

    // 90-degree rotation around Z via quaternion matches PSMTXRotRad('z', pi/2)
    const float half = kPi * 0.25f;
    const Quat qz{0.0f, 0.0f, std::sin(half), std::cos(half)};
    Mtx34 mq{}, mr{};
    PSMTXQuat(mq, qz);
    PSMTXRotRad(mr, 'z', kPi * 0.5f);
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            VJ_CHECK(near_eq(mq[r][c], mr[r][c], 1e-4f));
        }
    }
}

} // namespace

int main() {
    test_gx_perspective_and_widescreen_invariants();
    test_gx_ortho_invariants_and_widescreen_guard();
    test_mtx34_concat_inverse_rot_and_lookat();
    test_vec_and_quat_ops();

    if (g_failures != 0) {
        std::cerr << "test_decomp_math_mtx FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_decomp_math_mtx PASSED (all 4 test suites).\n";
    return EXIT_SUCCESS;
}
