#include "../../src/gfx/vj_v7_dual_backend_render_pack.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

namespace {

vj::GXFrameData make_synthetic_ortho_frame() {
    using namespace vj;
    GXFrameData frame{};
    frame.disp_copy_src[0] = 0u;
    frame.disp_copy_src[1] = 0u;
    frame.disp_copy_src[2] = 512u;
    frame.disp_copy_src[3] = 448u;

    // Quad 0: Fullscreen tiled film-grain pass (tiled UVs > 1.25f)
    frame.vertices.push_back({{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.35f}, {0.0f, 0.0f}});
    frame.vertices.push_back({{512.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.35f}, {4.0f, 0.0f}});
    frame.vertices.push_back({{512.0f, 448.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.35f}, {4.0f, 4.0f}});
    frame.vertices.push_back({{0.0f, 448.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.35f}, {0.0f, 4.0f}});
    frame.indices.insert(frame.indices.end(), {0u, 1u, 2u, 0u, 2u, 3u});

    GXDrawBatch grain{};
    grain.index_offset = 0u;
    grain.index_count = 6u;
    grain.proj_type = 1u;
    grain.proj_mtx[0][0] = 2.0f / 512.0f; grain.proj_mtx[0][3] = -1.0f;
    grain.proj_mtx[1][1] = -2.0f / 448.0f; grain.proj_mtx[1][3] = 1.0f;
    grain.proj_mtx[2][2] = -1.0f; grain.proj_mtx[3][3] = 1.0f;
    grain.has_texture = true;
    grain.texture.width = 64u;
    grain.texture.height = 64u;
    grain.texture.format = GX_TF_I8;
    grain.blend_type = 1u;
    frame.draw_batches.push_back(grain);

    // Quad 1: Sub-fullscreen 2D HUD badge (must stay in centered 4:3 safe zone)
    frame.vertices.push_back({{32.0f, 24.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}});
    frame.vertices.push_back({{160.0f, 24.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}});
    frame.vertices.push_back({{160.0f, 72.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}});
    frame.vertices.push_back({{32.0f, 72.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}});
    frame.indices.insert(frame.indices.end(), {4u, 5u, 6u, 4u, 6u, 7u});

    GXDrawBatch hud{};
    hud.index_offset = 6u;
    hud.index_count = 6u;
    hud.proj_type = 1u;
    hud.proj_mtx[0][0] = 2.0f / 512.0f; hud.proj_mtx[0][3] = -1.0f;
    hud.proj_mtx[1][1] = -2.0f / 448.0f; hud.proj_mtx[1][3] = 1.0f;
    hud.proj_mtx[2][2] = -1.0f; hud.proj_mtx[3][3] = 1.0f;
    hud.has_texture = true;
    hud.texture.width = 128u;
    hud.texture.height = 48u;
    hud.texture.format = GX_TF_RGBA8;
    frame.draw_batches.push_back(hud);

    return frame;
}

} // namespace

int main() {
    using namespace vj;

    VjV7DualBackendRenderConfig cfg{};
    cfg.render_width = 2560u;
    cfg.render_height = 1080u;
    cfg.target_aspect = kVjV6Aspect21x9;

    VjV7DualBackendRenderPack pack(cfg);
    assert(pack.is_shadow_mode());

    const auto vk_frame = make_synthetic_ortho_frame();
    const auto d3d_frame = make_synthetic_ortho_frame();

    VjV7DualBackendFrameInput in{};
    in.frame_index = 42ull;
    in.dt_seconds = 1.0f / 60.0f;
    in.vfx_bitmask = kVjV6VfxBitSlow | kVjV6VfxBitZoomIn;
    in.camera_fovy_deg = 50.0f;
    in.vulkan_frame = &vk_frame;
    in.d3d11_frame = &d3d_frame;
    for (size_t i = 0u; i < kVjV6ToonRampWidth; ++i) {
        in.ramp_lut_u[i] = static_cast<float>(i) / static_cast<float>(kVjV6ToonRampWidth - 1u);
    }
    in.toon_in.xf_light_diffuse[0] = 0.75f;
    const auto ref_toon = VjV6ToonRampParityVerifier::evaluate_toon_ramp_cpu(in.toon_in, in.ramp_lut_u);
    in.d3d11_toon_sample = ref_toon;
    in.vulkan_toon_sample = ref_toon;

    in.env0_in.env0_reg = kVjV6Env0ReplaceMode;
    in.d3d11_env0_sample = in.env0_in.tex_color;
    in.vulkan_env0_sample = in.env0_in.tex_color;

    const auto rep = pack.evaluate_dual_backend_frame(in);
    assert(rep.overall_parity_passed);
    assert(rep.camera_parity_passed);
    assert(rep.vfx_uniform_parity_passed);
    assert(rep.ortho_batch_parity_passed);
    assert(rep.toon_invariants_passed);
    assert(rep.zero_pillar_seams_verified);
    assert(rep.rule3_hud_preserved);
    assert(rep.film_grain_batches_mitigated == 1u);
    assert(rep.hud_safe_zone_batches == 1u);
    assert(rep.active_vfx_priority == VjV6VfxPriorityMode::SlowPlusZoom);
    assert(std::fabs(rep.hor_plus_scale - (kVjV6NativeAspect4x3 / kVjV6Aspect21x9)) < 1e-5f);

    const std::string json = pack.export_report_json(rep);
    assert(json.find("\"overall_parity_passed\":true") != std::string::npos);

    // Negative test: mismatch in toon sample must fail overall parity
    in.d3d11_toon_sample.r = 0.0f;
    const auto rep_fail = pack.evaluate_dual_backend_frame(in);
    assert(!rep_fail.toon_invariants_passed);
    assert(!rep_fail.overall_parity_passed);

    std::cout << "[PASS] test_v7_dual_backend_render_pack\n";
    return 0;
}
