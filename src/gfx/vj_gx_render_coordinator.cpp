#include "vj_gx_render_coordinator.hpp"

#include <algorithm>
#include <utility>

namespace vj::gfx {

uint32_t VjGxRenderCoordinator::clamp_internal_scale(uint32_t scale) noexcept {
    if (scale < 1u) {
        return 1u;
    }
    if (scale > 6u) {
        return 6u;
    }
    return scale;
}

VfxAspectMode VjGxRenderCoordinator::to_vfx_aspect_mode(
    vj::decompiled::CameraAspectPreset preset
) noexcept {
    return static_cast<VfxAspectMode>(static_cast<uint8_t>(preset));
}

VjGxRenderCoordinator::VjGxRenderCoordinator(
    const GxRenderCoordinatorConfig& cfg,
    PacingClock clock
)
    : postprocess_(std::make_unique<VjGfxPostprocessPipeline>(cfg.postprocess, std::move(clock))),
      hd_assets_(std::make_unique<VjHdAssetsBridge>(cfg.hd_assets)),
      camera_director_(cfg.camera, cfg.arena_bounds),
      particle_pool_(cfg.particle_capacity),
      viewport_width_(cfg.viewport_width > 0u ? cfg.viewport_width : 640u),
      viewport_height_(cfg.viewport_height > 0u ? cfg.viewport_height : 480u),
      internal_scale_(clamp_internal_scale(cfg.internal_scale)),
      aspect_preset_(cfg.aspect_preset) {
    set_display_mode(viewport_width_, viewport_height_, aspect_preset_);
    set_internal_scale(internal_scale_);
}

void VjGxRenderCoordinator::reset() {
    postprocess_->reset();
    hd_assets_->reset();
    camera_director_.reset();
    particle_pool_.clear();
    frames_prepared_   = 0ull;
    texture_lookups_   = 0ull;
    texture_hd_hits_   = 0ull;
    texture_fallbacks_ = 0ull;
    set_display_mode(viewport_width_, viewport_height_, aspect_preset_);
    set_internal_scale(internal_scale_);
}

void VjGxRenderCoordinator::set_display_mode(
    uint32_t width,
    uint32_t height,
    vj::decompiled::CameraAspectPreset aspect_preset
) noexcept {
    viewport_width_  = (width > 0u) ? width : 640u;
    viewport_height_ = (height > 0u) ? height : 480u;
    aspect_preset_   = aspect_preset;

    camera_director_.set_aspect_preset(aspect_preset_);
    postprocess_->set_viewport(viewport_width_, viewport_height_, to_vfx_aspect_mode(aspect_preset_));
}

void VjGxRenderCoordinator::set_internal_scale(uint32_t scale) noexcept {
    internal_scale_ = clamp_internal_scale(scale);
    postprocess_->set_internal_scale(internal_scale_);
}

uint32_t VjGxRenderCoordinator::spawn_particle(
    const vj::decompiled::ComicParticleSpawnDesc& desc
) noexcept {
    return particle_pool_.spawn(desc);
}

uint32_t VjGxRenderCoordinator::spawn_henshin_burst(
    float virtual_x,
    float virtual_y,
    uint32_t ring_count
) noexcept {
    return particle_pool_.spawn_henshin_burst(virtual_x, virtual_y, ring_count);
}

void VjGxRenderCoordinator::trigger_hit_stop_shake(
    float amplitude,
    uint32_t hit_stop_frames
) noexcept {
    camera_director_.trigger_hit_stop_shake(amplitude, hit_stop_frames);
}

HdTextureLookupResult VjGxRenderCoordinator::resolve_texture_or_fallback(
    uint32_t width,
    uint32_t height,
    uint8_t gx_format,
    std::span<const uint8_t> tex_bytes,
    std::span<const uint8_t> tlut_bytes
) {
    ++texture_lookups_;
    const HdTextureLookupResult result = hd_assets_->resolve_gc_texture(
        width,
        height,
        gx_format,
        tex_bytes,
        tlut_bytes
    );
    if (!result.fallback_to_original && result.surface != nullptr) {
        ++texture_hd_hits_;
    } else {
        ++texture_fallbacks_;
    }
    return result;
}

GxPrePresentPacket VjGxRenderCoordinator::prepare_pre_present_frame(
    const GxPrePresentRequest& req
) {
    GxPrePresentPacket packet{};
    packet.frame_index     = frames_prepared_;
    packet.viewport_width  = viewport_width_;
    packet.viewport_height = viewport_height_;
    packet.internal_scale  = internal_scale_;
    packet.aspect_preset   = aspect_preset_;

    // 1. Step camera director for current aspect & zoom bounds.
    packet.camera_output = camera_director_.step_frame(req.camera_input);
    const float aspect = (packet.camera_output.aspect_ratio > 0.0f)
        ? packet.camera_output.aspect_ratio
        : vj::decompiled::camera_aspect_ratio_value(aspect_preset_);
    packet.aspect_ratio = aspect;

    // 2. Advance comic particle pool and project active quads into aspect-aware NDC.
    if (req.dt_sec > 0.0f) {
        particle_pool_.step(req.dt_sec);
    }
    const float hd_scale = static_cast<float>(internal_scale_);
    particle_pool_.build_projected_quads(aspect, packet.particle_quads, hd_scale);
    packet.active_particles = particle_pool_.active_count();

    // 3. Plan TEV cache, Sobel cel-outline kernel, and VFX film-reel overlay.
    packet.postprocess_plan = postprocess_->plan_frame(req.postprocess_req);

    ++frames_prepared_;
    return packet;
}

bool VjGxRenderCoordinator::verify_cel_shader_hygiene(std::string& out_offending_token) const {
    const std::string hlsl = postprocess_->generate_cel_outline_hlsl();
    return VjGfxPostprocessPipeline::validate_hlsl_hygiene(hlsl, out_offending_token);
}

GxRenderCoordinatorStats VjGxRenderCoordinator::stats() const {
    GxRenderCoordinatorStats s{};
    s.frames_prepared         = frames_prepared_;
    s.texture_lookups         = texture_lookups_;
    s.texture_hd_hits         = texture_hd_hits_;
    s.texture_fallbacks       = texture_fallbacks_;
    s.current_scale           = internal_scale_;
    s.viewport_width          = viewport_width_;
    s.viewport_height         = viewport_height_;
    s.postprocess             = postprocess_->telemetry();
    s.hd_assets               = hd_assets_->stats();
    s.active_particles        = particle_pool_.active_count();
    s.total_particles_spawned = particle_pool_.total_spawned();
    return s;
}

} // namespace vj::gfx
