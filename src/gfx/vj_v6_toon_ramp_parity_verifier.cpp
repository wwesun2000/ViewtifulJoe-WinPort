#include "vj_v6_toon_ramp_parity_verifier.hpp"

#include <algorithm>
#include <cmath>

namespace vj {

VjV6RgbaF32 VjV6ToonRampParityVerifier::evaluate_toon_ramp_cpu(
    const VjV6ToonRampInput& input,
    const std::array<float, kVjV6ToonRampWidth>& ramp_lut_u
) noexcept {
    if (input.stage1_mode != kVjV6Stage1ModeToonRamp) {
        return VjV6RgbaF32{1.0f, 1.0f, 1.0f, 1.0f};
    }
    float diffuse_sum = 0.0f;
    for (float l : input.xf_light_diffuse) {
        if (std::isfinite(l) && l > 0.0f) {
            diffuse_sum += l;
        }
    }
    const float u = std::clamp(diffuse_sum, 0.0f, 1.0f);
    const float scaled = u * static_cast<float>(kVjV6ToonRampWidth - 1u);
    const size_t i0 = static_cast<size_t>(std::floor(scaled));
    const size_t i1 = std::min<size_t>(i0 + 1u, static_cast<size_t>(kVjV6ToonRampWidth - 1u));
    const float frac = scaled - static_cast<float>(i0);
    const float band = ramp_lut_u[i0] * (1.0f - frac) + ramp_lut_u[i1] * frac;
    return VjV6RgbaF32{band, band, band, 1.0f};
}

VjV6RgbaF32 VjV6ToonRampParityVerifier::evaluate_env0_replace_cpu(const VjV6Env0ReplaceInput& input) noexcept {
    if (input.env0_reg == kVjV6Env0ReplaceMode) {
        // 0x08FFF8 Replace mode outputs texture directly without multiplying by dark ras_color
        return input.tex_color;
    }
    // Standard modulate fallback
    return VjV6RgbaF32{
        input.tex_color.r * input.ras_color.r,
        input.tex_color.g * input.ras_color.g,
        input.tex_color.b * input.ras_color.b,
        input.tex_color.a * input.ras_color.a
    };
}

bool VjV6ToonRampParityVerifier::is_depth_clear_quad_isolated(const VjV6Cmode0ZmodeInput& input) noexcept {
    return (!input.color_update) && (!input.alpha_update) && input.z_enable && input.z_write && (input.z_func == kVjV6ZFuncAlways);
}

bool VjV6ToonRampParityVerifier::validate_pre_hud_efb_copy(const VjV6EfbCopyRegion& r) noexcept {
    if (!r.pre_hud_captured) return false;
    if (r.anchor_src_va != kVjV6GxSetTexCopySrcVa || r.anchor_dst_va != kVjV6GxSetTexCopyDstVa) return false;
    if (r.src_w == 0u || r.src_h == 0u || r.efb_w == 0u || r.efb_h == 0u) return false;
    if ((r.src_w & 3u) != 0u || (r.src_h & 3u) != 0u) return false;
    if (static_cast<uint32_t>(r.src_x) + static_cast<uint32_t>(r.src_w) > static_cast<uint32_t>(r.efb_w)) return false;
    if (static_cast<uint32_t>(r.src_y) + static_cast<uint32_t>(r.src_h) > static_cast<uint32_t>(r.efb_h)) return false;
    return true;
}

float VjV6ToonRampParityVerifier::max_rgba_error(const VjV6RgbaF32& a, const VjV6RgbaF32& b) noexcept {
    const float dr = std::fabs(a.r - b.r);
    const float dg = std::fabs(a.g - b.g);
    const float db = std::fabs(a.b - b.b);
    const float da = std::fabs(a.a - b.a);
    return std::max(std::max(dr, dg), std::max(db, da));
}

VjV6ToonParityReport VjV6ToonRampParityVerifier::verify_all_invariants(
    const VjV6ToonRampInput& toon_in,
    const std::array<float, kVjV6ToonRampWidth>& ramp_lut_u,
    const VjV6RgbaF32& d3d11_toon_sample,
    const VjV6RgbaF32& vulkan_toon_sample,
    const VjV6Env0ReplaceInput& env0_in,
    const VjV6RgbaF32& d3d11_env0_sample,
    const VjV6RgbaF32& vulkan_env0_sample,
    const VjV6Cmode0ZmodeInput& d3d11_cmode,
    const VjV6Cmode0ZmodeInput& vulkan_cmode,
    const VjV6EfbCopyRegion& d3d11_efb,
    const VjV6EfbCopyRegion& vulkan_efb,
    float channel_epsilon
) {
    VjV6ToonParityReport rep{};

    // Invariant 1: GX_TG_SRTG Toon Ramp
    const auto ref_toon = evaluate_toon_ramp_cpu(toon_in, ramp_lut_u);
    const float toon_err = std::max(
        max_rgba_error(ref_toon, d3d11_toon_sample),
        std::max(max_rgba_error(ref_toon, vulkan_toon_sample), max_rgba_error(d3d11_toon_sample, vulkan_toon_sample))
    );
    rep.toon_ramp_srtg.max_channel_error = toon_err;
    rep.toon_ramp_srtg.passed = (toon_err <= channel_epsilon);
    rep.toon_ramp_srtg.detail = rep.toon_ramp_srtg.passed ? "GX_TG_SRTG 64x16 Toon Ramp parity OK" : "Toon Ramp mismatch";

    // Invariant 2: env0 == 0x08FFF8 Replace mode
    const auto ref_env0 = evaluate_env0_replace_cpu(env0_in);
    const float env0_err = std::max(
        max_rgba_error(ref_env0, d3d11_env0_sample),
        std::max(max_rgba_error(ref_env0, vulkan_env0_sample), max_rgba_error(d3d11_env0_sample, vulkan_env0_sample))
    );
    rep.env0_replace_mode.max_channel_error = env0_err;
    rep.env0_replace_mode.passed = (env0_err <= channel_epsilon);
    rep.env0_replace_mode.detail = rep.env0_replace_mode.passed ? "env0 0x08FFF8 Replace parity OK" : "env0 Replace mismatch";

    // Invariant 3: CMODE0 + ZMODE depth-clear quad isolation
    const bool d3d_iso = is_depth_clear_quad_isolated(d3d11_cmode);
    const bool vk_iso = is_depth_clear_quad_isolated(vulkan_cmode);
    rep.cmode0_zmode_isolation.passed = d3d_iso && vk_iso;
    rep.cmode0_zmode_isolation.max_channel_error = rep.cmode0_zmode_isolation.passed ? 0.0f : 1.0f;
    rep.cmode0_zmode_isolation.detail = rep.cmode0_zmode_isolation.passed ? "CMODE0/ZMODE isolation parity OK" : "CMODE0/ZMODE mismatch";

    // Invariant 4: Pre-HUD GXCopyTex EFB bounds
    const bool d3d_efb_ok = validate_pre_hud_efb_copy(d3d11_efb);
    const bool vk_efb_ok = validate_pre_hud_efb_copy(vulkan_efb);
    const bool efb_eq = (d3d11_efb.src_x == vulkan_efb.src_x) && (d3d11_efb.src_y == vulkan_efb.src_y) &&
                        (d3d11_efb.src_w == vulkan_efb.src_w) && (d3d11_efb.src_h == vulkan_efb.src_h);
    rep.pre_hud_efb_copy.passed = d3d_efb_ok && vk_efb_ok && efb_eq;
    rep.pre_hud_efb_copy.max_channel_error = rep.pre_hud_efb_copy.passed ? 0.0f : 1.0f;
    rep.pre_hud_efb_copy.detail = rep.pre_hud_efb_copy.passed ? "Pre-HUD GXCopyTex EFB parity OK" : "EFB copy mismatch";

    rep.overall_max_channel_error = std::max(
        std::max(rep.toon_ramp_srtg.max_channel_error, rep.env0_replace_mode.max_channel_error),
        std::max(rep.cmode0_zmode_isolation.max_channel_error, rep.pre_hud_efb_copy.max_channel_error)
    );
    rep.overall_passed = rep.toon_ramp_srtg.passed && rep.env0_replace_mode.passed &&
                         rep.cmode0_zmode_isolation.passed && rep.pre_hud_efb_copy.passed;
    return rep;
}

} // namespace vj
