#include "vj_gx_render_coordinator.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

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

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::gfx;
    using namespace vj::decompiled;

    GxRenderCoordinatorConfig cfg{};
    cfg.postprocess.pacing.spin_headroom_ns = 0;
    cfg.viewport_width  = 640u;
    cfg.viewport_height = 480u;
    cfg.internal_scale  = 2u;
    cfg.aspect_preset   = CameraAspectPreset::Standard4x3;

    VjGxRenderCoordinator coordinator(cfg);

    // 1. Scale clamping across 1x..6x for Sobel cel-outline compensation
    VJ_CHECK(coordinator.internal_scale() == 2u);
    coordinator.set_internal_scale(0u);
    VJ_CHECK(coordinator.internal_scale() == 1u);
    coordinator.set_internal_scale(99u);
    VJ_CHECK(coordinator.internal_scale() == 6u);
    for (uint32_t s = 1u; s <= 6u; ++s) {
        coordinator.set_internal_scale(s);
        VJ_CHECK(coordinator.internal_scale() == s);
    }

    // 2. HLSL shader hygiene check
    std::string offending_token{};
    VJ_CHECK(coordinator.verify_cel_shader_hygiene(offending_token));
    VJ_CHECK(offending_token.empty());

    // 3. 4:3 / 16:9 / 21:9 aspect parity and camera zoom bounds
    const float ar_4x3  = camera_aspect_ratio_value(CameraAspectPreset::Standard4x3);
    const float ar_16x9 = camera_aspect_ratio_value(CameraAspectPreset::Widescreen16x9);
    const float ar_21x9 = camera_aspect_ratio_value(CameraAspectPreset::Ultrawide21x9);
    VJ_CHECK(ar_4x3 < ar_16x9);
    VJ_CHECK(ar_16x9 < ar_21x9);

    coordinator.set_display_mode(640u, 480u, CameraAspectPreset::Standard4x3);
    GxPrePresentRequest req4x3{};
    req4x3.camera_input.player_x = 0.0f;
    req4x3.camera_input.player_y = 2.0f;
    req4x3.camera_input.zoom_in_active = false;
    req4x3.postprocess_req.pace_frame = false;
    const GxPrePresentPacket pkt4x3 = coordinator.prepare_pre_present_frame(req4x3);
    VJ_CHECK(pkt4x3.aspect_preset == CameraAspectPreset::Standard4x3);
    VJ_CHECK(pkt4x3.viewport_width == 640u);
    VJ_CHECK(pkt4x3.viewport_height == 480u);
    VJ_CHECK(pkt4x3.camera_output.half_visible_width > 0.0f);

    coordinator.set_display_mode(1920u, 1080u, CameraAspectPreset::Widescreen16x9);
    GxPrePresentRequest req16x9 = req4x3;
    req16x9.camera_input.zoom_in_active = true;
    const GxPrePresentPacket pkt16x9 = coordinator.prepare_pre_present_frame(req16x9);
    VJ_CHECK(pkt16x9.aspect_preset == CameraAspectPreset::Widescreen16x9);
    VJ_CHECK(pkt16x9.viewport_width == 1920u);
    VJ_CHECK(pkt16x9.viewport_height == 1080u);
    VJ_CHECK(pkt16x9.camera_output.aspect_ratio > pkt4x3.camera_output.aspect_ratio);

    coordinator.set_display_mode(2560u, 1080u, CameraAspectPreset::Ultrawide21x9);
    GxPrePresentRequest req21x9 = req4x3;
    req21x9.camera_input.zoom_in_active = false;
    const GxPrePresentPacket pkt21x9 = coordinator.prepare_pre_present_frame(req21x9);
    VJ_CHECK(pkt21x9.aspect_preset == CameraAspectPreset::Ultrawide21x9);
    VJ_CHECK(pkt21x9.camera_output.aspect_ratio > pkt16x9.camera_output.aspect_ratio);
    VJ_CHECK(pkt21x9.camera_output.half_visible_width > pkt4x3.camera_output.half_visible_width);

    // 4. Particle spawning, hit-stop shake, and VFX integration
    coordinator.trigger_hit_stop_shake(0.75f, 3u);
    VJ_CHECK(coordinator.camera_director().hit_stop_frames_remaining() == 3u);

    const uint32_t spawned_burst = coordinator.spawn_henshin_burst(320.0f, 240.0f, 6u);
    VJ_CHECK(spawned_burst > 0u);

    ComicParticleSpawnDesc custom_desc{};
    custom_desc.kind = ComicEffectKind::ImpactStarburst;
    custom_desc.virtual_x = 160.0f;
    custom_desc.virtual_y = 120.0f;
    custom_desc.lifetime_sec = 0.5f;
    const uint32_t custom_seq = coordinator.spawn_particle(custom_desc);
    VJ_CHECK(custom_seq > 0u);
    VJ_CHECK(coordinator.particle_pool().active_count() >= 2u);

    GxPrePresentRequest vfx_req{};
    vfx_req.dt_sec = 1.0f / 60.0f;
    vfx_req.postprocess_req.frame_counter = 3u;
    vfx_req.postprocess_req.pace_frame = false;
    const GxPrePresentPacket vfx_pkt = coordinator.prepare_pre_present_frame(vfx_req);
    VJ_CHECK(vfx_pkt.active_particles >= 2u);
    VJ_CHECK(!vfx_pkt.particle_quads.empty());
    VJ_CHECK(vfx_pkt.camera_output.in_hit_stop);

    // 5. HD texture lookup miss -> clean fallback + disabled toggle check
    const std::vector<uint8_t> synthetic_tex(64u, uint8_t{0xABu});
    const HdTextureLookupResult miss_res = coordinator.resolve_texture_or_fallback(
        8u, 8u, static_cast<uint8_t>(vj::GX_TF_RGBA8), synthetic_tex
    );
    VJ_CHECK(!miss_res.found_in_pack);
    VJ_CHECK(miss_res.fallback_to_original);
    VJ_CHECK(miss_res.surface == nullptr);

    coordinator.hd_assets().set_hd_textures_enabled(false);
    const HdTextureLookupResult disabled_res = coordinator.resolve_texture_or_fallback(
        8u, 8u, static_cast<uint8_t>(vj::GX_TF_RGBA8), synthetic_tex
    );
    VJ_CHECK(disabled_res.fallback_to_original);

    const GxRenderCoordinatorStats st = coordinator.stats();
    VJ_CHECK(st.frames_prepared == 4ull);
    VJ_CHECK(st.texture_lookups == 2ull);
    VJ_CHECK(st.texture_fallbacks == 2ull);
    VJ_CHECK(st.texture_hd_hits == 0ull);
    VJ_CHECK(st.active_particles >= 2u);

    // 6. Clean reset restores counters
    coordinator.reset();
    const GxRenderCoordinatorStats st_after_reset = coordinator.stats();
    VJ_CHECK(st_after_reset.frames_prepared == 0ull);
    VJ_CHECK(st_after_reset.texture_lookups == 0ull);
    VJ_CHECK(st_after_reset.active_particles == 0u);

    std::cout << "test_gx_render_coordinator: passed=" << g_passed << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
