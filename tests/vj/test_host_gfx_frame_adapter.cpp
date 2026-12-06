#include "gfx/vj_host_gfx_frame_adapter.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_pass_count = 0;
int g_fail_count = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass_count;
    } else {
        ++g_fail_count;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

vj::gfx::WsGuardMtx44 make_persp_43() noexcept {
    vj::gfx::WsGuardMtx44 m{};
    m.m[0][0] = 1.81066f;
    m.m[1][1] = 2.41421f;
    m.m[2][2] = -1.002f;
    m.m[2][3] = -0.2002f;
    m.m[3][2] = -1.0f;
    m.m[3][3] = 0.0f;
    return m;
}

vj::gfx::WsGuardMtx44 make_ortho_640x480() noexcept {
    vj::gfx::WsGuardMtx44 m{};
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

    GfxHostFrameConfig cfg{};
    cfg.surface_width = 1920u;
    cfg.surface_height = 1080u;
    cfg.internal_scale = 3u;
    cfg.aspect_mode = WsGuardAspectMode::Widescreen169;
    cfg.hdr_calibration.requested_space = HdrToneOutputSpace::Hdr10Pq;
    cfg.hdr_calibration.display_hdr_ready = false; // Expect safe SDR fallback

    VjHostGfxFrameAdapter adapter(cfg);

    // 1. Prepare 16:9 frame with 3D perspective + 2D ortho + shadow frustum + MachZoom VFX
    GfxFramePrepareInput in169{};
    in169.src_proj_3d = make_persp_43();
    in169.src_proj_2d = make_ortho_640x480();
    in169.shadow_frustum.kind = ShadowProjKind::WorldCharacterShadow;
    in169.vfx_mode = MotionTrailVfxMode::MachZoom;
    in169.lut_preset = ColorLutPreset::MachSpeed;
    in169.lut_transition_frames = 4.0f;
    in169.actor_world_x = 12.0f;
    in169.actor_world_y = 4.0f;
    in169.zoom_ray_count = 16u;

    const GfxPreparedFrame f169 = adapter.prepare_frame(in169);
    VJ_CHECK(f169.frame_index == 1ull);
    VJ_CHECK(f169.surface_width == 1920u);
    VJ_CHECK(f169.surface_height == 1080u);
    VJ_CHECK(f169.internal_scale == 3u);
    VJ_CHECK(f169.aspect_mode == WsGuardAspectMode::Widescreen169);
    VJ_CHECK(std::fabs(f169.widescreen_expand_factor - (4.0f / 3.0f)) < 1e-3f);
    VJ_CHECK(f169.proj_3d_kind == WsGuardProjectionKind::Perspective3D);
    VJ_CHECK(f169.proj_2d_kind == WsGuardProjectionKind::Ortho2D);
    VJ_CHECK(f169.adapted_proj_3d.m[0][0] < in169.src_proj_3d.m[0][0]);
    VJ_CHECK(std::fabs(f169.hud_ortho.hud_pixel_aspect_ratio - 1.0f) < 1e-5f);
    VJ_CHECK(f169.hud_ortho.left < 0.0f);
    VJ_CHECK(f169.hud_ortho.right > kWsGuardHudWidth);
    VJ_CHECK(!f169.fmv_43_locked);
    VJ_CHECK(f169.afterimage_ghosts.size() == 1u);
    VJ_CHECK(f169.zoom_speedlines.size() == 16u);
    VJ_CHECK(f169.color_lut_params.target_preset == ColorLutPreset::MachSpeed);
    VJ_CHECK(f169.sharpness_ubo.upscale_factor == 3u);
    VJ_CHECK(f169.active_hdr_space == HdrToneOutputSpace::SdrSrgb);
    VJ_CHECK(f169.hdr_fallback_used);
    VJ_CHECK(f169.hdr_tonemap_ubo.hdr_fallback_used == 1u);

    // 2. Shadow frustum parity check: 4:3 vs 16:9 vs 21:9 produce identical world shadow UVs
    const ShadowProjUvSample uv169 = VjShadowProjectionPass::project_point_uv(f169.shadow_light_mtx, 1.5f, -0.8f, -6.0f);
    VJ_CHECK(uv169.valid);

    adapter.set_display_mode(1280u, 960u, WsGuardAspectMode::Original43);
    const GfxPreparedFrame f43 = adapter.prepare_frame(in169);
    const ShadowProjUvSample uv43 = VjShadowProjectionPass::project_point_uv(f43.shadow_light_mtx, 1.5f, -0.8f, -6.0f);
    VJ_CHECK(f43.aspect_mode == WsGuardAspectMode::Original43);
    VJ_CHECK(std::fabs(f43.widescreen_expand_factor - 1.0f) < 1e-4f);
    VJ_CHECK(std::fabs(f43.adapted_proj_3d.m[0][0] - in169.src_proj_3d.m[0][0]) < 1e-4f);
    VJ_CHECK(VjShadowProjectionPass::uv_within_parity(uv43, uv169, 1e-4f));

    // 3. 21:9 ultrawide + FMV active -> strict 4:3 pillarbox lock + shadow parity preserved
    adapter.set_display_mode(2560u, 1080u, WsGuardAspectMode::Ultrawide219);
    GfxFramePrepareInput in_fmv = in169;
    in_fmv.is_fmv_active = true;
    in_fmv.vfx_mode = MotionTrailVfxMode::Slow;
    in_fmv.lut_preset = ColorLutPreset::Slow;
    const GfxPreparedFrame f219 = adapter.prepare_frame(in_fmv);
    const ShadowProjUvSample uv219 = VjShadowProjectionPass::project_point_uv(f219.shadow_light_mtx, 1.5f, -0.8f, -6.0f);
    VJ_CHECK(f219.aspect_mode == WsGuardAspectMode::Ultrawide219);
    VJ_CHECK(f219.fmv_43_locked);
    VJ_CHECK(f219.scissor.pillarbox_active);
    VJ_CHECK(f219.fmv_43_rect.width == 1440u);
    VJ_CHECK(f219.fmv_43_rect.height == 1080u);
    VJ_CHECK(f219.fmv_43_rect.x == 560u);
    VJ_CHECK(f219.zoom_speedlines.empty());
    VJ_CHECK(f219.color_lut_params.target_preset == ColorLutPreset::Slow);
    VJ_CHECK(VjShadowProjectionPass::uv_within_parity(uv43, uv219, 1e-4f));

    // 4. Enable HDR10 display readiness & verify HDR10 PQ UBO constants + cel shader hygiene
    HdrToneCalibration hdr_cal = cfg.hdr_calibration;
    hdr_cal.requested_space = HdrToneOutputSpace::Hdr10Pq;
    hdr_cal.display_hdr_ready = true;
    hdr_cal.paper_white_nits = 240.0f;
    hdr_cal.peak_display_nits = 1000.0f;
    adapter.set_hdr_calibration(hdr_cal);
    adapter.set_internal_scale(4u);

    const GfxPreparedFrame f_hdr = adapter.prepare_frame(in_fmv);
    VJ_CHECK(f_hdr.active_hdr_space == HdrToneOutputSpace::Hdr10Pq);
    VJ_CHECK(!f_hdr.hdr_fallback_used);
    VJ_CHECK(f_hdr.hdr_tonemap_ubo.hdr_fallback_used == 0u);
    VJ_CHECK(std::fabs(f_hdr.hdr_tonemap_ubo.paper_white_nits - 240.0f) < 1e-3f);
    VJ_CHECK(std::fabs(f_hdr.hdr_tonemap_ubo.peak_display_nits - 1000.0f) < 1e-3f);
    VJ_CHECK(f_hdr.sharpness_ubo.upscale_factor == 4u);

    std::string bad_token;
    VJ_CHECK(adapter.verify_cel_shader_hygiene(bad_token));
    VJ_CHECK(bad_token.empty());
    VJ_CHECK(adapter.frames_prepared() == 4ull);

    std::cout << "test_host_gfx_frame_adapter: " << g_pass_count
              << " passed, " << g_fail_count << " failed.\n";
    return (g_fail_count == 0) ? 0 : 1;
}
