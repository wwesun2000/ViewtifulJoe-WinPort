#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace vj::gfx {

// Clean-room VFX state bitmask flags
inline constexpr uint32_t kVfxBitNone      = 0x00000000u;
inline constexpr uint32_t kVfxBitSlow      = 0x00008000u; // Slow Motion (film sepia + sprockets)
inline constexpr uint32_t kVfxBitMachSpeed = 0x00010000u; // Mach Speed (warm afterimage + speedlines)
inline constexpr uint32_t kVfxBitZoom      = 0x00020000u; // Zoom In (comic spotlight + vignette)

inline constexpr float kBaseAspect4x3  = 4.0f / 3.0f;
inline constexpr float kBaseAspect16x9 = 16.0f / 9.0f;
inline constexpr float kBaseAspect21x9 = 21.0f / 9.0f;

enum class VfxAspectMode : uint8_t {
    Ratio4x3  = 0u,
    Ratio16x9 = 1u,
    Ratio21x9 = 2u,
    Custom    = 3u
};

struct VfxViewport {
    uint32_t      width  = 1280u;
    uint32_t      height = 720u;
    VfxAspectMode mode   = VfxAspectMode::Ratio16x9;

    [[nodiscard]] float aspect_ratio() const noexcept;
};

struct VfxOverlayInput {
    uint32_t    vfx_bitmask    = kVfxBitNone;
    VfxViewport viewport{};
    float       slow_intensity = 1.0f;
    float       mach_intensity = 1.0f;
    float       zoom_intensity = 1.0f;
    float       zoom_focus_x   = 0.5f; // Normalized [0, 1]
    float       zoom_focus_y   = 0.5f; // Normalized [0, 1]
    uint32_t    frame_counter  = 0u;
};

struct VfxVertex {
    float                ndc_x = 0.0f;
    float                ndc_y = 0.0f;
    float                u     = 0.0f;
    float                v     = 0.0f;
    std::array<float, 4> rgba{ 1.0f, 1.0f, 1.0f, 1.0f };
};

enum class VfxQuadLayer : uint8_t {
    FullscreenTint     = 0u,
    FilmSprocketTop    = 1u,
    FilmSprocketBottom = 2u,
    MachSpeedLines     = 3u,
    ZoomSpotlightMask  = 4u
};

struct VfxQuad {
    VfxQuadLayer             layer          = VfxQuadLayer::FullscreenTint;
    std::array<VfxVertex, 4> verts{};       // [0]=TL, [1]=TR, [2]=BL, [3]=BR
    bool                     additive_blend = false;
};

struct VfxGradeParams {
    float                sepia_weight           = 0.0f;
    float                vignette_strength      = 0.0f;
    float                film_grain_amount      = 0.0f;
    float                warm_afterimage_weight = 0.0f;
    float                speedline_density      = 0.0f;
    float                sprocket_band_height   = 0.0f; // Normalized height fraction [0, 0.25]
    float                sprocket_uv_repeat_x   = 8.0f;
    float                sprocket_scroll_u      = 0.0f;
    float                spotlight_radius_x     = 0.0f; // Aspect-compensated NDC radius
    float                spotlight_radius_y     = 0.0f;
    float                zoom_focus_x           = 0.5f;
    float                zoom_focus_y           = 0.5f;
    float                active_aspect          = kBaseAspect4x3;
    std::array<float, 4> primary_tint_rgba{ 1.0f, 1.0f, 1.0f, 0.0f };
};

struct VfxOverlayPlan {
    uint32_t             active_vfx_bits       = kVfxBitNone;
    VfxGradeParams       grade{};
    std::vector<VfxQuad> quads{};
    bool                 covers_full_ndc_width = false;
    float                min_covered_ndc_x     = 0.0f;
    float                max_covered_ndc_x     = 0.0f;
};

class VjVfxFilmOverlayComposer {
public:
    // Composes fullscreen-safe quads and post-processing grade weights for 4:3, 16:9, and 21:9.
    [[nodiscard]] static VfxOverlayPlan compose(const VfxOverlayInput& input);

    // CPU reference pixel evaluator at normalized screen coordinate (sx, sy) in [0, 1] x [0, 1].
    [[nodiscard]] static std::array<float, 4> evaluate_pixel_rgba(
        const VfxOverlayPlan& plan,
        float sx,
        float sy,
        const std::array<float, 3>& scene_rgb
    ) noexcept;
};

} // namespace vj::gfx
