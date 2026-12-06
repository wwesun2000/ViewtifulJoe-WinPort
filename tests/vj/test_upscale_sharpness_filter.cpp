#include "../../src/gfx/vj_upscale_sharpness_filter.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::gfx;

    // 1. Config clamping ([0..1] strength, [1..6] upscale_factor) & 32-byte UBO packing
    SharpRcasConfig raw_cfg{};
    raw_cfg.enabled               = true;
    raw_cfg.strength              = 2.5f;  // clamps to 1.0
    raw_cfg.upscale_factor        = 12u;   // clamps to 6
    raw_cfg.ink_protect_threshold = -0.5f; // clamps to 0.0

    VjUpscaleSharpnessFilter filt(raw_cfg);
    VJ_CHECK(std::fabs(filt.config().strength - 1.0f) < 1e-5f);
    VJ_CHECK(filt.config().upscale_factor == 6u);
    VJ_CHECK(std::fabs(filt.config().ink_protect_threshold) < 1e-5f);

    raw_cfg.strength = -0.3f;
    raw_cfg.upscale_factor = 0u;
    filt.set_config(raw_cfg);
    VJ_CHECK(std::fabs(filt.config().strength) < 1e-5f);
    VJ_CHECK(filt.config().upscale_factor == 1u);

    SharpRcasConfig normal_cfg{};
    normal_cfg.enabled               = true;
    normal_cfg.strength              = 0.8f;
    normal_cfg.upscale_factor        = 3u;
    normal_cfg.ink_protect_threshold = 0.15f;
    normal_cfg.halo_clamp_enable     = true;
    filt.set_config(normal_cfg);

    const auto ubo = filt.pack_gpu_ubo(1920u, 1080u);
    VJ_CHECK(sizeof(ubo) == 32u);
    VJ_CHECK(ubo.enabled == 1u);
    VJ_CHECK(ubo.halo_clamp_enable == 1u);
    VJ_CHECK(ubo.upscale_factor == 3u);
    VJ_CHECK(ubo.rcas_lobe_weight < 0.0f);
    VJ_CHECK(std::fabs(ubo.inv_width - (1.0f / 1920.0f)) < 1e-6f);
    VJ_CHECK(std::fabs(ubo.inv_height - (1.0f / 1080.0f)) < 1e-6f);

    // 2. Zero-halo invariance on flat cel-shaded colors (4x4 uniform crimson)
    std::vector<uint8_t> flat(4u * 4u * 4u, uint8_t{0u});
    for (size_t i = 0u; i < 16u; ++i) {
        flat[i * 4u + 0u] = 220u;
        flat[i * 4u + 1u] = 40u;
        flat[i * 4u + 2u] = 50u;
        flat[i * 4u + 3u] = 255u;
    }
    std::vector<uint8_t> flat_out;
    SharpRcasFilterStats st_flat{};
    VJ_CHECK(filt.apply_rgba8(4u, 4u, flat, flat_out, &st_flat));
    VJ_CHECK(flat_out == flat);
    VJ_CHECK(st_flat.pixels_processed == 16ull);
    VJ_CHECK(st_flat.ink_pixels_protected == 0ull);

    // 3. Comic ink outline protection & zero-halo clamping on high-contrast edge (5x5)
    std::vector<uint8_t> edge(5u * 5u * 4u, uint8_t{255u});
    for (uint32_t y = 0u; y < 5u; ++y) {
        for (uint32_t x = 0u; x < 5u; ++x) {
            const size_t idx = (static_cast<size_t>(y) * 5u + static_cast<size_t>(x)) * 4u;
            if (x == 2u) {
                // Dark comic ink vertical line
                edge[idx + 0u] = 10u;
                edge[idx + 1u] = 10u;
                edge[idx + 2u] = 10u;
            } else {
                // Bright cel fill
                edge[idx + 0u] = 230u;
                edge[idx + 1u] = 210u;
                edge[idx + 2u] = 60u;
            }
            edge[idx + 3u] = 255u;
        }
    }
    std::vector<uint8_t> edge_out;
    SharpRcasFilterStats st_edge{};
    VJ_CHECK(filt.apply_rgba8(5u, 5u, edge, edge_out, &st_edge));
    VJ_CHECK(st_edge.ink_pixels_protected == 5ull);
    // Output must never exceed local [10, 230] on red channel (zero-halo guarantee!)
    bool within_bounds = true;
    for (size_t i = 0u; i < 25u; ++i) {
        if (edge_out[i * 4u + 0u] < 10u || edge_out[i * 4u + 0u] > 230u) {
            within_bounds = false;
        }
    }
    VJ_CHECK(within_bounds);
    VJ_CHECK(edge_out[(2u * 5u + 2u) * 4u + 0u] == 10u); // Ink line stays crisp black

    // 4. Disabled filter passes through identically & invalid input rejected
    normal_cfg.enabled = false;
    filt.set_config(normal_cfg);
    VJ_CHECK(filt.pack_gpu_ubo(640u, 480u).rcas_lobe_weight == 0.0f);
    std::vector<uint8_t> pass_out;
    VJ_CHECK(filt.apply_rgba8(5u, 5u, edge, pass_out));
    VJ_CHECK(pass_out == edge);
    VJ_CHECK(!filt.apply_rgba8(0u, 5u, edge, pass_out));
    VJ_CHECK(!filt.apply_rgba8(5u, 5u, {}, pass_out));

    std::cout << "VjUpscaleSharpnessFilter tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
