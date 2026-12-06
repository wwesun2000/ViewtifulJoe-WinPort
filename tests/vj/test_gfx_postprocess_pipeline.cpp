// ============================================================================
// Viewtiful Joe WinPort — Parity & Scaling Invariant Tests for
// VjGfxPostprocessPipeline
// ============================================================================

#include "gfx/vj_gfx_postprocess_pipeline.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::gfx::CelOutlineKernelParams;
using vj::gfx::CloverCelMode;
using vj::gfx::GfxFramePlanRequest;
using vj::gfx::GfxFramePlanResult;
using vj::gfx::GfxPostprocessConfig;
using vj::gfx::GfxPostprocessTelemetry;
using vj::gfx::PacingClock;
using vj::gfx::PacingTarget;
using vj::gfx::TevColorArg;
using vj::gfx::TevPipelineKey;
using vj::gfx::VfxAspectMode;
using vj::gfx::VjGfxPostprocessPipeline;
using vj::gfx::kVfxBitMachSpeed;
using vj::gfx::kVfxBitNone;
using vj::gfx::kVfxBitSlow;
using vj::gfx::kVfxBitZoom;

void test_tev_cache_key_hit_miss_and_hlsl_hygiene() {
    VjGfxPostprocessPipeline pipeline{};

    GfxFramePlanRequest req{};
    req.tev_key.num_stages = 1u;
    req.tev_key.cel_mode = CloverCelMode::ToonRamp3Band;
    req.tev_key.stages[0].color_a = TevColorArg::Zero;
    req.tev_key.stages[0].color_b = TevColorArg::TexC;
    req.tev_key.stages[0].color_c = TevColorArg::RasC;
    req.tev_key.stages[0].color_d = TevColorArg::Zero;
    req.tev_key.stages[0].tex_map_slot = 0u;

    // First plan: TEV cache miss
    const GfxFramePlanResult first = pipeline.plan_frame(req);
    VJ_CHECK(first.tev_shader != nullptr);
    VJ_CHECK(!first.tev_cache_hit);
    VJ_CHECK(first.tev_key_hash != 0ull);
    VJ_CHECK(!first.tev_shader->hlsl_source.empty());

    std::string bad_token;
    VJ_CHECK(VjGfxPostprocessPipeline::validate_hlsl_hygiene(first.tev_shader->hlsl_source, bad_token));
    VJ_CHECK(bad_token.empty());

    // Second plan with same key: TEV cache hit & identical hash
    const GfxFramePlanResult second = pipeline.plan_frame(req);
    VJ_CHECK(second.tev_cache_hit);
    VJ_CHECK(second.tev_key_hash == first.tev_key_hash);

    // Distinct key: cache miss & different hash
    GfxFramePlanRequest req2 = req;
    req2.tev_key.cel_mode = CloverCelMode::BackfaceInkOutline;
    const GfxFramePlanResult third = pipeline.plan_frame(req2);
    VJ_CHECK(!third.tev_cache_hit);
    VJ_CHECK(third.tev_key_hash != first.tev_key_hash);
}

void test_vfx_film_reel_quads_across_aspect_ratios() {
    VjGfxPostprocessPipeline pipeline{};

    struct AspectCase {
        uint32_t      w;
        uint32_t      h;
        VfxAspectMode mode;
    };
    const AspectCase cases[] = {
        {640u, 480u, VfxAspectMode::Ratio4x3},
        {1280u, 720u, VfxAspectMode::Ratio16x9},
        {2560u, 1080u, VfxAspectMode::Ratio21x9},
    };

    const uint32_t masks[] = {
        kVfxBitSlow,
        kVfxBitMachSpeed,
        kVfxBitZoom,
        kVfxBitSlow | kVfxBitZoom,
    };

    for (const AspectCase& ac : cases) {
        pipeline.set_viewport(ac.w, ac.h, ac.mode);
        for (uint32_t mask : masks) {
            GfxFramePlanRequest req{};
            req.vfx_bitmask = mask;
            req.frame_counter = 12u;
            const GfxFramePlanResult res = pipeline.plan_frame(req);

            VJ_CHECK(res.vfx_plan.active_vfx_bits == mask);
            VJ_CHECK(!res.vfx_plan.quads.empty());
            VJ_CHECK(res.vfx_plan.covers_full_ndc_width);
            VJ_CHECK(res.vfx_plan.min_covered_ndc_x <= -0.99f);
            VJ_CHECK(res.vfx_plan.max_covered_ndc_x >= 0.99f);
        }
    }
}

