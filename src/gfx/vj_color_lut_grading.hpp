#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Comic Half-Tone & 16x16x16 3D Color LUT Grading
// Controller (Normal / Slow / Mach Speed / Burnout / Sweet Mode)
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct ColorLut* identifiers to coexist cleanly with
// vj_vfx_screentone_pass.hpp and vj_gfx_postprocess_pipeline.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace vj::gfx {

inline constexpr size_t kColorLutDim        = 16u;
inline constexpr size_t kColorLutEntryCount = kColorLutDim * kColorLutDim * kColorLutDim; // 4096

enum class ColorLutPreset : uint8_t {
    Normal    = 0u,
    Slow      = 1u,
    MachSpeed = 2u,
    Burnout   = 3u,
    SweetMode = 4u
};

struct ColorLutRgb {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

struct ColorLutGradeParams {
    ColorLutPreset from_preset        = ColorLutPreset::Normal;
    ColorLutPreset target_preset      = ColorLutPreset::Normal;
    float          transition_alpha   = 1.0f; // [0.0 .. 1.0]
    float          halftone_intensity = 0.0f; // [0.0 .. 1.0]
    float          saturation_scale   = 1.0f;
};

class VjColorLutGrading {
public:
    VjColorLutGrading();

    void reset() noexcept;

    // Generates a deterministic 16x16x16 RGB LUT for the requested preset.
    [[nodiscard]] static std::vector<ColorLutRgb> generate_lut_16x16x16(ColorLutPreset preset);

    // Evaluates a single RGB color through a 16x16x16 LUT using trilinear interpolation.
    [[nodiscard]] static ColorLutRgb evaluate_lut_trilinear(
        const std::vector<ColorLutRgb>& lut,
        const ColorLutRgb& rgb
    ) noexcept;

    // Transitions smoothly toward `target` over `transition_frames` frames.
    void set_target_preset(ColorLutPreset target, float transition_frames = 8.0f) noexcept;
    void step_frame() noexcept;

    // Evaluates the active blended LUT (lerping from_preset -> target_preset by transition_alpha).
    [[nodiscard]] ColorLutRgb grade_color(const ColorLutRgb& rgb) const noexcept;

    [[nodiscard]] ColorLutGradeParams current_params() const noexcept;
    [[nodiscard]] const std::vector<ColorLutRgb>& preset_lut(ColorLutPreset preset) const noexcept;
    [[nodiscard]] static float compute_saturation(const ColorLutRgb& rgb) noexcept;
    [[nodiscard]] static std::string_view preset_to_string(ColorLutPreset preset) noexcept;

private:
    static ColorLutRgb transform_color_for_preset(ColorLutPreset preset, const ColorLutRgb& c) noexcept;
    static float default_halftone_for_preset(ColorLutPreset preset) noexcept;
    static float default_saturation_for_preset(ColorLutPreset preset) noexcept;

    std::array<std::vector<ColorLutRgb>, 5u> preset_luts_{};
    ColorLutPreset                           from_preset_        = ColorLutPreset::Normal;
    ColorLutPreset                           target_preset_      = ColorLutPreset::Normal;
    float                                    transition_alpha_   = 1.0f;
    float                                    transition_step_    = 1.0f;
};

} // namespace vj::gfx
