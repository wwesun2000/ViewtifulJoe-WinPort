#include "vj_v12_vwatch_vfx_guard.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

std::vector<uint8_t> make_smooth_rgba8(uint32_t w, uint32_t h) {
    std::vector<uint8_t> buf(static_cast<size_t>(w) * h * 4u, 255u);
    for (uint32_t y = 0u; y < h; ++y) {
        for (uint32_t x = 0u; x < w; ++x) {
            const size_t o = (static_cast<size_t>(y) * w + x) * 4u;
            buf[o] = static_cast<uint8_t>(60u + (x * 120u) / w);
            buf[o + 1u] = static_cast<uint8_t>(80u + (y * 100u) / h);
            buf[o + 2u] = 140u;
            buf[o + 3u] = 255u;
        }
    }
    return buf;
}

} // namespace

int main() {
    using namespace vj;

    // 1. Slow mode: full-width sepia film grain + sprocket borders, HUD untouched
    {
        VjV12DrawPassDesc slow_post{};
        slow_post.vfx_bitmask = kVjV12BitVfxSlow;
        const auto vk = VjV12VWatchVfxGuard::compute_expansion(
            slow_post, VjV12AspectPreset::Widescreen16x9, VjV12RenderBackend::Vulkan13);
        const auto d3 = VjV12VWatchVfxGuard::compute_expansion(
            slow_post, VjV12AspectPreset::Widescreen16x9, VjV12RenderBackend::Direct3D11);
        check(vk.mode == VjV12VWatchMode::Slow, "Slow mode classification");
        check(vk.expand_to_full_width, "Slow post-pass expands to full width");
        check(vk.sepia_tint_strength > 0.5f, "Slow sepia tint strength set");
        check(vk.sprocket_band_height_ndc > 0.05f, "Slow sprocket band height set");
        check(VjV12VWatchVfxGuard::compare_backend_parity(vk, d3).parity_ok, "Slow Vulkan vs D3D11 parity");

        VjV12DrawPassDesc hud = slow_post;
        hud.is_hud_element = true;
        const auto hud_p = VjV12VWatchVfxGuard::compute_expansion(
            hud, VjV12AspectPreset::Ultrawide21x9, VjV12RenderBackend::Vulkan13);
        check(!hud_p.expand_to_full_width && hud_p.preserve_43_hud_scale, "HUD icons stay 4:3 during Slow");
    }

    // 2. Mach Speed: full-width afterimage & speed-line edge extension
    {
        VjV12DrawPassDesc mach{};
        mach.vfx_bitmask = kVjV12BitVfxMach;
        const auto p = VjV12VWatchVfxGuard::compute_expansion(
            mach, VjV12AspectPreset::Ultrawide21x9, VjV12RenderBackend::Direct3D11);
        check(p.mode == VjV12VWatchMode::MachSpeed, "MachSpeed mode classification");
        check(p.expand_to_full_width, "MachSpeed expands to full width");
        check(p.afterimage_spread_scale > 1.7f, "MachSpeed afterimage spread scales for 21:9");
        check(p.speedline_edge_extension > 0.3f, "MachSpeed speedline edge extension positive");
    }

    // 3. Zoom In: centered 128x128 IA8 spotlight vignette mask + crisp cel outline
    {
        VjV12DrawPassDesc zoom{};
        zoom.vfx_bitmask = kVjV12BitVfxZoom;
        zoom.gx_tex_format = kVjV12GxTexFmtIA8;
        zoom.texture_width = 128u;
        zoom.texture_height = 128u;
        const auto vk = VjV12VWatchVfxGuard::compute_expansion(
            zoom, VjV12AspectPreset::Widescreen16x9, VjV12RenderBackend::Vulkan13);
        const auto d3 = VjV12VWatchVfxGuard::compute_expansion(
            zoom, VjV12AspectPreset::Widescreen16x9, VjV12RenderBackend::Direct3D11);
        check(vk.mode == VjV12VWatchMode::ZoomIn, "ZoomIn mode classification");
        check(vk.is_zoom_ia8_spotlight, "128x128 IA8 spotlight detected");
        check(vk.expand_to_full_width && vk.preserve_cel_outline, "ZoomIn expands spotlight and preserves cel outline");
        check(vk.uv_scale_x > 1.3f && vk.uv_offset_x < 0.0f, "ZoomIn UV compensates for 16:9 sidebars");
        check(VjV12VWatchVfxGuard::compare_backend_parity(vk, d3).parity_ok, "ZoomIn Vulkan vs D3D11 parity");
    }

    // 4. Synthetic RGBA8 seam check (smooth passes, hard 4:3 pillar edge fails)
    {
        auto smooth = make_smooth_rgba8(160u, 90u);
        const auto ok_seam = VjV12VWatchVfxGuard::verify_widescreen_seams_rgba8(
            smooth.data(), 160u, 90u, VjV12AspectPreset::Widescreen16x9);
        check(ok_seam.seam_ok, "Smooth 16:9 frame passes seam check");

        auto broken = smooth;
        for (uint32_t y = 0u; y < 90u; ++y) {
            for (uint32_t x = 0u; x < 20u; ++x) {
                const size_t o = (static_cast<size_t>(y) * 160u + x) * 4u;
                broken[o] = 0u;
                broken[o + 1u] = 0u;
                broken[o + 2u] = 0u;
            }
        }
        const auto bad_seam = VjV12VWatchVfxGuard::verify_widescreen_seams_rgba8(
            broken.data(), 160u, 90u, VjV12AspectPreset::Widescreen16x9);
        check(!bad_seam.seam_ok, "Hard 4:3 pillar cut fails seam check");
    }

    // 5. Synthetic RGBA8 cel-outline continuity check (closed rectangle passes, sparse dots fail)
    {
        auto canvas = make_smooth_rgba8(64u, 64u);
        for (uint32_t x = 16u; x <= 48u; ++x) {
            for (uint32_t y : {16u, 48u}) {
                const size_t o = (static_cast<size_t>(y) * 64u + x) * 4u;
                canvas[o] = 8u;
                canvas[o + 1u] = 8u;
                canvas[o + 2u] = 8u;
            }
        }
        for (uint32_t y = 16u; y <= 48u; ++y) {
            for (uint32_t x : {16u, 48u}) {
                const size_t o = (static_cast<size_t>(y) * 64u + x) * 4u;
                canvas[o] = 8u;
                canvas[o + 1u] = 8u;
                canvas[o + 2u] = 8u;
            }
        }
        const auto good_outline = VjV12VWatchVfxGuard::verify_cel_outline_continuity_rgba8(
            canvas.data(), 64u, 64u);
        check(good_outline.outline_ok && good_outline.broken_segment_count == 0u, "Closed cel outline is continuous");

        auto dotted = make_smooth_rgba8(64u, 64u);
        for (uint32_t x = 10u; x < 54u; x += 4u) {
            const size_t o = (static_cast<size_t>(32u) * 64u + x) * 4u;
            dotted[o] = 5u;
            dotted[o + 1u] = 5u;
            dotted[o + 2u] = 5u;
        }
        const auto bad_outline = VjV12VWatchVfxGuard::verify_cel_outline_continuity_rgba8(
            dotted.data(), 64u, 64u);
        check(!bad_outline.outline_ok, "Broken dotted outline fails continuity check");
    }

    if (g_failures != 0) {
        std::cerr << "[SUMMARY] test_v12_vwatch_vfx_guard failed with " << g_failures << " errors.\n";
        return 1;
    }
    std::cout << "[PASS] test_v12_vwatch_vfx_guard (all V-Watch Slow/Mach/Zoom & RGBA8 checks OK)\n";
    return 0;
}
