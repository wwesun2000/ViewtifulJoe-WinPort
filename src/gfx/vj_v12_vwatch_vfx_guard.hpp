#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vj {

// Verified GVFJ08 V-Watch active VFX bitflags
inline constexpr uint32_t kVjV12BitVfxSlow = 0x00000001u;
inline constexpr uint32_t kVjV12BitVfxMach = 0x00000002u;
inline constexpr uint32_t kVjV12BitVfxZoom = 0x00000004u;
inline constexpr uint32_t kVjV12GxTexFmtIA8 = 3u;
inline constexpr float kVjV12BaseAspect43 = 4.0f / 3.0f;

enum class VjV12VWatchMode : uint8_t {
    None = 0u,
    Slow = 1u,
    MachSpeed = 2u,
    ZoomIn = 3u
};

enum class VjV12RenderBackend : uint8_t {
    Vulkan13 = 0u,
    Direct3D11 = 1u
};

enum class VjV12AspectPreset : uint8_t {
    Standard4x3 = 0u,
    Widescreen16x9 = 1u,
    Ultrawide21x9 = 2u
};

struct VjV12DrawPassDesc {
    bool is_ortho = true;
    bool blended = true;
    bool subtractive_blend = false;
    bool depth_test_enabled = false;
    bool is_hud_element = false;
    uint32_t vfx_bitmask = 0u;
    uint32_t gx_tex_format = 0u;
    uint16_t texture_width = 0u;
    uint16_t texture_height = 0u;
    float min_nx = -1.0f;
    float max_nx = 1.0f;
    float min_ny = -1.0f;
    float max_ny = 1.0f;
    float avg_alpha = 1.0f;
};

struct VjV12ExpansionParams {
    VjV12VWatchMode mode = VjV12VWatchMode::None;
    VjV12RenderBackend backend = VjV12RenderBackend::Vulkan13;
    float target_aspect = kVjV12BaseAspect43;
    float aspect_scale_x = 1.0f;
    bool expand_to_full_width = false;
    bool preserve_43_hud_scale = true;
    bool preserve_cel_outline = true;
    bool is_zoom_ia8_spotlight = false;
    float expanded_min_nx = -1.0f;
    float expanded_max_nx = 1.0f;
    float expanded_min_ny = -1.0f;
    float expanded_max_ny = 1.0f;
    float uv_scale_x = 1.0f;
    float uv_scale_y = 1.0f;
    float uv_offset_x = 0.0f;
    float uv_offset_y = 0.0f;
    float sepia_tint_strength = 0.0f;
    float sprocket_band_height_ndc = 0.0f;
    float afterimage_spread_scale = 1.0f;
    float speedline_edge_extension = 0.0f;
    float vignette_inner_radius = 0.0f;
    float vignette_outer_radius = 1.0f;
};

struct VjV12SeamReport {
    float left_seam_delta = 0.0f;
    float right_seam_delta = 0.0f;
    float max_seam_delta = 0.0f;
    bool seam_ok = false;
};

struct VjV12OutlineReport {
    uint32_t outline_pixel_count = 0u;
    uint32_t broken_segment_count = 0u;
    float continuity_ratio = 0.0f;
    bool outline_ok = false;
};

struct VjV12ParityReport {
    float max_param_delta = 0.0f;
    bool flags_identical = false;
    bool parity_ok = false;
};

class VjV12VWatchVfxGuard {
public:
    [[nodiscard]] static constexpr float resolve_aspect_ratio(VjV12AspectPreset preset) noexcept {
        switch (preset) {
            case VjV12AspectPreset::Standard4x3:   return 4.0f / 3.0f;
            case VjV12AspectPreset::Widescreen16x9: return 16.0f / 9.0f;
            case VjV12AspectPreset::Ultrawide21x9:  return 21.0f / 9.0f;
            default:                                return 4.0f / 3.0f;
        }
    }

    [[nodiscard]] static VjV12VWatchMode classify_vwatch_mode(const VjV12DrawPassDesc& desc) noexcept;

    [[nodiscard]] static VjV12ExpansionParams compute_expansion(
        const VjV12DrawPassDesc& desc,
        VjV12AspectPreset aspect_preset,
        VjV12RenderBackend backend) noexcept;

    [[nodiscard]] static VjV12SeamReport verify_widescreen_seams_rgba8(
        const uint8_t* rgba8,
        uint32_t width,
        uint32_t height,
        VjV12AspectPreset aspect_preset,
        float max_allowed_delta = 48.0f) noexcept;

    [[nodiscard]] static VjV12OutlineReport verify_cel_outline_continuity_rgba8(
        const uint8_t* rgba8,
        uint32_t width,
        uint32_t height,
        uint8_t dark_luma_threshold = 42u,
        float min_continuity_ratio = 0.90f) noexcept;

    [[nodiscard]] static VjV12ParityReport compare_backend_parity(
        const VjV12ExpansionParams& vulkan_params,
        const VjV12ExpansionParams& d3d11_params,
        float tolerance = 1e-5f) noexcept;
};

} // namespace vj
