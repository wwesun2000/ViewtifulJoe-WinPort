#include "vj_cel_aa_compositor.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vj::gfx {

uint32_t VjCelAaCompositor::clamp_scale(uint32_t scale) noexcept {
    if (scale < kCelAaMinScale) return kCelAaMinScale;
    if (scale > kCelAaMaxScale) return kCelAaMaxScale;
    return scale;
}

void VjCelAaCompositor::configure(const CelAaConfig& cfg) noexcept {
    cfg_                    = cfg;
    cfg_.internal_scale     = clamp_scale(cfg.internal_scale);
    cfg_.base_ink_px_1x     = std::clamp<float>(cfg.base_ink_px_1x, 0.5f, 4.0f);
    cfg_.depth_edge_thresh  = std::clamp<float>(cfg.depth_edge_thresh, 0.001f, 0.25f);
    cfg_.normal_edge_thresh = std::clamp<float>(cfg.normal_edge_thresh, 0.05f, 1.0f);
    cfg_.ink_opacity        = std::clamp<float>(cfg.ink_opacity, 0.0f, 1.0f);
}

float VjCelAaCompositor::compute_compensated_ink_px(float base_ink_1x, uint32_t scale) noexcept {
    const uint32_t s = clamp_scale(scale);
    // Sub-linear growth (scale^0.88) keeps comic outlines bold at 4K without bloating fine details
    return base_ink_1x * std::pow(static_cast<float>(s), 0.88f);
}

float VjCelAaCompositor::compute_stabilized_depth_thresh(float base_thresh, uint32_t scale) noexcept {
    const uint32_t s = clamp_scale(scale);
    // Slightly tighten depth-edge threshold at higher resolutions to prevent silhouette clipping
    return base_thresh / (1.0f + 0.08f * static_cast<float>(s - 1u));
}

CelAaRenderPlan VjCelAaCompositor::build_render_plan() const {
    CelAaRenderPlan plan{};
    const uint32_t s = clamp_scale(cfg_.internal_scale);
    plan.rt_width     = kCelAaBaseWidth * s;
    plan.rt_height    = kCelAaBaseHeight * s;
    plan.msaa_samples = (cfg_.aa_mode == CelAaMode::Msaa4x) ? 4u : 1u;

    CelAaPushConstants pc{};
    pc.inv_rt_width        = 1.0f / static_cast<float>(plan.rt_width);
    pc.inv_rt_height       = 1.0f / static_cast<float>(plan.rt_height);
    pc.ink_thickness_px    = compute_compensated_ink_px(cfg_.base_ink_px_1x, s);
    pc.sobel_step_px       = std::max<float>(1.0f, pc.ink_thickness_px * 0.65f);
    pc.depth_threshold     = compute_stabilized_depth_thresh(cfg_.depth_edge_thresh, s);
    pc.normal_threshold    = cfg_.normal_edge_thresh;
    pc.fxaa_subpix_quality = (cfg_.aa_mode == CelAaMode::Fxaa) ? 0.65f : 0.0f;
    pc.fxaa_edge_threshold = (cfg_.aa_mode == CelAaMode::Fxaa) ? 0.125f : 1.0f;
    pc.ink_opacity         = cfg_.ink_opacity;
    pc.scale_factor        = s;
    pc.aa_mode_id          = static_cast<uint32_t>(cfg_.aa_mode);
    pc.msaa_sample_count   = plan.msaa_samples;

    plan.vk_push_constants = pc;
    plan.d3d11_cbuffer     = pc;
    plan.backend_parity_ok = (std::memcmp(&plan.vk_push_constants, &plan.d3d11_cbuffer, sizeof(CelAaPushConstants)) == 0);

    // Deterministic stage ordering so comic ink stays razor-sharp and HUD is never blurred by FXAA
    plan.stage_order.push_back(CelAaStageKind::SceneGeometry3D);
    if (cfg_.aa_mode == CelAaMode::Msaa4x) {
        plan.stage_order.push_back(CelAaStageKind::MsaaResolve);
    }
    plan.stage_order.push_back(CelAaStageKind::SobelComicOutline);
    if (cfg_.aa_mode == CelAaMode::Fxaa) {
        plan.stage_order.push_back(CelAaStageKind::FxaaEdgeSmooth);
    }
    plan.stage_order.push_back(CelAaStageKind::Hud2DOverlay);

    return plan;
}

float VjCelAaCompositor::evaluate_sobel_3x3(const std::array<float, 9u>& p) noexcept {
    const float gx = (-p[0] + p[2]) + (-2.0f * p[3] + 2.0f * p[5]) + (-p[6] + p[8]);
    const float gy = (-p[0] - 2.0f * p[1] - p[2]) + (p[6] + 2.0f * p[7] + p[8]);
    return std::sqrt(gx * gx + gy * gy);
}

} // namespace vj::gfx
