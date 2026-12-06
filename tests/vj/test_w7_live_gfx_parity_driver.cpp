#include "gfx/vj_w7_live_gfx_parity_driver.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

bool near_f(float a, float b, float eps = 1e-2f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

int main() {
    using namespace vj::gfx;

    VjW7LiveGfxParityDriver driver;

    // 1. Pre-init guards & invalid config rejection
    VJ_CHECK(!driver.is_initialized());
    {
        W7GfxFramePacket p{};
        VJ_CHECK(!driver.submit_frame(p).ok);
        VJ_CHECK(!driver.compare_headless_backends(p).both_initialized);
    }
    {
        W7GfxDriverConfig bad{};
        bad.output_width = 8u;
        bad.output_height = 8u;
        std::string diag;
        VJ_CHECK(!driver.initialize_dual_headless(bad, diag));
        VJ_CHECK(!diag.empty());
    }

    // 2. Headless Vulkan 1.3 + D3D11 dual init parity
    W7GfxDriverConfig cfg{};
    cfg.primary_backend = W7GfxBackendKind::Vulkan13;
    cfg.aspect_mode     = W7GfxAspectMode::Widescreen169;
    cfg.output_width    = 128u;
    cfg.output_height   = 72u;
    cfg.internal_scale  = 3u;
    cfg.base_cel_ink_px = 1.5f;
    cfg.headless        = true;

    std::string init_diag;
    VJ_CHECK(driver.initialize_dual_headless(cfg, init_diag));
    VJ_CHECK(driver.is_initialized());
    VJ_CHECK(driver.vulkan_track().initialized);
    VJ_CHECK(driver.d3d11_track().initialized);
    VJ_CHECK(driver.vulkan_track().efb_width == 1920u);
    VJ_CHECK(driver.d3d11_track().efb_height == 1440u);

    // 3. Symmetric 2D ortho bounds validation across 4:3, 16:9, 21:9
    const auto o43 = VjW7LiveGfxParityDriver::compute_symmetric_2d_ortho(W7GfxAspectMode::Classic43);
    VJ_CHECK(o43.symmetric_around_320);
    VJ_CHECK(near_f(o43.left, 0.0f) && near_f(o43.right, 640.0f));

    const auto o169 = VjW7LiveGfxParityDriver::compute_symmetric_2d_ortho(W7GfxAspectMode::Widescreen169);
    VJ_CHECK(o169.symmetric_around_320);
    VJ_CHECK(near_f(o169.left, -106.67f) && near_f(o169.right, 746.67f));
    VJ_CHECK(near_f((o169.left + o169.right) * 0.5f, 320.0f));

    const auto o219 = VjW7LiveGfxParityDriver::compute_symmetric_2d_ortho(W7GfxAspectMode::Ultrawide219);
    VJ_CHECK(o219.symmetric_around_320);
    VJ_CHECK(near_f(o219.left, -240.0f) && near_f(o219.right, 880.0f));
    VJ_CHECK(near_f((o219.left + o219.right) * 0.5f, 320.0f));

    // 4. DEC-022 Live3DGameplay 16:9 expansion vs PrerenderedFmvMovie 4:3 pillarbox isolation
    W7GfxFramePacket live3d{};
    live3d.frame_index  = 1ull;
    live3d.surface_kind = W7GfxSurfaceKind::Live3DGameplay;
    live3d.vfx_bitmask  = kW7GfxVfxNone;
    live3d.gx_frame.draw_batches.resize(2u);

    const auto cmp_live = driver.compare_headless_backends(live3d);
    VJ_CHECK(cmp_live.all_passed);
    VJ_CHECK(cmp_live.rgba8_exact_match);
    VJ_CHECK(cmp_live.viewport_parity && cmp_live.ortho_parity && cmp_live.scissor_parity);
    VJ_CHECK(!driver.vulkan_track().viewport_plan.pillarbox_locked_43);
    VJ_CHECK(driver.vulkan_track().viewport_plan.active_rect.width == 128u);
    VJ_CHECK(driver.vulkan_track().viewport_plan.left_pillarbox.width == 0u);

    // PrerenderedFmvMovie must lock 4:3 pillarbox (96x72 centered inside 128x72 -> 16px left & right bars)
    W7GfxFramePacket fmv{};
    fmv.frame_index  = 2ull;
    fmv.surface_kind = W7GfxSurfaceKind::PrerenderedFmvMovie;
    fmv.vfx_bitmask  = kW7GfxVfxSlow; // FMV must remain 4:3 pillarboxed, not sprocket-clamped
    fmv.has_xfb_yuy2 = true;
    fmv.xfb_width    = 32u;
    fmv.xfb_height   = 24u;
    fmv.xfb_bytes.assign(32u * 24u * 2u, 0x80u);

    const auto cmp_fmv = driver.compare_headless_backends(fmv);
    VJ_CHECK(cmp_fmv.all_passed);
    VJ_CHECK(cmp_fmv.rgba8_exact_match);
    VJ_CHECK(driver.vulkan_track().viewport_plan.pillarbox_locked_43);
    VJ_CHECK(driver.vulkan_track().viewport_plan.active_rect.x == 16u);
    VJ_CHECK(driver.vulkan_track().viewport_plan.active_rect.width == 96u);
    VJ_CHECK(driver.vulkan_track().viewport_plan.left_pillarbox.width == 16u);
    VJ_CHECK(driver.vulkan_track().viewport_plan.right_pillarbox.width == 16u);
    VJ_CHECK(!driver.vulkan_track().viewport_plan.sprocket_clamped);
    // Verify pillarbox pixel (0, 0) is pure black RGBA(0,0,0,255)
    VJ_CHECK(driver.vulkan_track().offscreen_rgba8[0] == 0u && driver.vulkan_track().offscreen_rgba8[3] == 255u);

    // 5. Slow / Mach / Zoom VFX film-sprocket scissor clamps on Live3DGameplay
    W7GfxFramePacket slow_pkt = live3d;
    slow_pkt.frame_index    = 3ull;
    slow_pkt.vfx_bitmask    = kW7GfxVfxSlow;
    slow_pkt.slow_intensity = 1.0f;
    const auto cmp_slow = driver.compare_headless_backends(slow_pkt);
    VJ_CHECK(cmp_slow.all_passed);
    VJ_CHECK(driver.vulkan_track().viewport_plan.sprocket_clamped);
    VJ_CHECK(driver.vulkan_track().viewport_plan.sprocket_top_px > 0u);
    VJ_CHECK(driver.vulkan_track().viewport_plan.scissor_rect.height < 72u);

    W7GfxFramePacket mach_pkt = live3d;
    mach_pkt.frame_index = 4ull;
    mach_pkt.vfx_bitmask = 0x00010000u; // ProdWs Mach flag compatibility
    const auto cmp_mach = driver.compare_headless_backends(mach_pkt);
    VJ_CHECK(cmp_mach.all_passed);
    VJ_CHECK(driver.vulkan_track().viewport_plan.sprocket_clamped);

    W7GfxFramePacket zoom_pkt = live3d;
    zoom_pkt.frame_index = 5ull;
    zoom_pkt.vfx_bitmask = kW7GfxVfxZoom;
    const auto cmp_zoom = driver.compare_headless_backends(zoom_pkt);
    VJ_CHECK(cmp_zoom.all_passed);
    VJ_CHECK(driver.vulkan_track().viewport_plan.sprocket_top_px >= driver.d3d11_track().viewport_plan.sprocket_top_px);

    // 6. Cel-outline thickness scaling across 1x..6x (and clamping >6x)
    driver.set_internal_scale(6u);
    VJ_CHECK(driver.vulkan_track().cel_outline.clamped_scale == 6u);
    VJ_CHECK(near_f(driver.vulkan_track().cel_outline.scaled_thickness_px, 9.0f));
    driver.set_internal_scale(10u);
    VJ_CHECK(driver.vulkan_track().cel_outline.clamped_scale == 6u);
    driver.set_internal_scale(0u);
    VJ_CHECK(driver.vulkan_track().cel_outline.clamped_scale == 1u);

    // 7. GXCopyTex EFB cache invalidation parity across Vulkan 1.3 and D3D11
    driver.register_efb_copy_target(0x80200000u);
    driver.register_efb_copy_target(0x80240000u);
    driver.invalidate_efb_copy_cache(0x80200000u);
    driver.invalidate_efb_copy_cache(0u);
    VJ_CHECK(driver.vulkan_track().efb_invalidations == 2ull);
    VJ_CHECK(driver.d3d11_track().efb_invalidations == 2ull);
    VJ_CHECK(driver.vulkan_track().efb_generation == driver.d3d11_track().efb_generation);
    VJ_CHECK(driver.vulkan_track().efb_copy_targets.size() == 2u);

    const auto cmp_after_efb = driver.compare_headless_backends(live3d);
    VJ_CHECK(cmp_after_efb.efb_invalidation_parity);
    VJ_CHECK(cmp_after_efb.all_passed);

    // 8. 21:9 aspect switch + single-backend submit_frame + shutdown
    driver.set_aspect_mode(W7GfxAspectMode::Ultrawide219);
    const auto sub_res = driver.submit_frame(live3d);
    VJ_CHECK(sub_res.ok);
    VJ_CHECK(near_f(sub_res.ortho_bounds.left, -240.0f));
    VJ_CHECK(near_f(sub_res.ortho_bounds.right, 880.0f));

    driver.shutdown();
    VJ_CHECK(!driver.is_initialized());
    VJ_CHECK(!driver.vulkan_track().initialized);
    VJ_CHECK(!driver.d3d11_track().initialized);

    std::cout << "[test_w7_live_gfx_parity_driver] passed=" << g_pass
              << " failed=" << g_fail << "\n";
    return (g_fail == 0 && g_pass >= 40) ? 0 : 1;
}
