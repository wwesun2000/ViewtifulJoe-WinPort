#include "vj_color_lut_grading.hpp"

#include <algorithm>
#include <cmath>

namespace vj::gfx {

VjColorLutGrading::VjColorLutGrading() {
    for (uint8_t i = 0u; i < 5u; ++i) {
        preset_luts_[i] = generate_lut_16x16x16(static_cast<ColorLutPreset>(i));
    }
    reset();
}

void VjColorLutGrading::reset() noexcept {
    from_preset_      = ColorLutPreset::Normal;
    target_preset_    = ColorLutPreset::Normal;
    transition_alpha_ = 1.0f;
    transition_step_  = 1.0f;
}

ColorLutRgb VjColorLutGrading::transform_color_for_preset(
    ColorLutPreset preset,
    const ColorLutRgb& c
) noexcept {
    const float r = std::clamp<float>(c.r, 0.0f, 1.0f);
    const float g = std::clamp<float>(c.g, 0.0f, 1.0f);
    const float b = std::clamp<float>(c.b, 0.0f, 1.0f);

    switch (preset) {
        case ColorLutPreset::Normal:
            return ColorLutRgb{r, g, b};
        case ColorLutPreset::Slow: {
            // Cool indigo tint
            const float out_r = std::clamp<float>(r * 0.78f + 0.04f, 0.0f, 1.0f);
            const float out_g = std::clamp<float>(g * 0.86f + 0.05f, 0.0f, 1.0f);
            const float out_b = std::clamp<float>(b * 1.15f + 0.12f, 0.0f, 1.0f);
            return ColorLutRgb{out_r, out_g, out_b};
        }
        case ColorLutPreset::MachSpeed: {
            // Fiery amber / crimson boost
            const float out_r = std::clamp<float>(r * 1.20f + 0.10f, 0.0f, 1.0f);
            const float out_g = std::clamp<float>(g * 0.96f + 0.04f, 0.0f, 1.0f);
            const float out_b = std::clamp<float>(b * 0.70f, 0.0f, 1.0f);
            return ColorLutRgb{out_r, out_g, out_b};
        }
        case ColorLutPreset::Burnout: {
            // Heavily desaturated cool grey
            const float luma = 0.299f * r + 0.587f * g + 0.114f * b;
            constexpr float kSat = 0.15f;
            const float out_r = std::clamp<float>(luma + (r - luma) * kSat, 0.0f, 1.0f);
            const float out_g = std::clamp<float>(luma + (g - luma) * kSat, 0.0f, 1.0f);
            const float out_b = std::clamp<float>(luma + (b - luma) * kSat, 0.0f, 1.0f);
            return ColorLutRgb{out_r, out_g, out_b};
        }
        case ColorLutPreset::SweetMode: {
            // Warm comic pop
            const float out_r = std::clamp<float>(r * 1.08f + 0.03f, 0.0f, 1.0f);
            const float out_g = std::clamp<float>(g * 1.05f + 0.02f, 0.0f, 1.0f);
            const float out_b = std::clamp<float>(b * 1.04f + 0.03f, 0.0f, 1.0f);
            return ColorLutRgb{out_r, out_g, out_b};
        }
        default:
            return ColorLutRgb{r, g, b};
    }
}

std::vector<ColorLutRgb> VjColorLutGrading::generate_lut_16x16x16(ColorLutPreset preset) {
    std::vector<ColorLutRgb> lut(kColorLutEntryCount);
    const float inv = 1.0f / static_cast<float>(kColorLutDim - 1u);
    for (size_t b = 0u; b < kColorLutDim; ++b) {
        for (size_t g = 0u; g < kColorLutDim; ++g) {
            for (size_t r = 0u; r < kColorLutDim; ++r) {
                const size_t idx = (b * kColorLutDim + g) * kColorLutDim + r;
                const ColorLutRgb src{
                    static_cast<float>(r) * inv,
                    static_cast<float>(g) * inv,
                    static_cast<float>(b) * inv
                };
                lut[idx] = transform_color_for_preset(preset, src);
            }
        }
    }
    return lut;
}

ColorLutRgb VjColorLutGrading::evaluate_lut_trilinear(
    const std::vector<ColorLutRgb>& lut,
    const ColorLutRgb& rgb
) noexcept {
    if (lut.size() != kColorLutEntryCount) {
        return rgb;
    }

    const float scale = static_cast<float>(kColorLutDim - 1u);
    const float rf = std::clamp<float>(rgb.r, 0.0f, 1.0f) * scale;
    const float gf = std::clamp<float>(rgb.g, 0.0f, 1.0f) * scale;
    const float bf = std::clamp<float>(rgb.b, 0.0f, 1.0f) * scale;

    const size_t r0 = static_cast<size_t>(std::floor(rf));
    const size_t g0 = static_cast<size_t>(std::floor(gf));
    const size_t b0 = static_cast<size_t>(std::floor(bf));
    const size_t r1 = std::min<size_t>(r0 + 1u, kColorLutDim - 1u);
    const size_t g1 = std::min<size_t>(g0 + 1u, kColorLutDim - 1u);
    const size_t b1 = std::min<size_t>(b0 + 1u, kColorLutDim - 1u);

    const float tr = rf - static_cast<float>(r0);
    const float tg = gf - static_cast<float>(g0);
    const float tb = bf - static_cast<float>(b0);

    auto at = [&lut](size_t r, size_t g, size_t b) noexcept -> const ColorLutRgb& {
        return lut[(b * kColorLutDim + g) * kColorLutDim + r];
    };
    auto lerp_rgb = [](const ColorLutRgb& a, const ColorLutRgb& b, float t) noexcept -> ColorLutRgb {
        return ColorLutRgb{
            a.r + (b.r - a.r) * t,
            a.g + (b.g - a.g) * t,
            a.b + (b.b - a.b) * t
        };
    };

    const auto c00 = lerp_rgb(at(r0, g0, b0), at(r1, g0, b0), tr);
    const auto c10 = lerp_rgb(at(r0, g1, b0), at(r1, g1, b0), tr);
    const auto c01 = lerp_rgb(at(r0, g0, b1), at(r1, g0, b1), tr);
    const auto c11 = lerp_rgb(at(r0, g1, b1), at(r1, g1, b1), tr);
    const auto c0  = lerp_rgb(c00, c10, tg);
    const auto c1  = lerp_rgb(c01, c11, tg);
    return lerp_rgb(c0, c1, tb);
}

void VjColorLutGrading::set_target_preset(ColorLutPreset target, float transition_frames) noexcept {
    if (target == target_preset_) {
        return;
    }
    from_preset_   = target_preset_;
    target_preset_ = target;
    if (transition_frames <= 0.0f) {
        transition_alpha_ = 1.0f;
        transition_step_  = 1.0f;
    } else {
        transition_alpha_ = 0.0f;
        transition_step_  = 1.0f / transition_frames;
    }
}

void VjColorLutGrading::step_frame() noexcept {
    if (transition_alpha_ < 1.0f) {
        transition_alpha_ = std::clamp<float>(transition_alpha_ + transition_step_, 0.0f, 1.0f);
    }
}

ColorLutRgb VjColorLutGrading::grade_color(const ColorLutRgb& rgb) const noexcept {
    const auto a = evaluate_lut_trilinear(preset_lut(from_preset_), rgb);
    const auto b = evaluate_lut_trilinear(preset_lut(target_preset_), rgb);
    const float t = transition_alpha_;
    return ColorLutRgb{
        a.r + (b.r - a.r) * t,
        a.g + (b.g - a.g) * t,
        a.b + (b.b - a.b) * t
    };
}

ColorLutGradeParams VjColorLutGrading::current_params() const noexcept {
    const float t = transition_alpha_;
    const float ht_a = default_halftone_for_preset(from_preset_);
    const float ht_b = default_halftone_for_preset(target_preset_);
    const float sat_a = default_saturation_for_preset(from_preset_);
    const float sat_b = default_saturation_for_preset(target_preset_);

    ColorLutGradeParams p{};
    p.from_preset        = from_preset_;
    p.target_preset      = target_preset_;
    p.transition_alpha   = t;
    p.halftone_intensity = ht_a + (ht_b - ht_a) * t;
    p.saturation_scale   = sat_a + (sat_b - sat_a) * t;
    return p;
}

const std::vector<ColorLutRgb>& VjColorLutGrading::preset_lut(ColorLutPreset preset) const noexcept {
    const size_t idx = static_cast<size_t>(preset);
    return preset_luts_[idx < 5u ? idx : 0u];
}

float VjColorLutGrading::compute_saturation(const ColorLutRgb& rgb) noexcept {
    const float hi = std::max<float>({rgb.r, rgb.g, rgb.b});
    const float lo = std::min<float>({rgb.r, rgb.g, rgb.b});
    return hi - lo;
}

std::string_view VjColorLutGrading::preset_to_string(ColorLutPreset preset) noexcept {
    switch (preset) {
        case ColorLutPreset::Normal:    return "Normal";
        case ColorLutPreset::Slow:      return "Slow";
        case ColorLutPreset::MachSpeed: return "MachSpeed";
        case ColorLutPreset::Burnout:   return "Burnout";
        case ColorLutPreset::SweetMode: return "SweetMode";
        default:                        return "Unknown";
    }
}

float VjColorLutGrading::default_halftone_for_preset(ColorLutPreset preset) noexcept {
    switch (preset) {
        case ColorLutPreset::Slow:      return 0.45f;
        case ColorLutPreset::MachSpeed: return 0.60f;
        case ColorLutPreset::Burnout:   return 0.75f;
        case ColorLutPreset::SweetMode: return 0.20f;
        case ColorLutPreset::Normal:
        default:                        return 0.0f;
    }
}

float VjColorLutGrading::default_saturation_for_preset(ColorLutPreset preset) noexcept {
    switch (preset) {
        case ColorLutPreset::Burnout:   return 0.15f;
        case ColorLutPreset::Slow:      return 0.85f;
        case ColorLutPreset::MachSpeed: return 1.15f;
        case ColorLutPreset::SweetMode: return 1.10f;
        case ColorLutPreset::Normal:
        default:                        return 1.0f;
    }
}

} // namespace vj::gfx
