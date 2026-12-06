#include "vj_cel_outline_pass.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

// Builds a synthetic vertical silhouette G-buffer at the given scale factor (1x, 2x, 4x, 6x).
// Left half = background (depth 0.9, normal +Z); Right half = character foreground (depth 0.2, normal +X).
vj::gfx::CelGBuffer make_silhouette_gbuffer(uint32_t base_w, uint32_t base_h, uint32_t scale) {
    vj::gfx::CelGBuffer gb{};
    gb.width  = base_w * scale;
    gb.height = base_h * scale;
    const size_t total = static_cast<size_t>(gb.width) * static_cast<size_t>(gb.height);
    gb.depth.resize(total, 0.9f);
    gb.normals.resize(total, { 0.0f, 0.0f, 1.0f });
    gb.color.resize(total, { 0.9f, 0.2f, 0.2f, 1.0f });

    const uint32_t split_x = gb.width / 2u;
    for (uint32_t y = 0u; y < gb.height; ++y) {
        for (uint32_t x = split_x; x < gb.width; ++x) {
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(gb.width) + static_cast<size_t>(x);
            gb.depth[idx]   = 0.2f;
            gb.normals[idx] = { 1.0f, 0.0f, 0.0f };
            gb.color[idx]   = { 0.95f, 0.85f, 0.2f, 1.0f };
        }
    }
    return gb;
}

void test_thickness_invariance_1x_2x_4x_6x() {
    using namespace vj::gfx;

    const std::array<uint32_t, 4u> scales = { 1u, 2u, 4u, 6u }; // 480p, 960p, 1920p, 2880p
    float ref_step_u   = 0.0f;
    float ref_step_v   = 0.0f;
    float ref_norm_y   = 0.0f;
    float ref_coverage = 0.0f;

    for (size_t i = 0u; i < scales.size(); ++i) {
        const uint32_t sc = scales[i];
        CelOutlineConfig cfg{};
        cfg.base_width        = 640u;
        cfg.base_height       = 480u;
        cfg.internal_scale    = sc;
        cfg.base_thickness_px = 2.0f;

        const auto kp = CelOutlinePass::compute_kernel_params(cfg);
        VJ_CHECK(kp.clamped_scale == sc);
        VJ_CHECK(kp.target_width == 640u * sc);
        VJ_CHECK(kp.target_height == 480u * sc);
        VJ_CHECK(std::abs(kp.scaled_thickness_px - (2.0f * static_cast<float>(sc))) < 1e-5f);

        if (i == 0u) {
            ref_step_u = kp.sobel_step_u;
            ref_step_v = kp.sobel_step_v;
            ref_norm_y = kp.normalized_thickness_y;
        } else {
            // Normalized UV step and fractional screen thickness MUST remain invariant across 1x..6x!
            VJ_CHECK(std::abs(kp.sobel_step_u - ref_step_u) < 1e-6f);
            VJ_CHECK(std::abs(kp.sobel_step_v - ref_step_v) < 1e-6f);
            VJ_CHECK(std::abs(kp.normalized_thickness_y - ref_norm_y) < 1e-6f);
        }

        // Evaluate actual Sobel silhouette ink width on scaled synthetic G-buffer (base 64x48 -> up to 384x288)
        CelOutlineConfig eval_cfg = cfg;
        eval_cfg.base_width       = 64u;
        eval_cfg.base_height      = 48u;
        const auto gb             = make_silhouette_gbuffer(64u, 48u, sc);
        const auto res            = CelOutlinePass::evaluate_buffer(eval_cfg, gb);
        VJ_CHECK(res.ink_pixel_count > 0u);

        // Measure ink band width on middle scanline
        const uint32_t mid_y = gb.height / 2u;
        uint32_t band_px = 0u;
        for (uint32_t x = 0u; x < gb.width; ++x) {
            if (res.edge_mask[static_cast<size_t>(mid_y) * gb.width + x] >= 0.5f) {
                ++band_px;
            }
        }
        // Band width in pixels must grow proportionally with scale (never shrinking to a 1px hairline!)
        VJ_CHECK(band_px == 2u * sc);

        if (i == 0u) {
            ref_coverage = res.ink_coverage_ratio;
        } else {
            VJ_CHECK(std::abs(res.ink_coverage_ratio - ref_coverage) < 1e-4f);
        }
    }
}

void test_hlsl_generation_and_scale_clamping() {
    using namespace vj::gfx;

    // Clamping out-of-range scales (0 -> 1, 12 -> 6)
    CelOutlineConfig lo{}; lo.internal_scale = 0u;
    CelOutlineConfig hi{}; hi.internal_scale = 12u;
    VJ_CHECK(CelOutlinePass::compute_kernel_params(lo).clamped_scale == 1u);
    VJ_CHECK(CelOutlinePass::compute_kernel_params(hi).clamped_scale == 6u);

    CelOutlineConfig cfg{};
    cfg.internal_scale = 4u; // 1920p (4x)
    const std::string hlsl = CelOutlinePass::generate_hlsl_ps50(cfg);
    VJ_CHECK(hlsl.find("ps_cel_outline") != std::string::npos);
    VJ_CHECK(hlsl.find("vj_depth_tex") != std::string::npos);
    VJ_CHECK(hlsl.find("vj_normal_tex") != std::string::npos);
    VJ_CHECK(hlsl.find("InternalScale=4x (2560x1920)") != std::string::npos);

    // Ensure balanced braces
    int depth = 0;
    for (char c : hlsl) {
        if (c == '{') { ++depth; }
        if (c == '}') { --depth; }
    }
    VJ_CHECK(depth == 0);
}

} // namespace

int main() {
    test_thickness_invariance_1x_2x_4x_6x();
    test_hlsl_generation_and_scale_clamping();

    std::cout << "test_cel_outline_pass: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
