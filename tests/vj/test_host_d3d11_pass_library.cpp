#include "gfx/vj_host_d3d11_pass_library.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {

int g_assertions = 0;

void require_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        std::exit(1);
    }
}

#define CHECK(expr) require_true((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::gfx;

    // 1. Constants parity with Win32D3D11Host & Win32VulkanHost
    CHECK(std::fabs(VjHostD3d11PassLibrary::fxaa_subpix_quality() - 0.25f) < 1e-6f);
    CHECK(std::fabs(VjHostD3d11PassLibrary::fxaa_edge_threshold() - 0.166f) < 1e-6f);
    CHECK(VjHostD3d11PassLibrary::cel_outline_depth_bias_constant() == -8.0f);
    CHECK(VjHostD3d11PassLibrary::cel_outline_depth_bias_slope() == -0.5f);

    // 2. State-key & blend-route parity
    vj::GXDrawBatch opaque_b{};
    opaque_b.blend_type = 0u;
    opaque_b.z_enable = true;
    opaque_b.z_write = true;
    opaque_b.z_func = 3u;
    CHECK(VjHostD3d11PassLibrary::classify_blend_route(opaque_b) == HostD3d11BlendRoute::Opaque);
    CHECK(VjHostD3d11PassLibrary::compute_color_write_mask(opaque_b) == 0x0Fu);
    CHECK(VjHostD3d11PassLibrary::make_depth_state_key(opaque_b) == (1u | 2u | (3u << 2u)));

    vj::GXDrawBatch alpha_b = opaque_b;
    alpha_b.blend_type = 1u;
    alpha_b.blend_src = 4u;
    alpha_b.blend_dst = 5u;
    CHECK(VjHostD3d11PassLibrary::classify_blend_route(alpha_b) == HostD3d11BlendRoute::AlphaStandard);

    vj::GXDrawBatch add_b = opaque_b;
    add_b.blend_type = 1u;
    add_b.blend_src = 4u;
    add_b.blend_dst = 1u;
    CHECK(VjHostD3d11PassLibrary::classify_blend_route(add_b) == HostD3d11BlendRoute::Additive);

    vj::GXDrawBatch sub_b = opaque_b;
    sub_b.blend_subtract = true;
    CHECK(VjHostD3d11PassLibrary::classify_blend_route(sub_b) == HostD3d11BlendRoute::Subtract);

    vj::GXDrawBatch cel_b = opaque_b;
    cel_b.proj_type = 0u;
    cel_b.cull_mode = 1u;
    cel_b.tev_mode = 4u;
    CHECK(VjHostD3d11PassLibrary::is_cel_outline_pass(cel_b));
    CHECK(!VjHostD3d11PassLibrary::is_cel_outline_pass(alpha_b));

    // 3. Alpha compare UBO bit-packing parity
    vj::GXAlphaCompareState ac{};
    uint32_t ac_en = 99u;
    float ac_ref = 99.0f;
    VjHostD3d11PassLibrary::pack_alpha_compare_constants(ac, ac_en, ac_ref);
    CHECK(ac_en == 0u && ac_ref == 0.0f);

    ac.comp0 = vj::GX_CMP_GREATER;
    ac.ref0 = 64u;
    VjHostD3d11PassLibrary::pack_alpha_compare_constants(ac, ac_en, ac_ref);
    CHECK((ac_en & (1u << 31u)) != 0u);
    CHECK(std::fabs(ac_ref - (64.5f / 255.0f)) < 1e-5f);

    // 4. State block pool interning & deduplication
    int64_t mock_now_ns = 0;
    PresentClockSource mock_clock{};
    mock_clock.now_ns = [&]() { return mock_now_ns; };
    mock_clock.sleep_ns = [&](int64_t dt) { mock_now_ns += dt; };

    VjHostD3d11PassLibrary lib(4u, PresentMonitorConfig{}, mock_clock);
    const HostD3d11StateInternResult r0 = lib.intern_draw_batch_state(opaque_b, true);
    const HostD3d11StateInternResult r0_dup = lib.intern_draw_batch_state(opaque_b, true);
    CHECK(r0.handle.is_valid());
    CHECK(r0.handle == r0_dup.handle);
    CHECK(r0.canonical_key.raster.front_ccw);
    CHECK(r0.canonical_key.raster.multisample);
    CHECK(lib.find_interned_state(r0.handle.block_id) != nullptr);

    const HostD3d11StateInternResult r1 = lib.intern_draw_batch_state(alpha_b, false);
    const HostD3d11StateInternResult r2 = lib.intern_draw_batch_state(add_b, false);
    const HostD3d11StateInternResult r3 = lib.intern_draw_batch_state(sub_b, false);
    const HostD3d11StateInternResult r4 = lib.intern_draw_batch_state(cel_b, false);
    CHECK(r1.handle.block_id != r0.handle.block_id);
    CHECK(r2.handle.block_id != r1.handle.block_id);
    CHECK(r3.handle.block_id != r2.handle.block_id);
    CHECK(r4.cel_outline);

    const D3d11SbPoolStats pstats = lib.state_pool_stats();
    CHECK(pstats.live_entries == 4u);
    CHECK(pstats.cache_hits == 1ull);
    CHECK(pstats.cache_misses == 5ull);
    CHECK(pstats.evictions == 1ull);

    // 5. EFB copy SRV invalidation matching Vulkan generation semantics
    lib.register_efb_copy_target(0x01400000u);
    CHECK(lib.is_efb_copy_target(0x01400000u));
    CHECK(lib.registered_efb_copy_target_count() == 1u);
    CHECK(lib.efb_copy_generation() == 0ull);

    lib.invalidate_efb_copy_srv_cache(0x01400000u);
    CHECK(lib.efb_copy_generation() == 1ull);
    CHECK(lib.efb_copy_invalidation_count() == 1ull);
    CHECK(lib.efb_srv_generation(0x01400000u) == 1ull);

    lib.invalidate_efb_copy_srv_cache(0u);
    CHECK(lib.efb_copy_generation() == 2ull);
    CHECK(lib.efb_copy_invalidation_count() == 2ull);
    CHECK(lib.efb_srv_generation(0x01400000u) == 2ull);

    // 6. Sobel cel-outline scale compensation (1x..6x)
    CelAaConfig cel_cfg{};
    cel_cfg.internal_scale = 4u;
    cel_cfg.aa_mode = CelAaMode::Msaa4x;
    cel_cfg.base_ink_px_1x = 1.25f;
    lib.configure_cel_aa(cel_cfg);
    const CelAaRenderPlan plan = lib.build_cel_aa_plan();
    CHECK(plan.rt_width == 640u * 4u);
    CHECK(plan.rt_height == 480u * 4u);
    CHECK(plan.msaa_samples == 4u);
    CHECK(plan.backend_parity_ok);
    CHECK(plan.d3d11_cbuffer.parity_magic == 0x564A4341u);
    CHECK(VjHostD3d11PassLibrary::compute_compensated_ink_px(1.25f, 4u) > 1.25f);

    // 7. Present latency tracking
    lib.record_frame_time_ms(16.68, 1.2);
    lib.record_frame_time_ms(16.70, 1.1);
    lib.record_frame_time_ms(33.50, 2.0);
    const PresentLatencyHistogram hist = lib.build_latency_histogram();
    CHECK(hist.backend == PresentBackendKind::Direct3D11);
    CHECK(hist.total_frames == 3ull);
    CHECK(hist.sample_count == 3u);
    CHECK(hist.dropped_frames >= 1ull);
    CHECK(lib.export_latency_json().find("\"backend\":\"d3d11\"") != std::string::npos);

    std::printf("ALL %d ASSERTIONS PASSED (test_host_d3d11_pass_library)\n", g_assertions);
    return 0;
}
