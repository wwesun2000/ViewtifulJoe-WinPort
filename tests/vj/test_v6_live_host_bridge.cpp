#include "../../src/runtime/vj_v6_live_host_bridge.hpp"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

vj::GXFrameData make_sample_ortho_frame() {
    vj::GXFrameData frame{};
    frame.disp_copy_src[0] = 0u;
    frame.disp_copy_src[1] = 0u;
    frame.disp_copy_src[2] = 512u;
    frame.disp_copy_src[3] = 448u;

    // Fullscreen quad (0,0)-(512,448) with [0..1] UVs for ZoomSpotlightMask
    vj::GXVertex v0{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.5f}, {0.0f, 0.0f}};
    vj::GXVertex v1{{512.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.5f}, {1.0f, 0.0f}};
    vj::GXVertex v2{{512.0f, 448.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.5f}, {1.0f, 1.0f}};
    vj::GXVertex v3{{0.0f, 448.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.5f}, {0.0f, 1.0f}};
    // Fullscreen quad (0,0)-(512,448) with tiled [0..8]x[0..7] UVs for repeating film grain
    vj::GXVertex g0{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.5f}, {0.0f, 0.0f}};
    vj::GXVertex g1{{512.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.5f}, {8.0f, 0.0f}};
    vj::GXVertex g2{{512.0f, 448.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.5f}, {8.0f, 7.0f}};
    vj::GXVertex g3{{0.0f, 448.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.5f}, {0.0f, 7.0f}};
    frame.vertices = {v0, v1, v2, v3, g0, g1, g2, g3};
    frame.indices = {0u, 1u, 2u, 0u, 2u, 3u, 4u, 5u, 6u, 4u, 6u, 7u};

    auto set_ortho_512x448 = [](vj::GXDrawBatch& b) {
        b.proj_mtx[0][0] = 2.0f / 512.0f;
        b.proj_mtx[0][3] = -1.0f;
        b.proj_mtx[1][1] = -2.0f / 448.0f;
        b.proj_mtx[1][3] = 1.0f;
        b.proj_mtx[2][2] = -1.0f;
        b.proj_mtx[3][3] = 1.0f;
    };

    // Batch 0: 128x128 IA8 non-repeating radial ZoomSpotlightMask
    vj::GXDrawBatch zoom_batch{};
    zoom_batch.proj_type = 1u;
    set_ortho_512x448(zoom_batch);
    zoom_batch.index_offset = 0u;
    zoom_batch.index_count = 6u;
    zoom_batch.blend_type = 1u;
    zoom_batch.has_texture = true;
    zoom_batch.texture.format = vj::GX_TF_IA8;
    zoom_batch.texture.width = 128u;
    zoom_batch.texture.height = 128u;
    zoom_batch.texture.wrap_s = 0u;
    zoom_batch.texture.wrap_t = 0u;
    frame.draw_batches.push_back(zoom_batch);

    // Batch 1: Repeating film grain overlay (tiled UVs 8x7)
    vj::GXDrawBatch grain_batch{};
    grain_batch.proj_type = 1u;
    set_ortho_512x448(grain_batch);
    grain_batch.index_offset = 6u;
    grain_batch.index_count = 6u;
    grain_batch.blend_type = 1u;
    grain_batch.has_texture = true;
    grain_batch.texture.format = vj::GX_TF_I8;
    grain_batch.texture.width = 64u;
    grain_batch.texture.height = 64u;
    grain_batch.texture.wrap_s = 1u;
    grain_batch.texture.wrap_t = 1u;
    frame.draw_batches.push_back(grain_batch);

    return frame;
}

