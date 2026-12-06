#include "vj_cel_aa_compositor.hpp"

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

void test_scale_monotonicity_1x_to_6x() {
    VJ_EXPECT(vj::gfx::VjCelAaCompositor::clamp_scale(0u) == 1u);
    VJ_EXPECT(vj::gfx::VjCelAaCompositor::clamp_scale(9u) == 6u);

    float prev_ink    = 0.0f;
    float prev_thresh = 1.0f;
    for (uint32_t s = 1u; s <= 6u; ++s) {
        const float ink    = vj::gfx::VjCelAaCompositor::compute_compensated_ink_px(1.25f, s);
        const float thresh = vj::gfx::VjCelAaCompositor::compute_stabilized_depth_thresh(0.012f, s);
        VJ_EXPECT(ink > prev_ink);       // Strictly increasing ink weight from 1x..6x
        VJ_EXPECT(thresh < prev_thresh); // Strictly tightening depth threshold from 1x..6x
        prev_ink    = ink;
        prev_thresh = thresh;
    }
}

void test_aa_modes_stage_order_and_backend_parity() {
    vj::gfx::VjCelAaCompositor comp;

    // Mode Off at 3x (1920x1440): Scene3D -> Sobel -> HUD
    vj::gfx::CelAaConfig cfg_off{};
    cfg_off.internal_scale = 3u;
    cfg_off.aa_mode        = vj::gfx::CelAaMode::Off;
    comp.configure(cfg_off);
    const auto plan_off = comp.build_render_plan();
    VJ_EXPECT(plan_off.rt_width == 1920u && plan_off.rt_height == 1440u);
    VJ_EXPECT(plan_off.msaa_samples == 1u);
    VJ_EXPECT(plan_off.backend_parity_ok);
    VJ_EXPECT(plan_off.stage_order.size() == 3u);
    VJ_EXPECT(plan_off.stage_order[1] == vj::gfx::CelAaStageKind::SobelComicOutline);
    VJ_EXPECT(plan_off.stage_order[2] == vj::gfx::CelAaStageKind::Hud2DOverlay);

    // Mode FXAA at 4x: Scene3D -> Sobel -> FXAA -> HUD (HUD never blurred!)
    vj::gfx::CelAaConfig cfg_fxaa = cfg_off;
    cfg_fxaa.internal_scale = 4u;
    cfg_fxaa.aa_mode        = vj::gfx::CelAaMode::Fxaa;
    comp.configure(cfg_fxaa);
    const auto plan_fxaa = comp.build_render_plan();
    VJ_EXPECT(plan_fxaa.backend_parity_ok);
    VJ_EXPECT(plan_fxaa.stage_order.size() == 4u);
    VJ_EXPECT(plan_fxaa.stage_order[2] == vj::gfx::CelAaStageKind::FxaaEdgeSmooth);
    VJ_EXPECT(plan_fxaa.stage_order[3] == vj::gfx::CelAaStageKind::Hud2DOverlay);
    VJ_EXPECT(plan_fxaa.vk_push_constants.fxaa_subpix_quality > 0.5f);

    // Mode MSAA4x at 6x (3840x2880): Scene3D -> MsaaResolve -> Sobel -> HUD
    vj::gfx::CelAaConfig cfg_msaa = cfg_off;
    cfg_msaa.internal_scale = 6u;
    cfg_msaa.aa_mode        = vj::gfx::CelAaMode::Msaa4x;
    comp.configure(cfg_msaa);
    const auto plan_msaa = comp.build_render_plan();
    VJ_EXPECT(plan_msaa.rt_width == 3840u && plan_msaa.rt_height == 2880u);
    VJ_EXPECT(plan_msaa.msaa_samples == 4u);
    VJ_EXPECT(plan_msaa.backend_parity_ok);
    VJ_EXPECT(plan_msaa.stage_order.size() == 4u);
    VJ_EXPECT(plan_msaa.stage_order[1] == vj::gfx::CelAaStageKind::MsaaResolve);
    VJ_EXPECT(plan_msaa.stage_order[2] == vj::gfx::CelAaStageKind::SobelComicOutline);
    VJ_EXPECT(plan_msaa.vk_push_constants.msaa_sample_count == 4u);
    VJ_EXPECT(plan_msaa.d3d11_cbuffer.scale_factor == 6u);

    // Sobel 3x3: flat patch -> 0.0, sharp vertical edge -> > 3.0
    const std::array<float, 9u> flat = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    const std::array<float, 9u> edge = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f};
    VJ_EXPECT(std::fabs(vj::gfx::VjCelAaCompositor::evaluate_sobel_3x3(flat)) < 1e-5f);
    VJ_EXPECT(vj::gfx::VjCelAaCompositor::evaluate_sobel_3x3(edge) > 3.5f);
}

} // namespace

int main() {
    test_scale_monotonicity_1x_to_6x();
    test_aa_modes_stage_order_and_backend_parity();

    std::cout << "test_cel_aa_compositor: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
