#pragma once

// ============================================================================
// Viewtiful Joe WinPort — GX Render Coordinator
// Coordinates VjGfxPostprocessPipeline, VjHdAssetsBridge,
// vj::decompiled::CameraDirectorModel, and vj::decompiled::ComicParticlePool
// into a unified pre-present render preparation pipeline.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "decompiled/vj_decomp_camera_director.hpp"
#include "decompiled/vj_decomp_effect_particles.hpp"
#include "vj_gfx_postprocess_pipeline.hpp"
#include "vj_gx_types.hpp"
#include "vj_hd_assets_bridge.hpp"

namespace vj::gfx {

struct GxRenderCoordinatorConfig {
    GfxPostprocessConfig                 postprocess{};
    HdAssetsBridgeConfig                 hd_assets{};
    vj::decompiled::CameraDirectorConfig camera{};
    vj::decompiled::ArenaCameraBounds    arena_bounds{};
    size_t                               particle_capacity = vj::decompiled::kDefaultComicParticleCapacity;
    uint32_t                             viewport_width    = 1280u;
    uint32_t                             viewport_height   = 720u;
    uint32_t                             internal_scale    = 2u; // Clamped to [1, 6]
    vj::decompiled::CameraAspectPreset   aspect_preset     = vj::decompiled::CameraAspectPreset::Widescreen16x9;
};

struct GxPrePresentRequest {
    GfxFramePlanRequest              postprocess_req{};
    vj::decompiled::CameraFrameInput camera_input{};
    float                            dt_sec = 1.0f / 60.0f;
};

struct GxPrePresentPacket {
    uint64_t                                           frame_index       = 0ull;
    uint32_t                                           viewport_width    = 1280u;
    uint32_t                                           viewport_height   = 720u;
    uint32_t                                           internal_scale    = 2u;
    vj::decompiled::CameraAspectPreset                 aspect_preset     = vj::decompiled::CameraAspectPreset::Widescreen16x9;
    float                                              aspect_ratio      = 16.0f / 9.0f;
    GfxFramePlanResult                                 postprocess_plan{};
    vj::decompiled::CameraFrameOutput                  camera_output{};
    std::vector<vj::decompiled::ProjectedParticleNdc>  particle_quads{};
    size_t                                             active_particles  = 0u;
};

struct GxRenderCoordinatorStats {
    uint64_t                frames_prepared      = 0ull;
    uint64_t                texture_lookups      = 0ull;
    uint64_t                texture_hd_hits      = 0ull;
    uint64_t                texture_fallbacks    = 0ull;
    uint32_t                current_scale        = 2u;
    uint32_t                viewport_width       = 1280u;
    uint32_t                viewport_height      = 720u;
    GfxPostprocessTelemetry postprocess{};
    HdAssetsBridgeStats     hd_assets{};
    size_t                  active_particles     = 0u;
    uint32_t                total_particles_spawned = 0u;
};

class VjGxRenderCoordinator {
public:
    explicit VjGxRenderCoordinator(
        const GxRenderCoordinatorConfig& cfg = GxRenderCoordinatorConfig{},
        PacingClock clock = {}
    );
    ~VjGxRenderCoordinator() = default;

    VjGxRenderCoordinator(const VjGxRenderCoordinator&) = delete;
    VjGxRenderCoordinator& operator=(const VjGxRenderCoordinator&) = delete;

    // Resets all coordinated render subsystems and coordinator counters.
    void reset();

    // Synchronizes viewport dimensions and aspect preset across post-process and camera director.
    void set_display_mode(
        uint32_t width,
        uint32_t height,
        vj::decompiled::CameraAspectPreset aspect_preset
    ) noexcept;

    // Clamps and applies internal resolution scale (1x..6x) for Sobel cel-outline compensation.
    void set_internal_scale(uint32_t scale) noexcept;

    // Spawns comic VFX particles into the owned ComicParticlePool.
    [[nodiscard]] uint32_t spawn_particle(const vj::decompiled::ComicParticleSpawnDesc& desc) noexcept;
    [[nodiscard]] uint32_t spawn_henshin_burst(
        float virtual_x,
        float virtual_y,
        uint32_t ring_count = 6u
    ) noexcept;

    // Triggers a hit-stop camera shake impulse on the CameraDirectorModel.
    void trigger_hit_stop_shake(float amplitude, uint32_t hit_stop_frames) noexcept;

    // Resolves a GameCube texture via VjHdAssetsBridge with clean fallback tracking.
    [[nodiscard]] HdTextureLookupResult resolve_texture_or_fallback(
        uint32_t width,
        uint32_t height,
        uint8_t gx_format,
        std::span<const uint8_t> tex_bytes,
        std::span<const uint8_t> tlut_bytes = {}
    );

    // Executes one pre-present render preparation frame:
    // steps camera director -> steps & projects comic particles -> plans post-process & VFX overlay.
    [[nodiscard]] GxPrePresentPacket prepare_pre_present_frame(const GxPrePresentRequest& req);

    // Validates generated cel-outline HLSL for reserved keyword hygiene.
    [[nodiscard]] bool verify_cel_shader_hygiene(std::string& out_offending_token) const;

    [[nodiscard]] GxRenderCoordinatorStats stats() const;
    [[nodiscard]] uint32_t internal_scale() const noexcept { return internal_scale_; }
    [[nodiscard]] vj::decompiled::CameraAspectPreset aspect_preset() const noexcept {
        return aspect_preset_;
    }

    // Owned subsystem accessors.
    [[nodiscard]] VjGfxPostprocessPipeline& postprocess() noexcept { return *postprocess_; }
    [[nodiscard]] const VjGfxPostprocessPipeline& postprocess() const noexcept { return *postprocess_; }

    [[nodiscard]] VjHdAssetsBridge& hd_assets() noexcept { return *hd_assets_; }
    [[nodiscard]] const VjHdAssetsBridge& hd_assets() const noexcept { return *hd_assets_; }

    [[nodiscard]] vj::decompiled::CameraDirectorModel& camera_director() noexcept {
        return camera_director_;
    }
    [[nodiscard]] const vj::decompiled::CameraDirectorModel& camera_director() const noexcept {
        return camera_director_;
    }

    [[nodiscard]] vj::decompiled::ComicParticlePool& particle_pool() noexcept {
        return particle_pool_;
    }
    [[nodiscard]] const vj::decompiled::ComicParticlePool& particle_pool() const noexcept {
        return particle_pool_;
    }

private:
    static uint32_t clamp_internal_scale(uint32_t scale) noexcept;
    static VfxAspectMode to_vfx_aspect_mode(vj::decompiled::CameraAspectPreset preset) noexcept;

    std::unique_ptr<VjGfxPostprocessPipeline> postprocess_;
    std::unique_ptr<VjHdAssetsBridge>         hd_assets_;
    vj::decompiled::CameraDirectorModel       camera_director_;
    vj::decompiled::ComicParticlePool         particle_pool_;

    uint32_t                           viewport_width_    = 1280u;
    uint32_t                           viewport_height_   = 720u;
    uint32_t                           internal_scale_    = 2u;
    vj::decompiled::CameraAspectPreset aspect_preset_     = vj::decompiled::CameraAspectPreset::Widescreen16x9;

    uint64_t frames_prepared_   = 0ull;
    uint64_t texture_lookups_   = 0ull;
    uint64_t texture_hd_hits_   = 0ull;
    uint64_t texture_fallbacks_ = 0ull;
};

} // namespace vj::gfx
