#include "vj_prod_widescreen_fx_compositor.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

bool approx_eq(float a, float b, float eps = 1e-3f) noexcept {
    return std::fabs(a - b) <= eps;
}

vj::gfx::ProdWsMtx44 make_persp_43() {
    vj::gfx::ProdWsMtx44 m{};
    m.m[0][0] = 1.81066f;
    m.m[1][1] = 2.41421f;
    m.m[2][2] = -1.0002f;
    m.m[2][3] = -0.20002f;
    m.m[3][2] = -1.0f;
    m.m[3][3] = 0.0f;
    return m;
}

vj::gfx::ProdWsMtx44 make_ortho_640x480() {
    vj::gfx::ProdWsMtx44 m{};
    m.m[0][0] = 2.0f / 640.0f;
    m.m[0][3] = -1.0f;
    m.m[1][1] = -2.0f / 480.0f;
    m.m[1][3] = 1.0f;
    m.m[2][2] = -1.0f;
    m.m[3][3] = 1.0f;
    return m;
}

} // namespace

int main() {
    using namespace vj::gfx;

    VjProdWidescreenFxCompositor comp;
    const auto persp_43 = make_persp_43();
    const auto ortho_43 = make_ortho_640x480();

    // 1. Projection classification
    CHECK(VjProdWidescreenFxCompositor::classify_projection(persp_43) == ProdWsProjectionKind::Perspective3D);
    CHECK(VjProdWidescreenFxCompositor::classify_projection(ortho_43) == ProdWsProjectionKind::Ortho2D);

    // 2. Classic 4:3 baseline (1.0x expansion, [0, 640] ortho, no FMV exclusion zones on 640x480)
    comp.set_aspect_preset(ProdWsAspectPreset::Classic43);
    ProdWsCompositorInput in43{};
    in43.surface_width   = 640u;
    in43.surface_height  = 480u;
    in43.internal_scale  = 1u;
    in43.base_cel_ink_px = 1.5f;
    in43.src_proj_3d     = persp_43;
    in43.src_proj_2d     = ortho_43;
    const auto out43 = comp.compose(in43);
    CHECK(approx_eq(out43.expand_factor, 1.0f));
    CHECK(approx_eq(out43.adapted_proj_3d.m[0][0], persp_43.m[0][0]));
    CHECK(approx_eq(out43.hud_ortho.left, 0.0f));
    CHECK(approx_eq(out43.hud_ortho.right, 640.0f));
    CHECK(approx_eq(out43.hud_ortho.hud_pixel_aspect_ratio, 1.0f));
    CHECK(!out43.fmv_zone.has_exclusion_zones);
    CHECK(out43.scissor.clamped_rect.width == 640u && out43.scissor.clamped_rect.height == 480u);

    // 3. Widescreen 16:9 (1920x1080): Hor+ 3D expansion, centered [-106.67..746.67] 2D ortho, FMV 4:3 exclusion
    comp.set_aspect_preset(ProdWsAspectPreset::Widescreen169);
    ProdWsCompositorInput in169{};
    in169.surface_width   = 1920u;
    in169.surface_height  = 1080u;
    in169.internal_scale  = 3u;
    in169.base_cel_ink_px = 1.5f;
    in169.vfx_bitmask     = VjProdWidescreenFxCompositor::kVfxFlagSlow | VjProdWidescreenFxCompositor::kVfxFlagZoom;
    in169.src_proj_3d     = persp_43;
    in169.src_proj_2d     = ortho_43;
    const auto out169 = comp.compose(in169);

    CHECK(approx_eq(out169.target_aspect_ratio, 16.0f / 9.0f));
    CHECK(approx_eq(out169.expand_factor, 4.0f / 3.0f));
    CHECK(approx_eq(out169.adapted_proj_3d.m[0][0], persp_43.m[0][0] / (4.0f / 3.0f)));
    CHECK(approx_eq(out169.hud_ortho.left, -106.6667f, 0.05f));
    CHECK(approx_eq(out169.hud_ortho.right, 746.6667f, 0.05f));
    CHECK(approx_eq(out169.hud_ortho.hud_pixel_aspect_ratio, 1.0f));

    // FMV 4:3 exclusion zones on 1920x1080 -> active [240..1680), left [0..240), right [1680..1920)
    CHECK(out169.fmv_zone.has_exclusion_zones);
    CHECK(out169.fmv_zone.active_43_rect.x == 240u);
    CHECK(out169.fmv_zone.active_43_rect.width == 1440u);
    CHECK(out169.fmv_zone.left_pillarbox_exclusion.width == 240u);
    CHECK(out169.fmv_zone.right_pillarbox_exclusion.x == 1680u);
    CHECK(out169.fmv_zone.right_pillarbox_exclusion.width == 240u);

    // FMV active locks scissor strictly inside 4:3 zone
    const auto fmv_sc169 = comp.adapt_scissor_rect({0u, 0u, 640u, 480u}, 1920u, 1080u, true, false);
    CHECK(fmv_sc169.fmv_43_locked);
    CHECK(fmv_sc169.pillarbox_active);
    CHECK(fmv_sc169.clamped_rect.x == 240u && fmv_sc169.clamped_rect.width == 1440u);

    // 2D VFX mask spans full 1920 width without side seams
    const auto vfx_sc169 = comp.adapt_scissor_rect({0u, 40u, 640u, 400u}, 1920u, 1080u, false, true);
    CHECK(!vfx_sc169.fmv_43_locked);
    CHECK(vfx_sc169.clamped_rect.x == 0u && vfx_sc169.clamped_rect.width == 1920u);

    // VFX Sprockets & Zoom aspect-compensated spotlight
    CHECK(out169.vfx_sprockets.slow_active && out169.vfx_sprockets.zoom_active);
    CHECK(out169.vfx_sprockets.sprocket_band_height > 0.0f && out169.vfx_sprockets.sprocket_band_height <= 0.25f);
    CHECK(out169.vfx_sprockets.top_band_px > 0u && out169.vfx_sprockets.left_strip_px >= 8u);
    CHECK(approx_eq(out169.vfx_sprockets.ndc_min_x, -1.0f));
    CHECK(approx_eq(out169.vfx_sprockets.ndc_max_x, 1.0f));
    CHECK(out169.vfx_sprockets.zoom_spotlight_rad_x < out169.vfx_sprockets.zoom_spotlight_rad_y);

    // 4. Ultrawide 21:9 (2520x1080): centered [-240..880] 2D ortho, FMV exclusion [0..540) and [1980..2520)
    comp.set_aspect_preset(ProdWsAspectPreset::Ultrawide219);
    const auto ortho219 = comp.compute_centered_hud_ortho();
    CHECK(approx_eq(ortho219.left, -240.0f, 0.05f));
    CHECK(approx_eq(ortho219.right, 880.0f, 0.05f));
    const auto fmv219 = VjProdWidescreenFxCompositor::compute_fmv_43_exclusion_zone(2520u, 1080u);
    CHECK(fmv219.has_exclusion_zones);
    CHECK(fmv219.active_43_rect.x == 540u && fmv219.active_43_rect.width == 1440u);
    CHECK(fmv219.left_pillarbox_exclusion.width == 540u);
    CHECK(fmv219.right_pillarbox_exclusion.x == 1980u && fmv219.right_pillarbox_exclusion.width == 540u);

    // 5. 1x..6x Cel-outline stroke compensation invariance
    const auto cel1x = comp.compute_cel_stroke_params(1u, 1.5f);
    const auto cel4x = comp.compute_cel_stroke_params(4u, 1.5f);
    const auto cel6x = comp.compute_cel_stroke_params(99u, 1.5f); // clamps to 6x
    CHECK(cel1x.clamped_scale == 1u && approx_eq(cel1x.scaled_thickness_px, 1.5f));
    CHECK(cel4x.clamped_scale == 4u && approx_eq(cel4x.scaled_thickness_px, 6.0f));
    CHECK(cel6x.clamped_scale == 6u && approx_eq(cel6x.scaled_thickness_px, 9.0f));
    // Normalized thickness relative to vertical resolution MUST stay invariant from 1x to 6x!
    CHECK(approx_eq(cel1x.normalized_thickness_y, cel4x.normalized_thickness_y, 1e-5f));
    CHECK(approx_eq(cel1x.normalized_thickness_y, cel6x.normalized_thickness_y, 1e-5f));
    CHECK(approx_eq(cel1x.sobel_step_v, cel6x.sobel_step_v, 1e-5f));

    // 6. Shadow projection light matrix invariance guard
    std::array<float, 12u> light_mtx{};
    light_mtx[0] = 1.0f / (7.0f / 4.0f);
    const auto guarded = VjProdWidescreenFxCompositor::guard_shadow_light_matrix(
        light_mtx, true, ProdWsAspectPreset::Ultrawide219);
    CHECK(approx_eq(guarded[0], 1.0f));

    std::cout << "test_prod_widescreen_fx_compositor: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0 && g_assertions >= 30) ? 0 : 1;
}
