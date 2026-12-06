#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room VFX Film-Strip Sprockets, Mach Speed
// Afterimage Ring, Zoom Halftone Screentone & Burnout Desaturation Post-Pass
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct VfxTone* identifiers to coexist cleanly with
// vj_vfx_film_overlay.hpp, vj_gfx_postprocess_pipeline.hpp, and vj_gx_types.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj::gfx {

inline constexpr std::size_t kVfxToneAfterimageSlots = 6u;

struct VfxToneInputFlags {
    bool  slow_active       = false;
    bool  mach_speed_active = false;
    bool  zoom_active       = false;
    bool  burnout_active    = false;
    float hero_pos_x        = 0.0f;
    float hero_pos_y        = 0.0f;
};

struct VfxToneSprocketLayout {
    uint32_t surface_width      = 1920u;
    uint32_t surface_height     = 1080u;
    uint32_t left_strip_width   = 0u;
    uint32_t right_strip_x      = 0u;
    uint32_t right_strip_width  = 0u;
    uint32_t top_letterbox_h    = 0u;
    uint32_t bottom_letterbox_h = 0u;
    uint32_t sprocket_holes_y   = 0u;
};

struct VfxToneAfterimageGhost {
    bool  active  = false;
    float pos_x   = 0.0f;
    float pos_y   = 0.0f;
    float opacity = 0.0f;
    float tint_r  = 1.0f;
    float tint_g  = 0.35f;
    float tint_b  = 0.10f;
};

// 64-byte unified shader constant block (Vulkan 1.3 / D3D11 parity)
struct VfxToneUniforms {
    float    slow_weight          = 0.0f; // [0..1] sepia/indigo + blur vignette
    float    mach_weight          = 0.0f; // [0..1] fiery orange-red trails
    float    zoom_weight          = 0.0f; // [0..1] radial halftone screentone + letterbox
    float    burnout_desat        = 0.0f; // [0..1] greyscale desaturation
    float    vignette_strength    = 0.0f;
    float    halftone_dot_density = 0.0f;
    float    tint_r               = 1.0f;
    float    tint_g               = 1.0f;
    float    tint_b               = 1.0f;
    float    letterbox_frac       = 0.0f;
    float    sprocket_scroll_v    = 0.0f;
    float    afterimage_alpha     = 0.0f;
    uint32_t active_ghost_count   = 0u;
    uint32_t active_flag_bits     = 0u;
    uint32_t frame_index          = 0u;
    uint32_t magic                = 0x564A5450u; // "VJTP"
};

static_assert(sizeof(VfxToneUniforms) == 64u, "VfxToneUniforms must be 64 bytes");

class VjVfxScreentonePass {
public:
    VjVfxScreentonePass() noexcept = default;

    void reset() noexcept;

    // Steps all VFX blend weights, burnout fade curve, sprocket scroll, and Mach Speed afterimage ring.
    VfxToneUniforms step_frame(const VfxToneInputFlags& flags, float delta_sec = 1.0f / 60.0f) noexcept;

    // Computes 16:9 / 21:9 / 4:3 safe-zone sprocket strips and Zoom letterbox bars.
    [[nodiscard]] VfxToneSprocketLayout compute_sprocket_layout(
        uint32_t surface_w,
        uint32_t surface_h
    ) const noexcept;

    // CPU reference pixel tone-mapper applying Slow/Mach tint + Burnout luminance desaturation.
    [[nodiscard]] std::array<float, 3u> evaluate_pixel_rgb(float r, float g, float b) const noexcept;

    [[nodiscard]] const VfxToneUniforms& uniforms() const noexcept { return uniforms_; }
    [[nodiscard]] const std::array<VfxToneAfterimageGhost, kVfxToneAfterimageSlots>& afterimages() const noexcept {
        return ghosts_;
    }

private:
    static float approach(float current, float target, float max_step) noexcept;

    VfxToneUniforms                                             uniforms_{};
    std::array<VfxToneAfterimageGhost, kVfxToneAfterimageSlots> ghosts_{};
    std::size_t                                                      ghost_write_cursor_ = 0u;
    uint32_t                                                    frame_index_        = 0u;
};

} // namespace vj::gfx