void test_cel_outline_1x_to_6x_scaling_invariant() {
    GfxPostprocessConfig cfg{};
    cfg.cel_outline.base_width = 640u;
    cfg.cel_outline.base_height = 480u;
    cfg.cel_outline.base_thickness_px = 1.5f;
    cfg.cel_outline.internal_scale = 1u;
    VjGfxPostprocessPipeline pipeline(cfg);

    GfxFramePlanRequest req{};
    const CelOutlineKernelParams base_k = pipeline.plan_frame(req).cel_kernel;
    VJ_CHECK(base_k.clamped_scale == 1u);
    VJ_CHECK(base_k.target_width == 640u);
    VJ_CHECK(base_k.target_height == 480u);

    // Sweep 1x .. 6x and verify normalized outline thickness & UV step stay invariant
    for (uint32_t s = 1u; s <= 6u; ++s) {
        pipeline.set_internal_scale(s);
        const CelOutlineKernelParams k = pipeline.plan_frame(req).cel_kernel;
        VJ_CHECK(k.clamped_scale == s);
        VJ_CHECK(k.target_width == 640u * s);
        VJ_CHECK(k.target_height == 480u * s);
        VJ_CHECK(std::fabs(k.scaled_thickness_px - (1.5f * static_cast<float>(s))) < 1e-4f);
        VJ_CHECK(std::fabs(k.normalized_thickness_y - base_k.normalized_thickness_y) < 1e-5f);
        VJ_CHECK(std::fabs(k.sobel_step_u - base_k.sobel_step_u) < 1e-5f);
        VJ_CHECK(std::fabs(k.sobel_step_v - base_k.sobel_step_v) < 1e-5f);
    }

    // Clamp checks: 0 -> 1, 9 -> 6
    pipeline.set_internal_scale(0u);
    VJ_CHECK(pipeline.plan_frame(req).cel_kernel.clamped_scale == 1u);
    pipeline.set_internal_scale(9u);
    VJ_CHECK(pipeline.plan_frame(req).cel_kernel.clamped_scale == 6u);

    // Generated cel outline HLSL passes reserved-keyword hygiene
    const std::string cel_hlsl = pipeline.generate_cel_outline_hlsl();
    VJ_CHECK(!cel_hlsl.empty());
    std::string bad_tok;
    VJ_CHECK(VjGfxPostprocessPipeline::validate_hlsl_hygiene(cel_hlsl, bad_tok));
}

void test_pacer_telemetry_and_reset() {
    int64_t fake_clock_ns = 1000000000LL;
    PacingClock mock_clock{};
    mock_clock.now_ns = [&fake_clock_ns]() -> int64_t { return fake_clock_ns; };
    mock_clock.sleep_for_ns = [&fake_clock_ns](int64_t dur) {
        if (dur > 0) {
            fake_clock_ns += dur;
        }
    };

    GfxPostprocessConfig cfg{};
    cfg.pacing.target = PacingTarget::GcNtsc5994;
    cfg.pacing.spin_headroom_ns = 0;
    VjGfxPostprocessPipeline pipeline(cfg, mock_clock);

    for (uint32_t i = 0u; i < 10u; ++i) {
        fake_clock_ns += 8000000LL; // 8 ms simulated render work
        GfxFramePlanRequest req{};
        req.vfx_bitmask = (i % 2u == 0u) ? kVfxBitSlow : kVfxBitNone;
        req.frame_counter = i;
        req.pace_frame = true;
        const GfxFramePlanResult res = pipeline.plan_frame(req);
        VJ_CHECK(res.paced);
    }

    const GfxPostprocessTelemetry tel = pipeline.telemetry();
    VJ_CHECK(tel.frames_planned == 10ull);
    VJ_CHECK(tel.vfx_active_frames == 5ull);
    VJ_CHECK(tel.frame_histogram.sample_count == 10u);
    VJ_CHECK(tel.frame_histogram.effective_fps > 0.0);

    pipeline.reset();
    const GfxPostprocessTelemetry after = pipeline.telemetry();
    VJ_CHECK(after.frames_planned == 0ull);
    VJ_CHECK(after.vfx_active_frames == 0ull);
    VJ_CHECK(after.tev_cache.entries == 0u);
    VJ_CHECK(after.frame_histogram.sample_count == 0u);
}

} // namespace

int main() {
    test_tev_cache_key_hit_miss_and_hlsl_hygiene();
    test_vfx_film_reel_quads_across_aspect_ratios();
    test_cel_outline_1x_to_6x_scaling_invariant();
    test_pacer_telemetry_and_reset();

    if (g_failures != 0) {
        std::cerr << "test_gfx_postprocess_pipeline FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_gfx_postprocess_pipeline PASSED (all 4 test suites).\n";
    return EXIT_SUCCESS;
}
