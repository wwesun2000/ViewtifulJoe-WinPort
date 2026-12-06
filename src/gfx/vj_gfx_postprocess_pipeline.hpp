#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified GFX Post-Process & Frame-Pacing Pipeline
// Coordinates Dynamic TEV-HLSL Cache Keys, Slow/Mach/Zoom Film-Reel Quad Layout
// across 4:3 / 16:9 / 21:9, 1x..6x Scale-Compensated Sobel Cel-Outline Params,
// and Swapchain Pacer Telemetry.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "vj_cel_outline_pass.hpp"
#include "vj_gx_tev_hlsl_gen.hpp"
#include "vj_swapchain_pacing.hpp"
#include "vj_vfx_film_overlay.hpp"

namespace vj::gfx {

struct GfxPostprocessConfig {
    size_t           tev_cache_capacity = 256u;
    CelOutlineConfig cel_outline{};
    PacingConfig     pacing{};
    VfxViewport      viewport{};
    bool             enable_cel_outline = true;
    bool             enable_vfx_overlay = true;
};

struct GfxFramePlanRequest {
    TevPipelineKey tev_key{};
    uint32_t       vfx_bitmask    = kVfxBitNone;
    float          slow_intensity = 1.0f;
    float          mach_intensity = 1.0f;
    float          zoom_intensity = 1.0f;
    float          zoom_focus_x   = 0.5f;
    float          zoom_focus_y   = 0.5f;
    uint32_t       frame_counter  = 0u;
    bool           pace_frame     = false;
};

struct GfxFramePlanResult {
    uint64_t                   tev_key_hash        = 0ull;
    bool                       tev_cache_hit       = false;
    const GeneratedHlslShader* tev_shader          = nullptr;
    CelOutlineKernelParams     cel_kernel{};
    VfxOverlayPlan             vfx_plan{};
    bool                       cel_outline_enabled = true;
    bool                       vfx_overlay_enabled = true;
    bool                       paced               = false;
    FramePaceOutcome           pace_outcome{};
};

struct GfxPostprocessTelemetry {
    TevCacheStats          tev_cache{};
    FrameTimeHistogram     frame_histogram{};
    CelOutlineKernelParams current_cel_kernel{};
    VfxViewport            current_viewport{};
    uint64_t               frames_planned    = 0ull;
    uint64_t               vfx_active_frames = 0ull;
    double                 target_hz         = 60.0 / 1.001;
};

class VjGfxPostprocessPipeline {
public:
    explicit VjGfxPostprocessPipeline(
        const GfxPostprocessConfig& cfg = GfxPostprocessConfig{},
        PacingClock clock = {}
    );
    ~VjGfxPostprocessPipeline() = default;

    VjGfxPostprocessPipeline(const VjGfxPostprocessPipeline&) = delete;
    VjGfxPostprocessPipeline& operator=(const VjGfxPostprocessPipeline&) = delete;

    // Resets TEV cache, swapchain pacer, and pipeline telemetry counters.
    void reset();

    // Updates active display viewport and aspect mode (4:3, 16:9, 21:9, Custom).
    void set_viewport(uint32_t width, uint32_t height, VfxAspectMode mode) noexcept;

    // Updates Sobel cel-outline internal resolution scale (clamped to [1, 6]).
    void set_internal_scale(uint32_t scale) noexcept;

    void configure_cel_outline(const CelOutlineConfig& cfg) noexcept;
    void configure_pacing(const PacingConfig& cfg);
    void set_cel_outline_enabled(bool enabled) noexcept { enable_cel_outline_ = enabled; }
    void set_vfx_overlay_enabled(bool enabled) noexcept { enable_vfx_overlay_ = enabled; }

    // Plans one rendered frame: resolves TEV shader cache entry, computes scale-compensated
    // Sobel kernel parameters, composes VFX film-reel quads, and optionally paces the frame.
    [[nodiscard]] GfxFramePlanResult plan_frame(const GfxFramePlanRequest& req);

    // Executes one swapchain pacing step directly.
    FramePaceOutcome pace_frame();

    // Records an external/offline frame duration into the swapchain pacer profiler.
    void record_external_frame_time_ns(int64_t frame_ns, bool missed_deadline = false);

    // Evaluates CPU reference Sobel cel-outline buffer with current scale-compensated config.
    [[nodiscard]] CelOutlineEvalResult evaluate_cel_buffer(const CelGBuffer& gbuf) const;

    // Generates keyword-safe HLSL PS_5_0 shader for the current cel-outline config.
    [[nodiscard]] std::string generate_cel_outline_hlsl() const;

    // Validates that an HLSL source string contains no forbidden reserved keyword identifiers.
    [[nodiscard]] static bool validate_hlsl_hygiene(
        std::string_view hlsl_src,
        std::string& out_offending_token
    );

    [[nodiscard]] GfxPostprocessTelemetry telemetry() const;

    [[nodiscard]] const CelOutlineConfig& cel_config() const noexcept { return cel_cfg_; }
    [[nodiscard]] const VfxViewport& viewport() const noexcept { return viewport_; }
    [[nodiscard]] bool is_cel_outline_enabled() const noexcept { return enable_cel_outline_; }
    [[nodiscard]] bool is_vfx_overlay_enabled() const noexcept { return enable_vfx_overlay_; }

    [[nodiscard]] const GxTevShaderCache& tev_cache() const noexcept { return tev_cache_; }
    [[nodiscard]] GxTevShaderCache& tev_cache() noexcept { return tev_cache_; }

    [[nodiscard]] const VjSwapchainPacer& pacer() const noexcept { return pacer_; }
    [[nodiscard]] VjSwapchainPacer& pacer() noexcept { return pacer_; }

private:
    static uint32_t clamp_scale(uint32_t scale) noexcept;

    GxTevShaderCache tev_cache_;
    VjSwapchainPacer pacer_;
    CelOutlineConfig cel_cfg_{};
    VfxViewport      viewport_{};

    bool     enable_cel_outline_ = true;
    bool     enable_vfx_overlay_ = true;
    uint64_t frames_planned_     = 0ull;
    uint64_t vfx_active_frames_  = 0ull;
};

} // namespace vj::gfx