void test_default_shadow_mode_is_read_only() {
    vj::VjV6LiveHostBridge bridge{};
    assert(bridge.is_shadow_mode());

    bridge.begin_frame(42ull, vj::VjV3RenderBackend::Vulkan13);

    // Input in shadow mode computes telemetry without applying dodge override
    vj::VjV6InputFrameRequest req{};
    req.raw_stick_x = 4000;
    req.raw_stick_y = -28000;
    req.raw_trigger_l = 220u;
    const auto in_res = bridge.process_input(req);
    assert(in_res.shadow_mode_active);
    assert(!in_res.applied_dodge_filter);
    assert(!in_res.applied_trigger_curve);
    assert(in_res.dodge_output.dodge_intent == vj::runtime::VjV3DodgeIntent::DodgeHighDown);

    // Audio in shadow mode NEVER mutates caller PCM buffer
    std::vector<int16_t> pcm = {32000, -32000, 31000, -31000};
    const std::vector<int16_t> orig = pcm;
    const auto aud_res = bridge.process_audio_block(pcm.data(), 2u, false);
    assert(aud_res.shadow_mode_active);
    assert(!aud_res.buffer_mutated);
    assert(pcm == orig);
    assert(aud_res.observed_peak_abs > 0.95f);

    const std::string json = bridge.export_mcp_diag_json();
    assert(json.find("\"component\":\"VjV6LiveHostBridge\"") != std::string::npos);
    assert(json.find("\"shadow_mode\":true") != std::string::npos);
    assert(json.find("\"buffer_mutated\":false") != std::string::npos);
}

void test_opt_in_active_mode_and_dual_backend_parity() {
    vj::VjV6HostBridgeConfig cfg{};
    cfg.shadow_mode = false;
    cfg.enable_dodge_axis_filter = true;
    cfg.enable_vfx_trigger_curve = true;
    cfg.enable_audio_soft_limiter = true;
    cfg.enable_live_combat_l10n = true;
    cfg.enable_film_grain_audit = true;

    vj::VjV6LiveHostBridge bridge(cfg);
    assert(!bridge.is_shadow_mode());
    bridge.begin_frame(100ull, vj::VjV3RenderBackend::Vulkan13);

    // Vertical dodge suppresses small horizontal X leakage
    vj::VjV6InputFrameRequest req{};
    req.raw_stick_x = 5000;
    req.raw_stick_y = -29000;
    req.raw_trigger_l = 230u;
    const auto in_res = bridge.process_input(req);
    assert(in_res.applied_dodge_filter);
    assert(in_res.applied_trigger_curve);
    assert(in_res.effective_stick_x == 0);
    assert(in_res.slow_l_digital);

    // Audio soft limiter compresses hot PCM samples in-place
    std::vector<int16_t> pcm = {32700, -32700, 32000, -32000};
    const auto aud_res = bridge.process_audio_block(pcm.data(), 2u, false);
    assert(aud_res.buffer_mutated);
    assert(aud_res.limiter_stats.samples_soft_limited > 0ull);
    assert(pcm[0] < 32700);

    // Dual-backend ortho audit parity
    const auto frame = make_sample_ortho_frame();
    const auto vk_snap = bridge.observe_ortho_batch(frame, vj::VjV3RenderBackend::Vulkan13);
    const auto d3d_snap = bridge.observe_ortho_batch(frame, vj::VjV3RenderBackend::Direct3D11);
    assert(vk_snap.zoom_spotlight_count == 1u);
    assert(vk_snap.film_grain_vignette_count == 1u);
    assert(d3d_snap.zoom_spotlight_count == 1u);
    assert(bridge.diag_summary().dual_backend_parity_checked);
    assert(bridge.diag_summary().dual_backend_parity_passed);
    assert(bridge.last_parity_report().parity_passed);

    // Live combat L10n resolution
    vj::l10n::VjV3LiveTelemetrySample telem{};
    telem.frame_counter = 100ull;
    telem.vfx_active_bitmask = vj::l10n::kVjV3MaskForestLive;
    telem.vwatch_just_acquired = true;
    const auto em = bridge.resolve_combat_l10n(telem);
    assert(em.phase == vj::l10n::VjV3CombatL10nPhase::VWatchUnlocked);
    assert(em.zero_center_demo_overlap);
    assert(!em.cues.empty());

    const std::string json = bridge.export_mcp_diag_json();
    assert(json.find("\"shadow_mode\":false") != std::string::npos);
    assert(json.find("\"dual_backend_parity_passed\":true") != std::string::npos);
    assert(json.find("\"phase\":\"VWatchUnlocked\"") != std::string::npos);
}

} // namespace

int main() {
    test_default_shadow_mode_is_read_only();
    test_opt_in_active_mode_and_dual_backend_parity();
    std::cout << "[PASS] test_v6_live_host_bridge (all assertions passed)\n";
    return 0;
}
