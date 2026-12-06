#include "vj_display_hdr_tonemap.hpp"

#include <algorithm>
#include <cmath>

namespace vj::gfx {

VjDisplayHdrTonemap::VjDisplayHdrTonemap(const HdrToneCalibration& cal) noexcept {
    set_calibration(cal);
}

void VjDisplayHdrTonemap::set_calibration(const HdrToneCalibration& cal) noexcept {
    cal_                   = cal;
    cal_.brightness_bias   = std::clamp<float>(cal.brightness_bias, -0.25f, 0.25f);
    cal_.gamma             = std::clamp<float>(cal.gamma, 1.6f, 2.8f);
    cal_.paper_white_nits  = std::clamp<float>(cal.paper_white_nits, 80.0f, 500.0f);
    cal_.peak_display_nits = std::clamp<float>(cal.peak_display_nits, 200.0f, 4000.0f);
    if (cal_.peak_display_nits < cal_.paper_white_nits) {
        cal_.peak_display_nits = cal_.paper_white_nits;
    }
    cal_.black_ink_floor   = std::clamp<float>(cal.black_ink_floor, 0.0f, 0.20f);
}

HdrToneOutputSpace VjDisplayHdrTonemap::active_output_space() const noexcept {
    if (!cal_.display_hdr_ready && cal_.requested_space != HdrToneOutputSpace::SdrSrgb) {
        return HdrToneOutputSpace::SdrSrgb;
    }
    return cal_.requested_space;
}

bool VjDisplayHdrTonemap::is_hdr_fallback_active() const noexcept {
    return !cal_.display_hdr_ready && cal_.requested_space != HdrToneOutputSpace::SdrSrgb;
}

float VjDisplayHdrTonemap::srgb_to_linear(float c) noexcept {
    const float x = std::clamp<float>(c, 0.0f, 1.0f);
    if (x <= 0.04045f) {
        return x / 12.92f;
    }
    return std::pow((x + 0.055f) / 1.055f, 2.4f);
}

float VjDisplayHdrTonemap::linear_to_srgb(float c) noexcept {
    const float x = std::clamp<float>(c, 0.0f, 1.0f);
    if (x <= 0.0031308f) {
        return x * 12.92f;
    }
    return 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
}

float VjDisplayHdrTonemap::nits_to_pq(float nits) noexcept {
    const float y = std::clamp<float>(nits / 10000.0f, 0.0f, 1.0f);
    constexpr float kM1 = 0.1593017578125f;
    constexpr float kM2 = 78.84375f;
    constexpr float kC1 = 0.8359375f;
    constexpr float kC2 = 18.8515625f;
    constexpr float kC3 = 18.6875f;
    const float ym1 = std::pow(y, kM1);
    const float num = kC1 + kC2 * ym1;
    const float den = 1.0f + kC3 * ym1;
    return std::clamp<float>(std::pow(num / den, kM2), 0.0f, 1.0f);
}

float VjDisplayHdrTonemap::rolloff_highlight(float linear_val, float ceiling) noexcept {
    const float x = std::max<float>(0.0f, linear_val);
    const float c = std::max<float>(0.01f, ceiling);
    // Smooth monotonic rational shoulder: maps [0, +inf) strictly monotonically into [0, c)
    return (x * c) / (x + c);
}

float VjDisplayHdrTonemap::apply_ink_safe_brightness_gamma(float srgb_ch) const noexcept {
    const float x = std::clamp<float>(srgb_ch, 0.0f, 1.0f);
    // Smoothstep weight = 0 below black_ink_floor so #101014 comic ink is never washed out
    float ink_weight = 1.0f;
    if (cal_.black_ink_floor > 1e-5f) {
        const float t = std::clamp<float>(
            (x - cal_.black_ink_floor) / (cal_.black_ink_floor * 2.0f),
            0.0f,
            1.0f
        );
        ink_weight = t * t * (3.0f - 2.0f * t);
    }

    const float biased = std::clamp<float>(x + cal_.brightness_bias * ink_weight, 0.0f, 1.0f);
    const float gamma_exp = 2.2f / cal_.gamma;
    const float graded = (biased > 0.0f) ? std::pow(biased, gamma_exp) : 0.0f;
    return std::clamp<float>(x + (graded - x) * ink_weight, 0.0f, 1.0f);
}

HdrToneRgb VjDisplayHdrTonemap::map_srgb_pixel(const HdrToneRgb& srgb_in) const noexcept {
    const float sr = apply_ink_safe_brightness_gamma(srgb_in.r);
    const float sg = apply_ink_safe_brightness_gamma(srgb_in.g);
    const float sb = apply_ink_safe_brightness_gamma(srgb_in.b);

    const HdrToneOutputSpace space = active_output_space();
    if (space == HdrToneOutputSpace::SdrSrgb) {
        return HdrToneRgb{sr, sg, sb};
    }

    const float lr = srgb_to_linear(sr);
    const float lg = srgb_to_linear(sg);
    const float lb = srgb_to_linear(sb);

    // Scale linear scene luminance to nits and apply monotonic peak shoulder roll-off
    const float nits_r = rolloff_highlight(lr * cal_.paper_white_nits, cal_.peak_display_nits);
    const float nits_g = rolloff_highlight(lg * cal_.paper_white_nits, cal_.peak_display_nits);
    const float nits_b = rolloff_highlight(lb * cal_.paper_white_nits, cal_.peak_display_nits);

    if (space == HdrToneOutputSpace::ScRgbLinear) {
        return HdrToneRgb{nits_r / 80.0f, nits_g / 80.0f, nits_b / 80.0f};
    }

    // Hdr10Pq
    return HdrToneRgb{nits_to_pq(nits_r), nits_to_pq(nits_g), nits_to_pq(nits_b)};
}

HdrToneGpuUbo VjDisplayHdrTonemap::pack_gpu_ubo() const noexcept {
    HdrToneGpuUbo ubo{};
    ubo.brightness_bias   = cal_.brightness_bias;
    ubo.inv_gamma         = 1.0f / cal_.gamma;
    ubo.paper_white_nits  = cal_.paper_white_nits;
    ubo.peak_display_nits = cal_.peak_display_nits;
    ubo.black_ink_floor   = cal_.black_ink_floor;
    ubo.active_space      = static_cast<uint32_t>(active_output_space());
    ubo.hdr_fallback_used = is_hdr_fallback_active() ? 1u : 0u;
    return ubo;
}

std::string_view VjDisplayHdrTonemap::space_to_string(HdrToneOutputSpace sp) noexcept {
    switch (sp) {
        case HdrToneOutputSpace::SdrSrgb:     return "SdrSrgb";
        case HdrToneOutputSpace::ScRgbLinear: return "ScRgbLinear";
        case HdrToneOutputSpace::Hdr10Pq:     return "Hdr10Pq";
        default:                              return "Unknown";
    }
}

} // namespace vj::gfx
