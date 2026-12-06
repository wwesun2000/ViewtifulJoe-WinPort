#include "vj_cel_outline_pass.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace vj::gfx {

namespace {

inline float clamp01(float v) noexcept {
    return std::clamp(v, 0.0f, 1.0f);
}

inline float smoothstep_edge(float edge0, float edge1, float x) noexcept {
    if (edge1 <= edge0) {
        return (x >= edge1) ? 1.0f : 0.0f;
    }
    const float t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

inline size_t clamp_coord(int32_t v, uint32_t limit) noexcept {
    if (v < 0) {
        return 0u;
    }
    const uint32_t u = static_cast<uint32_t>(v);
    return (u >= limit) ? static_cast<size_t>(limit - 1u) : static_cast<size_t>(u);
}

} // namespace

CelOutlineKernelParams CelOutlinePass::compute_kernel_params(const CelOutlineConfig& cfg) noexcept {
    CelOutlineKernelParams p{};
    const uint32_t bw    = std::max(1u, cfg.base_width);
    const uint32_t bh    = std::max(1u, cfg.base_height);
    const uint32_t scale = std::clamp(cfg.internal_scale, kMinCelInternalScale, kMaxCelInternalScale);
    const float    thick = std::clamp(cfg.base_thickness_px, 0.25f, 8.0f);

    p.clamped_scale          = scale;
    p.target_width           = bw * scale;
    p.target_height          = bh * scale;
    p.scaled_thickness_px    = thick * static_cast<float>(scale);
    p.normalized_thickness_y = p.scaled_thickness_px / static_cast<float>(p.target_height);
    p.sobel_step_u           = p.scaled_thickness_px / static_cast<float>(p.target_width);
    p.sobel_step_v           = p.scaled_thickness_px / static_cast<float>(p.target_height);
    return p;
}

CelOutlineEvalResult CelOutlinePass::evaluate_buffer(
    const CelOutlineConfig& cfg,
    const CelGBuffer& gbuf
) {
    CelOutlineEvalResult res{};
    if (gbuf.width == 0u || gbuf.height == 0u) {
        return res;
    }
    const size_t total = static_cast<size_t>(gbuf.width) * static_cast<size_t>(gbuf.height);
    if (gbuf.depth.size() != total || gbuf.normals.size() != total || gbuf.color.size() != total) {
        return res;
    }

    res.width  = gbuf.width;
    res.height = gbuf.height;
    res.edge_mask.resize(total, 0.0f);
    res.composited_rgba.resize(total);

    const CelOutlineKernelParams kp = compute_kernel_params(cfg);
    // Use scale-compensated step in pixels relative to actual G-buffer height so test buffers
    // matching any aspect/scale maintain identical fractional outline width.
    const float radius_f = std::max(1.0f, kp.normalized_thickness_y * static_cast<float>(gbuf.height));
    const int32_t step   = std::max(1, static_cast<int32_t>(std::lround(radius_f * 0.5f)));

    auto sample_depth = [&](int32_t x, int32_t y) noexcept -> float {
        const size_t cx = clamp_coord(x, gbuf.width);
        const size_t cy = clamp_coord(y, gbuf.height);
        return gbuf.depth[cy * gbuf.width + cx];
    };

    auto sample_normal = [&](int32_t x, int32_t y) noexcept -> std::array<float, 3> {
        const size_t cx = clamp_coord(x, gbuf.width);
        const size_t cy = clamp_coord(y, gbuf.height);
        return gbuf.normals[cy * gbuf.width + cx];
    };

    uint32_t ink_pixels = 0u;
    const float smooth  = std::max(0.001f, cfg.edge_smoothness);

    for (uint32_t y = 0u; y < gbuf.height; ++y) {
        for (uint32_t x = 0u; x < gbuf.width; ++x) {
            const int32_t ix = static_cast<int32_t>(x);
            const int32_t iy = static_cast<int32_t>(y);

            float depth_edge = 0.0f;
            if (cfg.enable_depth_edge) {
                const float tl = sample_depth(ix - step, iy - step);
                const float tc = sample_depth(ix,        iy - step);
                const float tr = sample_depth(ix + step, iy - step);
                const float ml = sample_depth(ix - step, iy);
                const float mr = sample_depth(ix + step, iy);
                const float bl = sample_depth(ix - step, iy + step);
                const float bc = sample_depth(ix,        iy + step);
                const float br = sample_depth(ix + step, iy + step);

                const float gx = (-tl + tr - 2.0f * ml + 2.0f * mr - bl + br) * 0.25f;
                const float gy = (-tl - 2.0f * tc - tr + bl + 2.0f * bc + br) * 0.25f;
                const float mag = std::sqrt(gx * gx + gy * gy) * cfg.depth_weight;
                depth_edge = smoothstep_edge(cfg.depth_threshold, cfg.depth_threshold + smooth, mag);
            }

            float normal_edge = 0.0f;
            if (cfg.enable_normal_edge) {
                const auto tl = sample_normal(ix - step, iy - step);
                const auto tc = sample_normal(ix,        iy - step);
                const auto tr = sample_normal(ix + step, iy - step);
                const auto ml = sample_normal(ix - step, iy);
                const auto mr = sample_normal(ix + step, iy);
                const auto bl = sample_normal(ix - step, iy + step);
                const auto bc = sample_normal(ix,        iy + step);
                const auto br = sample_normal(ix + step, iy + step);

                float mag_sq = 0.0f;
                for (size_t c = 0u; c < 3u; ++c) {
                    const float gx = (-tl[c] + tr[c] - 2.0f * ml[c] + 2.0f * mr[c] - bl[c] + br[c]) * 0.25f;
                    const float gy = (-tl[c] - 2.0f * tc[c] - tr[c] + bl[c] + 2.0f * bc[c] + br[c]) * 0.25f;
                    mag_sq += gx * gx + gy * gy;
                }
                const float mag = std::sqrt(mag_sq) * cfg.normal_weight;
                normal_edge = smoothstep_edge(cfg.normal_threshold, cfg.normal_threshold + smooth, mag);
            }

            const float edge = clamp01(std::max(depth_edge, normal_edge));
            const size_t idx = static_cast<size_t>(y) * static_cast<size_t>(gbuf.width) + static_cast<size_t>(x);
            res.edge_mask[idx] = edge;
            if (edge >= 0.5f) {
                ++ink_pixels;
            }

            const auto& base = gbuf.color[idx];
            const float blend = edge * clamp01(cfg.ink_color_rgba[3]);
            res.composited_rgba[idx] = {
                clamp01(base[0] + (cfg.ink_color_rgba[0] - base[0]) * blend),
                clamp01(base[1] + (cfg.ink_color_rgba[1] - base[1]) * blend),
                clamp01(base[2] + (cfg.ink_color_rgba[2] - base[2]) * blend),
                clamp01(base[3])
            };
        }
    }

    res.ink_pixel_count    = ink_pixels;
    res.ink_coverage_ratio = static_cast<float>(ink_pixels) / static_cast<float>(total);
    return res;
}

std::string CelOutlinePass::generate_hlsl_ps50(const CelOutlineConfig& cfg) {
    const CelOutlineKernelParams kp = compute_kernel_params(cfg);
    std::ostringstream oss;
    oss << "// Scale-invariant Cel-Shading Sobel Depth+Normal Ink Outline PS_5_0\n";
    oss << "// InternalScale=" << kp.clamped_scale << "x ("
        << kp.target_width << "x" << kp.target_height << "), StepUV=("
        << kp.sobel_step_u << ", " << kp.sobel_step_v << ")\n";
    oss << "cbuffer VjCelOutlineUniforms : register(b0) {\n";
    oss << "    float4 cb_step_uv;     // xy = scale-compensated Sobel step UV, zw = weights\n";
    oss << "    float4 cb_thresholds;  // x = depth_thresh, y = normal_thresh, z = smooth, w = scale\n";
    oss << "    float4 cb_ink_color;\n";
    oss << "};\n\n";
    oss << "Texture2D vj_scene_tex  : register(t0);\n";
    oss << "Texture2D vj_depth_tex  : register(t1);\n";
    oss << "Texture2D vj_normal_tex : register(t2);\n";
    oss << "SamplerState vj_linear_smp : register(s0);\n\n";
    oss << "struct VjCelPsInput {\n";
    oss << "    float4 vj_pos : SV_Position;\n";
    oss << "    float2 vj_uv  : TEXCOORD0;\n";
    oss << "};\n\n";
    oss << "float4 ps_cel_outline(VjCelPsInput vj_in) : SV_Target {\n";
    oss << "    float2 vj_du = float2(cb_step_uv.x * 0.5, 0.0);\n";
    oss << "    float2 vj_dv = float2(0.0, cb_step_uv.y * 0.5);\n";
    oss << "    float4 vj_base = vj_scene_tex.Sample(vj_linear_smp, vj_in.vj_uv);\n";
    oss << "    float vj_edge = 0.0;\n";
    if (cfg.enable_depth_edge) {
        oss << "    {\n";
        oss << "        float vj_tl = vj_depth_tex.Sample(vj_linear_smp, vj_in.vj_uv - vj_du - vj_dv).r;\n";
        oss << "        float vj_tc = vj_depth_tex.Sample(vj_linear_smp, vj_in.vj_uv - vj_dv).r;\n";
        oss << "        float vj_tr = vj_depth_tex.Sample(vj_linear_smp, vj_in.vj_uv + vj_du - vj_dv).r;\n";
        oss << "        float vj_ml = vj_depth_tex.Sample(vj_linear_smp, vj_in.vj_uv - vj_du).r;\n";
        oss << "        float vj_mr = vj_depth_tex.Sample(vj_linear_smp, vj_in.vj_uv + vj_du).r;\n";
        oss << "        float vj_bl = vj_depth_tex.Sample(vj_linear_smp, vj_in.vj_uv - vj_du + vj_dv).r;\n";
        oss << "        float vj_bc = vj_depth_tex.Sample(vj_linear_smp, vj_in.vj_uv + vj_dv).r;\n";
        oss << "        float vj_br = vj_depth_tex.Sample(vj_linear_smp, vj_in.vj_uv + vj_du + vj_dv).r;\n";
        oss << "        float vj_gx = (-vj_tl + vj_tr - 2.0 * vj_ml + 2.0 * vj_mr - vj_bl + vj_br) * 0.25;\n";
        oss << "        float vj_gy = (-vj_tl - 2.0 * vj_tc - vj_tr + vj_bl + 2.0 * vj_bc + vj_br) * 0.25;\n";
        oss << "        float vj_dmag = sqrt(vj_gx * vj_gx + vj_gy * vj_gy) * cb_step_uv.z;\n";
        oss << "        float vj_de = smoothstep(cb_thresholds.x, cb_thresholds.x + cb_thresholds.z, vj_dmag);\n";
        oss << "        vj_edge = max(vj_edge, vj_de);\n";
        oss << "    }\n";
    }
    if (cfg.enable_normal_edge) {
        oss << "    {\n";
        oss << "        float3 vj_ntl = vj_normal_tex.Sample(vj_linear_smp, vj_in.vj_uv - vj_du - vj_dv).xyz;\n";
        oss << "        float3 vj_ntc = vj_normal_tex.Sample(vj_linear_smp, vj_in.vj_uv - vj_dv).xyz;\n";
        oss << "        float3 vj_ntr = vj_normal_tex.Sample(vj_linear_smp, vj_in.vj_uv + vj_du - vj_dv).xyz;\n";
        oss << "        float3 vj_nml = vj_normal_tex.Sample(vj_linear_smp, vj_in.vj_uv - vj_du).xyz;\n";
        oss << "        float3 vj_nmr = vj_normal_tex.Sample(vj_linear_smp, vj_in.vj_uv + vj_du).xyz;\n";
        oss << "        float3 vj_nbl = vj_normal_tex.Sample(vj_linear_smp, vj_in.vj_uv - vj_du + vj_dv).xyz;\n";
        oss << "        float3 vj_nbc = vj_normal_tex.Sample(vj_linear_smp, vj_in.vj_uv + vj_dv).xyz;\n";
        oss << "        float3 vj_nbr = vj_normal_tex.Sample(vj_linear_smp, vj_in.vj_uv + vj_du + vj_dv).xyz;\n";
        oss << "        float3 vj_ngx = (-vj_ntl + vj_ntr - 2.0 * vj_nml + 2.0 * vj_nmr - vj_nbl + vj_nbr) * 0.25;\n";
        oss << "        float3 vj_ngy = (-vj_ntl - 2.0 * vj_ntc - vj_ntr + vj_nbl + 2.0 * vj_nbc + vj_nbr) * 0.25;\n";
        oss << "        float vj_nmag = sqrt(dot(vj_ngx, vj_ngx) + dot(vj_ngy, vj_ngy)) * cb_step_uv.w;\n";
        oss << "        float vj_ne = smoothstep(cb_thresholds.y, cb_thresholds.y + cb_thresholds.z, vj_nmag);\n";
        oss << "        vj_edge = max(vj_edge, vj_ne);\n";
        oss << "    }\n";
    }
    oss << "    float3 vj_final_rgb = lerp(vj_base.rgb, cb_ink_color.rgb, saturate(vj_edge) * cb_ink_color.a);\n";
    oss << "    return float4(vj_final_rgb, vj_base.a);\n";
    oss << "}\n";
    return oss.str();
}

} // namespace vj::gfx
