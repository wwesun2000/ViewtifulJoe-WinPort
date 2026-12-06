#pragma once

#include "vj_gx_types.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj {

// Maximum index count accepted for tiled ortho film-grain / noise grids (up to 16x16 quads = 1536 indices).
inline constexpr uint32_t kVjV3MaxOrthoGridIndices = 1536u;
inline constexpr uint16_t kVjV3ViOrthoWidth = 640u;
inline constexpr uint16_t kVjV3ViOrthoHeight = 480u;

enum class VjV3RenderBackend : uint8_t {
    Vulkan13 = 0u,
    Direct3D11 = 1u
};

// Numeric values 0..6 match legacy vj_host_common.hpp::VfxOrthoBatchKind 1-to-1.
// Value 7 explicitly distinguishes fullscreen film-grain / vignette overlays for diagnostics
// while mapping cleanly to FullscreenFadeOrTint (2u) for legacy full-EFB routing.
enum class VjV3OrthoPassKind : uint8_t {
    HudSafeZone2D = 0u,
    SlowFilmMaskStrip = 1u,
    FullscreenFadeOrTint = 2u,
    MachAfterimageOrSpeedline = 3u,
    ZoomSpotlightMask = 4u,
    CelOutlinePostPass = 5u,
    DepthTestedWorldOverlay = 6u,
    FullscreenFilmGrainOrVignette = 7u
};

enum class VjV3VerdictReason : uint8_t {
    PerspectiveWorldBatch = 0u,
    InvalidGeometryOrBounds = 1u,
    UntexturedFullscreenFade = 2u,
    UntexturedSlowCinemaBar = 3u,
    TexturedSlowFilmStrip = 4u,
    NonBlendedArtCardGuarded = 5u,
    ScissorInsetHudGuarded = 6u,
    AlphaCutoutCardGuarded = 7u,
    UnsupportedCompressedFormatGuarded = 8u,
    PalettedArtCardGuarded = 9u,
    SubFullscreenHudGuarded = 10u,
    CelOutlineSubtractiveEfb = 11u,
    ZoomSpotlightRadialMask = 12u,
    MachAfterimageEfbCopy = 13u,
    FullscreenTiledFilmGrain = 14u,
    FullscreenRepeatingNoiseGrain = 15u,
    FullscreenIntensityVignette = 16u,
    FullscreenPalettedGrainOverlay = 17u,
    FullscreenTranslucentVignette = 18u,
    FallbackHudSafeZone = 19u,
    FullscreenCompressedFilmGrain = 20u
};

struct VjV3NdcBounds {
    float min_nx = 0.0f;
    float max_nx = 0.0f;
    float min_ny = 0.0f;
    float max_ny = 0.0f;
    float min_u = 0.0f;
    float max_u = 0.0f;
    float min_v = 0.0f;
    float max_v = 0.0f;
    float avg_vertex_alpha = 1.0f;
    bool valid = false;

    [[nodiscard]] constexpr float span_x() const noexcept { return max_nx - min_nx; }
    [[nodiscard]] constexpr float span_y() const noexcept { return max_ny - min_ny; }
    [[nodiscard]] constexpr float span_u() const noexcept { return max_u - min_u; }
    [[nodiscard]] constexpr float span_v() const noexcept { return max_v - min_v; }
};

struct VjV3ClassifierConfig {
    // Default Read-Only Shadow Mode per HOST_RUNTIME_SAFETY:
    // observe_frame() never mutates GXFrameData or guest state.
    bool shadow_observation_only = true;
    uint32_t max_tiled_grid_indices = kVjV3MaxOrthoGridIndices;
    float min_fullscreen_ndc_span = 1.75f;
    float min_fullscreen_edge_abs = 0.85f;
    float strict_clip_edge_abs = 0.95f;
    float max_strip_ndc_height = 0.55f;
    float min_strip_ndc_height = 0.02f;
    float strip_edge_anchor_abs = 0.90f;
    float translucent_alpha_ceiling = 0.92f;
    float min_scissor_fullscreen_ratio = 0.85f;
};

struct VjV3OrthoPassVerdict {
    VjV3OrthoPassKind kind = VjV3OrthoPassKind::HudSafeZone2D;
    VjV3VerdictReason reason = VjV3VerdictReason::FallbackHudSafeZone;
    bool fill_full_efb = false;
    bool prevents_43_pillar_seam = false;
    VjV3NdcBounds bounds{};

    // Maps to vj_host_common.hpp::VfxOrthoBatchKind underlying uint8_t value.
    [[nodiscard]] constexpr uint8_t to_legacy_vfx_kind_u8() const noexcept {
        if (kind == VjV3OrthoPassKind::FullscreenFilmGrainOrVignette) {
            return static_cast<uint8_t>(VjV3OrthoPassKind::FullscreenFadeOrTint);
        }
        return static_cast<uint8_t>(kind);
    }

    [[nodiscard]] constexpr bool is_fullscreen_vfx_effect() const noexcept {
        return kind != VjV3OrthoPassKind::HudSafeZone2D &&
               kind != VjV3OrthoPassKind::DepthTestedWorldOverlay;
    }
};

struct VjV3BatchTelemetryRecord {
    uint32_t batch_index = 0u;
    uint32_t index_count = 0u;
    uint32_t texture_format = 0u;
    uint16_t texture_width = 0u;
    uint16_t texture_height = 0u;
    bool blended = false;
    bool repeating_wrap = false;
    VjV3OrthoPassVerdict verdict{};
};

