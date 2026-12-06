#pragma once

#include <array>
#include <cstdint>
#include <string>

namespace vj::gfx {

enum class ProdWsAspectPreset : uint8_t {
    Classic43     = 0u,
    Widescreen169 = 1u,
    Ultrawide219  = 2u
};

enum class ProdWsProjectionKind : uint8_t {
    Unknown       = 0u,
    Perspective3D = 1u,
    Ortho2D       = 2u
};

struct ProdWsMtx44 {
    std::array<std::array<float, 4u>, 4u> m{};
};

struct ProdWsRect {
    uint32_t x      = 0u;
    uint32_t y      = 0u;
    uint32_t width  = 640u;
    uint32_t height = 480u;
};

struct ProdWsOrthoBounds {
    float left                   = 0.0f;
    float right                  = 640.0f;
    float top                    = 0.0f;
    float bottom                 = 480.0f;
    float hud_pixel_aspect_ratio = 1.0f;
};

struct ProdWsFmvExclusionZone {
    ProdWsRect active_43_rect{};
    ProdWsRect left_pillarbox_exclusion{};
    ProdWsRect right_pillarbox_exclusion{};
    bool       has_exclusion_zones = false;
};

struct ProdWsScissorClampResult {
    ProdWsRect clamped_rect{};
    bool       fmv_43_locked    = false;
    bool       pillarbox_active = false;
};

struct ProdWsVfxSprocketClamp {
    uint32_t active_vfx_bits        = 0u;
    bool     slow_active            = false;
    bool     mach_active            = false;
    bool     zoom_active            = false;
    float    sprocket_band_height   = 0.0f; // Clamped to [0.0, 0.25]
    float    sprocket_uv_repeat_x   = 8.0f;
    float    ndc_min_x              = -1.0f;
    float    ndc_max_x              = 1.0f;
    uint32_t top_band_px            = 0u;
    uint32_t bottom_band_px         = 0u;
    uint32_t left_strip_px          = 0u;
    uint32_t right_strip_px         = 0u;
    float    zoom_spotlight_rad_x   = 0.0f;
    float    zoom_spotlight_rad_y   = 0.0f;
};

struct ProdWsCelStrokeParams {
    uint32_t target_width           = 640u;
    uint32_t target_height          = 480u;
    uint32_t clamped_scale          = 1u;
    float    base_thickness_px      = 1.5f;
    float    scaled_thickness_px    = 1.5f;
    float    normalized_thickness_y = 1.5f / 480.0f;
    float    sobel_step_u           = 1.5f / 640.0f;
    float    sobel_step_v           = 1.5f / 480.0f;
};

struct ProdWsCompositorInput {
    uint32_t    surface_width      = 1920u;
    uint32_t    surface_height     = 1080u;
    uint32_t    internal_scale     = 2u;
    float       base_cel_ink_px    = 1.5f;
    uint32_t    vfx_bitmask        = 0u;
    float       slow_intensity     = 1.0f;
    float       zoom_intensity     = 1.0f;
    bool        is_fmv_active      = false;
    bool        is_2d_vfx_mask     = false;
    ProdWsMtx44 src_proj_3d{};
    ProdWsMtx44 src_proj_2d{};
    ProdWsRect  gc_scissor_640x480{0u, 0u, 640u, 480u};
};

struct ProdWsCompositorOutput {
    ProdWsAspectPreset       aspect_preset       = ProdWsAspectPreset::Widescreen169;
    float                    target_aspect_ratio = 16.0f / 9.0f;
    float                    expand_factor       = 4.0f / 3.0f;
    ProdWsProjectionKind     proj_3d_kind        = ProdWsProjectionKind::Unknown;
    ProdWsProjectionKind     proj_2d_kind        = ProdWsProjectionKind::Unknown;
    ProdWsMtx44              adapted_proj_3d{};
    ProdWsMtx44              adapted_proj_2d{};
    ProdWsOrthoBounds        hud_ortho{};
    ProdWsFmvExclusionZone   fmv_zone{};
    ProdWsScissorClampResult scissor{};
    ProdWsVfxSprocketClamp   vfx_sprockets{};
    ProdWsCelStrokeParams    cel_stroke{};
};

class VjProdWidescreenFxCompositor {
public:
    static constexpr float    kBaseAspect43   = 4.0f / 3.0f;
    static constexpr float    kBaseHudWidth   = 640.0f;
    static constexpr float    kBaseHudHeight  = 480.0f;
    static constexpr uint32_t kMinScale       = 1u;
    static constexpr uint32_t kMaxScale       = 6u;
    static constexpr uint32_t kVfxFlagSlow    = 0x00008000u;
    static constexpr uint32_t kVfxFlagMach    = 0x00010000u;
    static constexpr uint32_t kVfxFlagZoom    = 0x00020000u;

    VjProdWidescreenFxCompositor() noexcept = default;
    ~VjProdWidescreenFxCompositor() = default;

    void set_aspect_preset(ProdWsAspectPreset preset) noexcept { preset_ = preset; }
    [[nodiscard]] ProdWsAspectPreset aspect_preset() const noexcept { return preset_; }

    [[nodiscard]] static constexpr float target_aspect_ratio(ProdWsAspectPreset preset) noexcept {
        if (preset == ProdWsAspectPreset::Classic43) {
            return 4.0f / 3.0f;
        }
        if (preset == ProdWsAspectPreset::Ultrawide219) {
            return 21.0f / 9.0f;
        }
        return 16.0f / 9.0f;
    }

    [[nodiscard]] static constexpr float expand_factor_for(ProdWsAspectPreset preset) noexcept {
        return target_aspect_ratio(preset) / kBaseAspect43;
    }

    [[nodiscard]] static ProdWsProjectionKind classify_projection(const ProdWsMtx44& mtx) noexcept;
    [[nodiscard]] ProdWsMtx44 adapt_projection(const ProdWsMtx44& src_proj) const noexcept;
    [[nodiscard]] ProdWsOrthoBounds compute_centered_hud_ortho() const noexcept;

    [[nodiscard]] static ProdWsFmvExclusionZone compute_fmv_43_exclusion_zone(
        uint32_t surface_w,
        uint32_t surface_h
    ) noexcept;

    [[nodiscard]] ProdWsScissorClampResult adapt_scissor_rect(
        const ProdWsRect& gc_scissor_640x480,
        uint32_t surface_w,
        uint32_t surface_h,
        bool is_fmv_active,
        bool is_2d_vfx_mask
    ) const noexcept;

    [[nodiscard]] ProdWsVfxSprocketClamp compute_vfx_sprocket_clamp(
        uint32_t vfx_bitmask,
        float slow_intensity,
        float zoom_intensity,
        uint32_t surface_w,
        uint32_t surface_h
    ) const noexcept;

    [[nodiscard]] ProdWsCelStrokeParams compute_cel_stroke_params(
        uint32_t internal_scale,
        float base_ink_px
    ) const noexcept;

    [[nodiscard]] static std::array<float, 12u> guard_shadow_light_matrix(
        const std::array<float, 12u>& widened_mtx34,
        bool is_world_shadow,
        ProdWsAspectPreset preset
    ) noexcept;

    [[nodiscard]] ProdWsCompositorOutput compose(const ProdWsCompositorInput& input) const noexcept;

private:
    ProdWsAspectPreset preset_ = ProdWsAspectPreset::Widescreen169;
};

} // namespace vj::gfx
