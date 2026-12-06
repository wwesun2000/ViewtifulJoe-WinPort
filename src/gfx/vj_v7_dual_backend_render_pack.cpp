#include "vj_v7_dual_backend_render_pack.hpp"

#include <sstream>

namespace vj {

VjV7DualBackendRenderPack::VjV7DualBackendRenderPack(const VjV7DualBackendRenderConfig& config) noexcept {
    configure(config);
}

void VjV7DualBackendRenderPack::configure(const VjV7DualBackendRenderConfig& config) noexcept {
    config_ = config;
    VjV6WidescreenCameraConfig cam_cfg{};
    cam_cfg.shadow_mode = config_.shadow_mode;
    cam_cfg.apply_in_place = false;
    cam_cfg.native_aspect = config_.native_aspect;
    cam_cfg.target_aspect = config_.target_aspect;
    camera_guard_.configure(cam_cfg);

    VjV6ActiveVfxConfig vfx_cfg{};
    vfx_cfg.shadow_mode = config_.shadow_mode;
    vfx_cfg.render_width = config_.render_width;
    vfx_cfg.render_height = config_.render_height;
    vk_compositor_.configure(vfx_cfg);
    d3d_compositor_.configure(vfx_cfg);

    VjV3ClassifierConfig cls_cfg = config_.classifier_cfg;
    cls_cfg.shadow_observation_only = true;
    classifier_ = VjV3FilmGrainClassifier(cls_cfg);
}

void VjV7DualBackendRenderPack::reset() noexcept {
    vk_compositor_.reset();
    d3d_compositor_.reset();
}

std::array<float, 24> VjV7DualBackendRenderPack::flatten_uniforms(const VjV6ActiveVfxUniforms& u) noexcept {
    std::array<float, 24> flat{};
    for (size_t i = 0u; i < 4u; ++i) {
        flat[0u + i]  = u.slow_sepia_rgb_weight[i];
        flat[4u + i]  = u.slow_film_params[i];
        flat[8u + i]  = u.mach_trail_weights[i];
        flat[12u + i] = u.mach_speedline_params[i];
        flat[16u + i] = u.zoom_spotlight_params[i];
        flat[20u + i] = u.meta_params[i];
    }
    return flat;
}

VjV7DualBackendFrameReport VjV7DualBackendRenderPack::evaluate_dual_backend_frame(const VjV7DualBackendFrameInput& input) {
    VjV7DualBackendFrameReport report{};
    report.frame_index = input.frame_index;
    report.shadow_mode_active = config_.shadow_mode;

    // 1. Hor+ 3D Frustum Camera Guard & Vulkan vs D3D11 Y-flip parity
    auto vk_proj = VjV6WidescreenCameraGuard::build_vulkan_perspective(
        input.camera_fovy_deg, config_.native_aspect, input.z_near, input.z_far);
    auto d3d_proj = VjV6WidescreenCameraGuard::build_d3d11_perspective(
        input.camera_fovy_deg, config_.native_aspect, input.z_near, input.z_far);

    const auto vk_cam_res = camera_guard_.evaluate_projection(vk_proj.data(), 0u);
    const auto d3d_cam_res = camera_guard_.evaluate_projection(d3d_proj.data(), 0u);
    report.hor_plus_scale = vk_cam_res.hor_plus_scale;

    const auto cam_parity = VjV6WidescreenCameraGuard::verify_vulkan_d3d11_parity(
        vk_cam_res.patched_matrix, d3d_cam_res.patched_matrix, config_.camera_parity_epsilon);
    report.camera_parity_passed = cam_parity.parity_passed;
    report.camera_max_error = cam_parity.max_abs_error;

    // Verify Rule 3: 2D ortho HUD stays centered 4:3 (unmodified by Hor+)
    std::array<float, 16> ortho_probe{};
    ortho_probe[0] = 2.0f / 512.0f; ortho_probe[3] = -1.0f;
    ortho_probe[5] = -2.0f / 448.0f; ortho_probe[7] = 1.0f;
    ortho_probe[10] = -1.0f; ortho_probe[15] = 1.0f;
    const auto hud_res = camera_guard_.evaluate_projection(ortho_probe.data(), 1u);
    report.rule3_hud_preserved = hud_res.is_2d_hud_preserved;

    // 2. Active VFX Compositor dual-backend uniform parity
    const auto vk_vfx = vk_compositor_.synthesize_frame(
        input.vfx_bitmask, input.dt_seconds, input.frame_index, VjV6VfxBackend::Vulkan13);
    const auto d3d_vfx = d3d_compositor_.synthesize_frame(
        input.vfx_bitmask, input.dt_seconds, input.frame_index, VjV6VfxBackend::Direct3D11);
    const auto vfx_parity = VjV6ActiveVfxCompositor::compare_vulkan_d3d11(
        vk_vfx, d3d_vfx, config_.vfx_uniform_epsilon);
    report.vfx_uniform_parity_passed = vfx_parity.parity_passed &&
                                       vk_vfx.viewport_scissor.covers_full_widescreen &&
                                       d3d_vfx.viewport_scissor.covers_full_widescreen;
    report.vfx_max_uniform_diff = vfx_parity.max_abs_diff;
    report.active_vfx_priority = vk_vfx.priority_mode;
    report.flat_vfx_uniforms = flatten_uniforms(vk_vfx.uniforms);

    // 3. Ortho film-grain & 4:3 pillar seam classifier parity
    if (input.vulkan_frame != nullptr && input.d3d11_frame != nullptr) {
        const auto vk_snap = classifier_.observe_frame(*input.vulkan_frame, VjV3RenderBackend::Vulkan13, input.frame_index);
        const auto d3d_snap = classifier_.observe_frame(*input.d3d11_frame, VjV3RenderBackend::Direct3D11, input.frame_index);
        const auto ortho_parity = VjV3FilmGrainClassifier::compare_backend_parity(vk_snap, d3d_snap);
        report.ortho_batch_parity_passed = ortho_parity.parity_passed;
        report.ortho_batches_compared = ortho_parity.compared_batches;
        report.film_grain_batches_mitigated = vk_snap.pillar_seam_mitigated_count;
        report.hud_safe_zone_batches = vk_snap.hud_safe_zone_count;
        report.zero_pillar_seams_verified =
            ortho_parity.parity_passed &&
            (vk_snap.pillar_seam_mitigated_count == d3d_snap.pillar_seam_mitigated_count);
    }

    // 4. Toon Ramp / env0 Replace / CMODE0+ZMODE / Pre-HUD EFB Copy parity
    const auto toon_rep = VjV6ToonRampParityVerifier::verify_all_invariants(
        input.toon_in, input.ramp_lut_u,
        input.d3d11_toon_sample, input.vulkan_toon_sample,
        input.env0_in, input.d3d11_env0_sample, input.vulkan_env0_sample,
        input.d3d11_cmode, input.vulkan_cmode,
        input.d3d11_efb, input.vulkan_efb,
        config_.toon_channel_epsilon);
    report.toon_invariants_passed = toon_rep.overall_passed;
    report.toon_max_channel_error = toon_rep.overall_max_channel_error;

    report.overall_parity_passed =
        report.camera_parity_passed &&
        report.vfx_uniform_parity_passed &&
        report.ortho_batch_parity_passed &&
        report.toon_invariants_passed &&
        report.zero_pillar_seams_verified &&
        report.rule3_hud_preserved;

    report.summary = report.overall_parity_passed ? "DUAL_BACKEND_PARITY_PASS" : "DUAL_BACKEND_PARITY_FAIL";
    return report;
}

std::string VjV7DualBackendRenderPack::export_report_json(const VjV7DualBackendFrameReport& report) const {
    std::ostringstream os;
    os << "{\"schema\":\"vj_v7_dual_backend_render_v1\""
       << ",\"frame_index\":" << report.frame_index
       << ",\"overall_parity_passed\":" << (report.overall_parity_passed ? "true" : "false")
       << ",\"camera_parity_passed\":" << (report.camera_parity_passed ? "true" : "false")
       << ",\"vfx_uniform_parity_passed\":" << (report.vfx_uniform_parity_passed ? "true" : "false")
       << ",\"ortho_batch_parity_passed\":" << (report.ortho_batch_parity_passed ? "true" : "false")
       << ",\"toon_invariants_passed\":" << (report.toon_invariants_passed ? "true" : "false")
       << ",\"zero_pillar_seams_verified\":" << (report.zero_pillar_seams_verified ? "true" : "false")
       << ",\"rule3_hud_preserved\":" << (report.rule3_hud_preserved ? "true" : "false")
       << ",\"hor_plus_scale\":" << report.hor_plus_scale
       << ",\"ortho_batches_compared\":" << report.ortho_batches_compared
       << ",\"film_grain_batches_mitigated\":" << report.film_grain_batches_mitigated
       << ",\"hud_safe_zone_batches\":" << report.hud_safe_zone_batches
       << ",\"summary\":\"" << report.summary << "\"}";
    return os.str();
}

} // namespace vj