struct VjV3FrameAuditSnapshot {
    VjV3RenderBackend backend = VjV3RenderBackend::Vulkan13;
    uint64_t frame_index = 0u;
    uint32_t total_batches = 0u;
    uint32_t ortho_batches = 0u;
    uint32_t hud_safe_zone_count = 0u;
    uint32_t film_grain_vignette_count = 0u;
    uint32_t slow_strip_count = 0u;
    uint32_t fade_tint_count = 0u;
    uint32_t mach_afterimage_count = 0u;
    uint32_t zoom_spotlight_count = 0u;
    uint32_t cel_outline_count = 0u;
    uint32_t world_overlay_count = 0u;
    uint32_t pillar_seam_mitigated_count = 0u;
    std::vector<VjV3BatchTelemetryRecord> records;
};

struct VjV3VfxParityMismatch {
    uint32_t batch_index = 0u;
    VjV3OrthoPassKind vulkan_kind = VjV3OrthoPassKind::HudSafeZone2D;
    VjV3OrthoPassKind d3d11_kind = VjV3OrthoPassKind::HudSafeZone2D;
    VjV3VerdictReason vulkan_reason = VjV3VerdictReason::FallbackHudSafeZone;
    VjV3VerdictReason d3d11_reason = VjV3VerdictReason::FallbackHudSafeZone;
};

struct VjV3VfxParityReport {
    bool parity_passed = true;
    uint32_t compared_batches = 0u;
    uint32_t mismatched_batches = 0u;
    uint32_t vulkan_film_grain_count = 0u;
    uint32_t d3d11_film_grain_count = 0u;
    uint32_t vulkan_hud_safe_count = 0u;
    uint32_t d3d11_hud_safe_count = 0u;
    std::vector<VjV3VfxParityMismatch> mismatches;

    [[nodiscard]] std::string format_summary() const;
};

class VjV3FilmGrainClassifier {
public:
    explicit VjV3FilmGrainClassifier(const VjV3ClassifierConfig& config = VjV3ClassifierConfig{}) noexcept;

    [[nodiscard]] const VjV3ClassifierConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_observation_only; }

    // Pure stateless classification entry point suitable for direct 3-line delegation
    // from vj_host_common.hpp::classify_ortho_vfx_batch on both Vulkan 1.3 and D3D11.
    [[nodiscard]] static VjV3OrthoPassVerdict classify_batch(
        const GXDrawBatch& batch,
        const GXVertex* verts,
        size_t vert_count,
        const uint32_t* indices,
        size_t index_count,
        float src_x,
        float src_y,
        float src_w,
        float src_h,
        const VjV3ClassifierConfig& config = VjV3ClassifierConfig{}
    ) noexcept;

    // Computes NDC and UV bounds for an orthographic batch (up to 1536 indices),
    // handling 512x448 EFB ortho, 640x480 VI ortho, and identity-matrix fallbacks.
    [[nodiscard]] static VjV3NdcBounds compute_ortho_bounds(
        const GXDrawBatch& batch,
        const GXVertex* verts,
        size_t vert_count,
        const uint32_t* indices,
        size_t index_count,
        float src_x,
        float src_y,
        float src_w,
        float src_h,
        uint32_t max_indices = kVjV3MaxOrthoGridIndices
    ) noexcept;

    // Read-Only Shadow observation over a full frame packet (never mutates frame).
    [[nodiscard]] VjV3FrameAuditSnapshot observe_frame(
        const GXFrameData& frame,
        VjV3RenderBackend backend,
        uint64_t frame_index
    ) const;

    // Verifies 100 percent classification parity between Vulkan 1.3 and Direct3D 11 snapshots.
    [[nodiscard]] static VjV3VfxParityReport compare_backend_parity(
        const VjV3FrameAuditSnapshot& vulkan_snapshot,
        const VjV3FrameAuditSnapshot& d3d11_snapshot
    );

    [[nodiscard]] static const char* kind_name(VjV3OrthoPassKind kind) noexcept;
    [[nodiscard]] static const char* reason_name(VjV3VerdictReason reason) noexcept;

    [[nodiscard]] static constexpr bool is_intensity_or_alpha_format(uint32_t fmt) noexcept {
        return fmt == GX_TF_I4 || fmt == GX_TF_I8 || fmt == GX_TF_IA4 || fmt == GX_TF_IA8;
    }

    [[nodiscard]] static constexpr bool is_direct_postprocess_format(uint32_t fmt) noexcept {
        return is_intensity_or_alpha_format(fmt) ||
               fmt == GX_TF_RGB565 || fmt == GX_TF_RGB5A3 || fmt == GX_TF_RGBA8;
    }

    [[nodiscard]] static constexpr bool is_paletted_grain_candidate_format(uint32_t fmt) noexcept {
        return fmt == GX_TF_C4 || fmt == GX_TF_C8;
    }

    [[nodiscard]] static constexpr bool is_efb_copy_dimension(uint16_t tw, uint16_t th) noexcept {
        return (tw == kGvfj08DefaultEfbWidth && th == kGvfj08DefaultEfbHeight) ||
               (tw == kVjV3ViOrthoWidth && th == kVjV3ViOrthoHeight) ||
               (tw == 256u && th == 224u) ||
               (tw > th && tw <= 320u && th <= 240u && tw >= 64u && th >= 64u);
    }

    [[nodiscard]] static constexpr bool is_square_mask_dimension(uint16_t tw, uint16_t th) noexcept {
        return (tw == th) && (tw == 32u || tw == 64u || tw == 128u || tw == 256u || tw == 512u);
    }

    [[nodiscard]] static constexpr bool is_small_noise_tile_dimension(uint16_t tw, uint16_t th) noexcept {
        return (tw >= 16u && tw <= 256u && th >= 16u && th <= 256u);
    }

private:
    VjV3ClassifierConfig config_{};
};

} // namespace vj
