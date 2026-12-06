#include "vj_gfx_postprocess_pipeline.hpp"

#include <algorithm>
#include <utility>

namespace vj::gfx {

uint32_t VjGfxPostprocessPipeline::clamp_scale(uint32_t scale) noexcept {
    return std::clamp(scale, kMinCelInternalScale, kMaxCelInternalScale);
}

VjGfxPostprocessPipeline::VjGfxPostprocessPipeline(
    const GfxPostprocessConfig& cfg,
    PacingClock clock
)
    : tev_cache_(cfg.tev_cache_capacity == 0u ? 256u : cfg.tev_cache_capacity),
      pacer_(cfg.pacing, std::move(clock)),
      cel_cfg_(cfg.cel_outline),
      viewport_(cfg.viewport),
      enable_cel_outline_(cfg.enable_cel_outline),
      enable_vfx_overlay_(cfg.enable_vfx_overlay) {
    cel_cfg_.internal_scale = clamp_scale(cel_cfg_.internal_scale);
}

void VjGfxPostprocessPipeline::reset() {
    tev_cache_.clear();
    pacer_.reset();
    frames_planned_ = 0ull;
    vfx_active_frames_ = 0ull;
}

void VjGfxPostprocessPipeline::set_viewport(uint32_t width, uint32_t height, VfxAspectMode mode) noexcept {
    viewport_.width = (width == 0u) ? 640u : width;
    viewport_.height = (height == 0u) ? 480u : height;
    viewport_.mode = mode;
}

void VjGfxPostprocessPipeline::set_internal_scale(uint32_t scale) noexcept {
    cel_cfg_.internal_scale = clamp_scale(scale);
}

void VjGfxPostprocessPipeline::configure_cel_outline(const CelOutlineConfig& cfg) noexcept {
    cel_cfg_ = cfg;
    cel_cfg_.internal_scale = clamp_scale(cel_cfg_.internal_scale);
}

void VjGfxPostprocessPipeline::configure_pacing(const PacingConfig& cfg) {
    pacer_.configure(cfg);
}

GfxFramePlanResult VjGfxPostprocessPipeline::plan_frame(const GfxFramePlanRequest& req) {
    GfxFramePlanResult out{};
    out.cel_outline_enabled = enable_cel_outline_;
    out.vfx_overlay_enabled = enable_vfx_overlay_;

    const uint64_t hits_before = tev_cache_.stats().hits;
    const GeneratedHlslShader& shader = tev_cache_.get_or_generate(req.tev_key);
    const uint64_t hits_after = tev_cache_.stats().hits;

    out.tev_key_hash = shader.key_hash;
    out.tev_cache_hit = (hits_after > hits_before);
    out.tev_shader = &shader;

    out.cel_kernel = CelOutlinePass::compute_kernel_params(cel_cfg_);

    if (enable_vfx_overlay_) {
        VfxOverlayInput vfx_in{};
        vfx_in.vfx_bitmask = req.vfx_bitmask;
        vfx_in.viewport = viewport_;
        vfx_in.slow_intensity = req.slow_intensity;
        vfx_in.mach_intensity = req.mach_intensity;
        vfx_in.zoom_intensity = req.zoom_intensity;
        vfx_in.zoom_focus_x = req.zoom_focus_x;
        vfx_in.zoom_focus_y = req.zoom_focus_y;
        vfx_in.frame_counter = req.frame_counter;
        out.vfx_plan = VjVfxFilmOverlayComposer::compose(vfx_in);
    }

    if (req.pace_frame) {
        out.pace_outcome = pacer_.pace_next_frame();
        out.paced = true;
    }

    ++frames_planned_;
    if (enable_vfx_overlay_ && req.vfx_bitmask != kVfxBitNone) {
        ++vfx_active_frames_;
    }

    return out;
}

FramePaceOutcome VjGfxPostprocessPipeline::pace_frame() {
    return pacer_.pace_next_frame();
}

void VjGfxPostprocessPipeline::record_external_frame_time_ns(int64_t frame_ns, bool missed_deadline) {
    pacer_.record_frame_time_ns(frame_ns, missed_deadline);
}

CelOutlineEvalResult VjGfxPostprocessPipeline::evaluate_cel_buffer(const CelGBuffer& gbuf) const {
    return CelOutlinePass::evaluate_buffer(cel_cfg_, gbuf);
}

std::string VjGfxPostprocessPipeline::generate_cel_outline_hlsl() const {
    return CelOutlinePass::generate_hlsl_ps50(cel_cfg_);
}

bool VjGfxPostprocessPipeline::validate_hlsl_hygiene(
    std::string_view hlsl_src,
    std::string& out_offending_token
) {
    return !GxTevShaderGenerator::find_forbidden_hlsl_identifier(hlsl_src, out_offending_token);
}

GfxPostprocessTelemetry VjGfxPostprocessPipeline::telemetry() const {
    GfxPostprocessTelemetry t{};
    t.tev_cache = tev_cache_.stats();
    t.frame_histogram = pacer_.compute_histogram();
    t.current_cel_kernel = CelOutlinePass::compute_kernel_params(cel_cfg_);
    t.current_viewport = viewport_;
    t.frames_planned = frames_planned_;
    t.vfx_active_frames = vfx_active_frames_;
    t.target_hz = pacer_.target_hz();
    return t;
}

} // namespace vj::gfx
