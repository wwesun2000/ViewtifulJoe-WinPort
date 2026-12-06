#include "vj_prod_dual_backend_orchestrator.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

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

bool approx_eq(float a, float b, float eps = 1e-4f) noexcept {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::gfx;

    VjProdDualBackendOrchestrator orch;
    DualOrchestratorConfig cfg{};
    cfg.output_width      = 64u;
    cfg.output_height     = 36u; // 16:9
    cfg.internal_scale    = 3u;
    cfg.msaa_samples      = 4u;
    cfg.aspect_lock       = DualAspectLock::Widescreen169;
    cfg.ubo_ring_capacity = 1024ull;
    cfg.ubo_alignment     = 256ull;
    orch.configure(cfg);

    // 1. Headless init without ICD
    std::string info;
    CHECK(!orch.submit_synchronized_frame({0.04f, 0.06f, 0.12f, 1.0f})); // before init
    CHECK(orch.initialize_headless(info));
    CHECK(!info.empty());
    CHECK(orch.vulkan_state().headless_ready);
    CHECK(orch.d3d11_state().headless_ready);
    CHECK(orch.vulkan_state().efb_width == 64u * 3u);
    CHECK(orch.d3d11_state().efb_height == 36u * 3u);

    // 2. 16:9 Live3DGameplay full parity & UBO sync
    CHECK(orch.submit_synchronized_frame({0.10f, 0.20f, 0.30f, 1.0f}));
    auto audit = orch.evaluate_parity(0u);
    CHECK(audit.all_passed);
    CHECK(audit.viewport_parity);
    CHECK(audit.ubo_hash_parity);
    CHECK(audit.ubo_offset_parity);
    CHECK(audit.golden_rgba8_parity);
    CHECK(orch.last_golden_diff().exact_match);
    CHECK(orch.last_golden_diff().mismatched_pixels == 0u);
    CHECK(orch.last_golden_diff().max_channel_delta == 0u);
    CHECK(orch.vulkan_state().last_frame_fnv1a == orch.d3d11_state().last_frame_fnv1a);
    CHECK(approx_eq(orch.last_ubo().cel_outline_depth_bias, -8.0f));
    CHECK(approx_eq(orch.last_ubo().cel_outline_slope_bias, -0.5f));
    CHECK(orch.last_ubo().ccw_front_face_locked == 1u);

    // 3. Aspect locks: 4:3, 16:9, 21:9 + FMV 4:3 pillarbox isolation
    orch.set_aspect_lock(DualAspectLock::Classic43);
    CHECK(approx_eq(orch.vulkan_state().active_viewport.content_aspect, 4.0f / 3.0f));
    CHECK(orch.vulkan_state().active_viewport.has_pillarbox_mask);
    CHECK(orch.vulkan_state().active_viewport.scissor_x > 0u);
    CHECK(orch.submit_synchronized_frame({0.25f, 0.35f, 0.45f, 1.0f}));
    // Corner pixel (0, 0) must be black pillarbox bar (0,0,0,255)
    CHECK(orch.vulkan_rgba8()[0] == 0u && orch.vulkan_rgba8()[1] == 0u &&
          orch.vulkan_rgba8()[2] == 0u && orch.vulkan_rgba8()[3] == 255u);
    CHECK(orch.d3d11_rgba8()[0] == 0u && orch.d3d11_rgba8()[3] == 255u);
    CHECK(orch.evaluate_parity(0u).all_passed);

    // 21:9 ultrawide lock on 84x36 surface
    orch.set_output_resolution(84u, 36u);
    orch.set_aspect_lock(DualAspectLock::Ultrawide219);
    CHECK(approx_eq(orch.vulkan_state().active_viewport.content_aspect, 21.0f / 9.0f));
    CHECK(!orch.vulkan_state().active_viewport.has_pillarbox_mask);
    CHECK(orch.submit_synchronized_frame({0.15f, 0.25f, 0.35f, 1.0f}));
    CHECK(orch.evaluate_parity(0u).all_passed);

    // PrerenderedFmv43 forces centered 4:3 pillarbox even under 21:9 lock
    orch.set_surface_mode(DualSurfaceMode::PrerenderedFmv43);
    CHECK(approx_eq(orch.vulkan_state().active_viewport.content_aspect, 4.0f / 3.0f));
    CHECK(orch.vulkan_state().active_viewport.has_pillarbox_mask);
    CHECK(orch.vulkan_state().active_viewport.scissor_w == 48u);
    CHECK(orch.submit_synchronized_frame({0.5f, 0.5f, 0.5f, 1.0f}));
    CHECK(orch.evaluate_parity(0u).all_passed);

    // 4. EFB copy invalidation generation symmetry
    orch.register_efb_copy_target(0x80400000u);
    orch.register_efb_copy_target(0x80440000u);
    CHECK(orch.check_efb_symmetry());
    CHECK(orch.vulkan_state().efb_copy_vaddrs.size() == 2u);

    orch.invalidate_efb_copy(0x80400000u);
    CHECK(orch.check_efb_symmetry());
    CHECK(orch.vulkan_state().efb_copy_generation == 1ull);
    CHECK(orch.d3d11_state().efb_copy_generation == 1ull);
    CHECK(orch.efb_target_generation(DualBackendKind::Vulkan13, 0x80400000u) == 1ull);
    CHECK(orch.efb_target_generation(DualBackendKind::Direct3D11, 0x80400000u) == 1ull);
    CHECK(orch.efb_target_generation(DualBackendKind::Vulkan13, 0x80440000u) == 0ull);

    // Global invalidation (dest_vaddr == 0) bumps all targets symmetrically
    orch.invalidate_efb_copy(0u);
    CHECK(orch.check_efb_symmetry());
    CHECK(orch.vulkan_state().efb_copy_generation == 2ull);
    CHECK(orch.efb_target_generation(DualBackendKind::Direct3D11, 0x80440000u) == 2ull);

    // 5. UBO ring wrap parity (capacity 1024, align 256 -> wraps after 4 frames)
    for (int i = 0; i < 3; ++i) {
        CHECK(orch.submit_synchronized_frame({0.2f, 0.3f, 0.4f, 1.0f}));
    }
    CHECK(orch.vulkan_state().ubo_ring.wrap_count >= 1ull);
    CHECK(orch.vulkan_state().ubo_ring.wrap_count == orch.d3d11_state().ubo_ring.wrap_count);
    CHECK(orch.evaluate_parity(0u).all_passed);

    // 6. Golden RGBA8 negative diff detection
    std::vector<uint8_t> tampered = orch.d3d11_rgba8();
    tampered[0] = static_cast<uint8_t>(tampered[0] ^ 0x05u);
    const auto bad_diff = VjProdDualBackendOrchestrator::compare_rgba8_frames(
        orch.config().output_width, orch.config().output_height, orch.vulkan_rgba8(), tampered, 0u);
    CHECK(!bad_diff.exact_match);
    CHECK(!bad_diff.within_tolerance);
    CHECK(bad_diff.mismatched_pixels == 1u);
    CHECK(bad_diff.max_channel_delta == 5u);

    const auto tol_diff = VjProdDualBackendOrchestrator::compare_rgba8_frames(
        orch.config().output_width, orch.config().output_height, orch.vulkan_rgba8(), tampered, 5u);
    CHECK(tol_diff.within_tolerance);

    // 7. Reset
    orch.reset();
    CHECK(!orch.vulkan_state().headless_ready);
    CHECK(orch.vulkan_state().frames_submitted == 0ull);
    CHECK(orch.vulkan_state().efb_copy_generation == 0ull);

    std::cout << "test_prod_dual_backend_orchestrator: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0 && g_assertions >= 30) ? 0 : 1;
}
