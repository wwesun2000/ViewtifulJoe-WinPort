// ============================================================================
// Viewtiful Joe WinPort — Widescreen & Edge Clamping Tests for
// VjDecompGxMatrixHooks
// ============================================================================

#include "decompiled/vj_decomp_gx_matrix_hooks.hpp"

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

GxMtx44 make_persp_43() {
    GxMtx44 m{};
    m[0][0] = 1.81066f;
    m[1][1] = 2.41421f;
    m[2][2] = -0.001f;
    m[2][3] = -1.001f;
    m[3][2] = -1.0f;
    m[3][3] = 0.0f;
    return m;
}

GxMtx44 make_ortho_640x480() {
    GxMtx44 m{};
    m[0][0] = 2.0f / 640.0f;
    m[0][3] = -1.0f;
    m[1][1] = -2.0f / 480.0f;
    m[1][3] = 1.0f;
    m[2][2] = -0.01f;
    m[2][3] = -1.0f;
    m[3][3] = 1.0f;
    return m;
}

void test_3d_perspective_widening_across_aspects() {
    const GxMtx44 p43 = make_persp_43();
    GxMatrixCallContext ctx{};
    ctx.g_sys_camera_fovy_deg = 45.0f;

    // 4:3 native -> untouched
    GxMatrixHookConfig cfg43{};
    cfg43.aspect_preset = GxAspectPreset::Native4x3;
    VjDecompGxMatrixHooks h43(cfg43);
    const GxMatrixHookResult r43 = h43.intercept_projection(p43, ctx);
    VJ_CHECK(r43.classified_pass == GxMatrixPassKind::Camera3DPerspective);
    VJ_CHECK(!r43.widened_3d);
    VJ_CHECK(near_eq(r43.output_mtx[0][0], p43[0][0]));

    // 16:9 -> m[0][0] scaled by (4/3)/(16/9) = 0.75, m[1][1] preserved
    GxMatrixHookConfig cfg169{};
    cfg169.aspect_preset = GxAspectPreset::Widescreen16x9;
    VjDecompGxMatrixHooks h169(cfg169);
    const GxMatrixHookResult r169 = h169.intercept_projection(p43, ctx);
    VJ_CHECK(r169.widened_3d);
    VJ_CHECK(near_eq(r169.horizontal_scale, 0.75f));
    VJ_CHECK(near_eq(r169.output_mtx[0][0], p43[0][0] * 0.75f));
    VJ_CHECK(near_eq(r169.output_mtx[1][1], p43[1][1]));

    // 21:9 -> m[0][0] scaled by (4/3)/(21/9) = 4/7 (~0.5714)
    GxMatrixHookConfig cfg219{};
    cfg219.aspect_preset = GxAspectPreset::Ultrawide21x9;
    VjDecompGxMatrixHooks h219(cfg219);
    const GxMatrixHookResult r219 = h219.intercept_projection(p43, ctx);
    VJ_CHECK(r219.widened_3d);
    VJ_CHECK(near_eq(r219.horizontal_scale, 4.0f / 7.0f));
    VJ_CHECK(near_eq(r219.output_mtx[0][0], p43[0][0] * (4.0f / 7.0f)));
}

void test_fmv_vfx_and_2d_hud_isolation() {
    GxMatrixHookConfig cfg{};
    cfg.aspect_preset = GxAspectPreset::Widescreen16x9;
    VjDecompGxMatrixHooks hooks(cfg);

    const GxMtx44 ortho = make_ortho_640x480();

    // FMV -> 4:3 pillarbox (0.75 horizontal scale)
    GxMatrixCallContext fmv_ctx{};
    fmv_ctx.is_fmv_active = true;
    const GxMatrixHookResult fmv_res = hooks.intercept_projection(ortho, fmv_ctx);
    VJ_CHECK(fmv_res.classified_pass == GxMatrixPassKind::Fmv4x3Pillarbox);
    VJ_CHECK(fmv_res.pillarboxed_4x3);
    VJ_CHECK(near_eq(fmv_res.horizontal_scale, 0.75f));
    VJ_CHECK(near_eq(fmv_res.output_mtx[0][3], -0.75f));

    // VFX overlay -> full NDC width un-pillarboxed (1.0 horizontal scale)
    GxMatrixCallContext vfx_ctx{};
    vfx_ctx.is_vfx_overlay_draw = true;
    vfx_ctx.g_sys_vfx_bitmask = 0x00008000u;
    const GxMatrixHookResult vfx_res = hooks.intercept_projection(ortho, vfx_ctx);
    VJ_CHECK(vfx_res.classified_pass == GxMatrixPassKind::VfxFullscreenQuad);
    VJ_CHECK(vfx_res.expanded_vfx_full);
    VJ_CHECK(!vfx_res.pillarboxed_4x3);
    VJ_CHECK(near_eq(vfx_res.horizontal_scale, 1.0f));
    VJ_CHECK(near_eq(vfx_res.output_mtx[0][3], -1.0f));

    // 2D HUD -> centered 4:3 safe-zone ortho
    GxMatrixCallContext hud_ctx{};
    hud_ctx.is_hud_draw = true;
    const GxMatrixHookResult hud_res = hooks.intercept_projection(ortho, hud_ctx);
    VJ_CHECK(hud_res.classified_pass == GxMatrixPassKind::Centered2DHudOrtho);
    VJ_CHECK(hud_res.pillarboxed_4x3);
    VJ_CHECK(near_eq(hud_res.horizontal_scale, 0.75f));
}

void test_hud_safe_zone_edge_clamping() {
    GxMatrixHookConfig cfg{};
    cfg.aspect_preset = GxAspectPreset::Ultrawide21x9;
    cfg.hud_safe_margin_ndc = 0.05f;
    VjDecompGxMatrixHooks hooks(cfg);

    const HudSafeRectNdc rect = hooks.compute_hud_safe_rect_ndc();
    const float expected_half_w = 4.0f / 7.0f;
    VJ_CHECK(near_eq(rect.right_ndc, expected_half_w - 0.05f));
    VJ_CHECK(near_eq(rect.left_ndc, -expected_half_w + 0.05f));
    VJ_CHECK(near_eq(rect.top_ndc, 0.95f));
    VJ_CHECK(near_eq(rect.bottom_ndc, -0.95f));

    float x = 0.99f;
    float y = -1.25f;
    hooks.clamp_point_to_hud_safe_zone(x, y);
    VJ_CHECK(near_eq(x, rect.right_ndc));
    VJ_CHECK(near_eq(y, rect.bottom_ndc));
}

} // namespace

int main() {
    test_3d_perspective_widening_across_aspects();
    test_fmv_vfx_and_2d_hud_isolation();
    test_hud_safe_zone_edge_clamping();

    if (g_failures != 0) {
        std::cerr << "test_decomp_gx_matrix_hooks FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_decomp_gx_matrix_hooks PASSED (all 3 test suites).\n";
    return EXIT_SUCCESS;
}
