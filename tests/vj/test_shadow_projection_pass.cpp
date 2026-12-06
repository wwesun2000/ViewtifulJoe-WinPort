#include "../../src/gfx/vj_shadow_projection_pass.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::gfx;

    VjShadowProjectionPass pass_guard;

    // 1. WorldCharacterShadow UV parity across 4:3 -> 16:9 -> 21:9
    ShadowProjFrustum char_frustum{};
    char_frustum.fovy_deg    = 45.0f;
    char_frustum.base_aspect = kShadowProjBaseAspect4x3;
    char_frustum.kind        = ShadowProjKind::WorldCharacterShadow;

    const auto mtx_4x3  = pass_guard.build_light_perspective(char_frustum, kShadowProjBaseAspect4x3);
    const auto mtx_16x9 = pass_guard.build_light_perspective(char_frustum, kShadowProjAspect16x9);
    const auto mtx_21x9 = pass_guard.build_light_perspective(char_frustum, kShadowProjAspect21x9);

    struct Anchor { float x; float y; float z; };
    const Anchor anchors[5] = {
        { 0.0f,  0.0f, -10.0f},
        { 2.5f,  1.2f, -12.0f},
        {-3.1f, -0.8f,  -8.5f},
        { 4.0f, -2.0f, -20.0f},
        {-1.5f,  3.0f, -15.0f}
    };

    for (const auto& pt : anchors) {
        const auto uv_4x3  = VjShadowProjectionPass::project_point_uv(mtx_4x3,  pt.x, pt.y, pt.z);
        const auto uv_16x9 = VjShadowProjectionPass::project_point_uv(mtx_16x9, pt.x, pt.y, pt.z);
        const auto uv_21x9 = VjShadowProjectionPass::project_point_uv(mtx_21x9, pt.x, pt.y, pt.z);
        VJ_CHECK(uv_4x3.valid);
        VJ_CHECK(VjShadowProjectionPass::uv_within_parity(uv_4x3, uv_16x9));
        VJ_CHECK(VjShadowProjectionPass::uv_within_parity(uv_4x3, uv_21x9));
    }

    // Center point projects directly to (0.5, 0.5)
    const auto uv_center = VjShadowProjectionPass::project_point_uv(mtx_16x9, 0.0f, 0.0f, -10.0f);
    VJ_CHECK(std::fabs(uv_center.u - 0.5f) < 1e-4f);
    VJ_CHECK(std::fabs(uv_center.v - 0.5f) < 1e-4f);

    // 2. Guarding an already-widened spotlight matrix restores exact 4:3 UV parity
    ShadowProjFrustum spot_frustum = char_frustum;
    spot_frustum.kind = ShadowProjKind::ScreenSpaceOverlay;
    const auto raw_widened_16x9 = pass_guard.build_light_perspective(spot_frustum, kShadowProjAspect16x9);
    const auto raw_widened_21x9 = pass_guard.build_light_perspective(spot_frustum, kShadowProjAspect21x9);

    const auto uv_off_4x3 = VjShadowProjectionPass::project_point_uv(mtx_4x3, 3.0f, 1.0f, -10.0f);
    const auto uv_unfixed = VjShadowProjectionPass::project_point_uv(raw_widened_16x9, 3.0f, 1.0f, -10.0f);
    VJ_CHECK(!VjShadowProjectionPass::uv_within_parity(uv_off_4x3, uv_unfixed));

    const auto fixed_16x9 = pass_guard.guard_widened_matrix(
        raw_widened_16x9, ShadowProjKind::WorldSpotlight, kShadowProjBaseAspect4x3, kShadowProjAspect16x9
    );
    const auto fixed_21x9 = pass_guard.guard_widened_matrix(
        raw_widened_21x9, ShadowProjKind::WorldSpotlight, kShadowProjBaseAspect4x3, kShadowProjAspect21x9
    );
    const auto uv_fix_16x9 = VjShadowProjectionPass::project_point_uv(fixed_16x9, 3.0f, 1.0f, -10.0f);
    const auto uv_fix_21x9 = VjShadowProjectionPass::project_point_uv(fixed_21x9, 3.0f, 1.0f, -10.0f);
    VJ_CHECK(VjShadowProjectionPass::uv_within_parity(uv_off_4x3, uv_fix_16x9));
    VJ_CHECK(VjShadowProjectionPass::uv_within_parity(uv_off_4x3, uv_fix_21x9));

    // 3. Degenerate frustum & z=0 safety rejection
    ShadowProjFrustum bad_f{};
    bad_f.fovy_deg = 0.0f;
    (void)pass_guard.build_light_perspective(bad_f, kShadowProjAspect16x9);
    VJ_CHECK(pass_guard.stats().rejected_degenerate == 1ull);
    VJ_CHECK(!VjShadowProjectionPass::project_point_uv(mtx_4x3, 1.0f, 1.0f, 0.0f).valid);

    const auto st = pass_guard.stats();
    VJ_CHECK(st.matrices_built == 5ull);
    VJ_CHECK(st.matrices_compensated == 4ull);
    VJ_CHECK(st.screen_space_passed == 2ull);

    pass_guard.reset();
    VJ_CHECK(pass_guard.stats().matrices_built == 0ull);

    std::cout << "VjShadowProjectionPass tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
