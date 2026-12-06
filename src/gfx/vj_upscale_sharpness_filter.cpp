#include "vj_upscale_sharpness_filter.hpp"

#include <algorithm>
#include <cmath>

namespace vj::gfx {

VjUpscaleSharpnessFilter::VjUpscaleSharpnessFilter(const SharpRcasConfig& cfg) noexcept {
    set_config(cfg);
}

void VjUpscaleSharpnessFilter::set_config(const SharpRcasConfig& cfg) noexcept {
    cfg_                       = cfg;
    cfg_.strength              = std::clamp<float>(cfg.strength, 0.0f, 1.0f);
    cfg_.upscale_factor        = std::clamp<uint32_t>(cfg.upscale_factor, kMinUpscaleFactor, kMaxUpscaleFactor);
    cfg_.ink_protect_threshold = std::clamp<float>(cfg.ink_protect_threshold, 0.0f, 0.5f);
}

float VjUpscaleSharpnessFilter::compute_luma(float r, float g, float b) noexcept {
    return 0.299f * r + 0.587f * g + 0.114f * b;
}

float VjUpscaleSharpnessFilter::effective_lobe_weight(float strength, uint32_t upscale_factor) noexcept {
    // Gently scale negative RCAS lobe for higher upscale factors to prevent ringing on cel lines
    const float scale_atten = 1.0f / (1.0f + 0.08f * static_cast<float>(upscale_factor - 1u));
    return -0.20f * std::clamp<float>(strength, 0.0f, 1.0f) * scale_atten;
}

SharpRcasGpuUbo VjUpscaleSharpnessFilter::pack_gpu_ubo(uint32_t width, uint32_t height) const noexcept {
    SharpRcasGpuUbo ubo{};
    ubo.strength              = cfg_.strength;
    ubo.rcas_lobe_weight      = cfg_.enabled ? effective_lobe_weight(cfg_.strength, cfg_.upscale_factor) : 0.0f;
    ubo.inv_width             = (width > 0u) ? (1.0f / static_cast<float>(width)) : 0.0f;
    ubo.inv_height            = (height > 0u) ? (1.0f / static_cast<float>(height)) : 0.0f;
    ubo.ink_protect_threshold = cfg_.ink_protect_threshold;
    ubo.upscale_factor        = cfg_.upscale_factor;
    ubo.halo_clamp_enable     = cfg_.halo_clamp_enable ? 1u : 0u;
    ubo.enabled               = cfg_.enabled ? 1u : 0u;
    return ubo;
}

bool VjUpscaleSharpnessFilter::apply_rgba8(
    uint32_t width,
    uint32_t height,
    std::span<const uint8_t> src_rgba8,
    std::vector<uint8_t>& dst_rgba8,
    SharpRcasFilterStats* out_stats
) const {
    if (width == 0u || height == 0u) {
        return false;
    }
    const size_t expected = static_cast<size_t>(width) * static_cast<size_t>(height) * 4u;
    if (src_rgba8.size() < expected) {
        return false;
    }

    dst_rgba8.assign(src_rgba8.begin(), src_rgba8.begin() + static_cast<std::ptrdiff_t>(expected));
    SharpRcasFilterStats st{};
    st.pixels_processed = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);

    if (!cfg_.enabled || cfg_.strength <= 0.0f) {
        if (out_stats != nullptr) {
            *out_stats = st;
        }
        return true;
    }

    const float base_w = effective_lobe_weight(cfg_.strength, cfg_.upscale_factor);

    auto load_px = [&](uint32_t x, uint32_t y, float out_rgb[3]) noexcept {
        const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
        out_rgb[0] = static_cast<float>(src_rgba8[idx + 0u]) / 255.0f;
        out_rgb[1] = static_cast<float>(src_rgba8[idx + 1u]) / 255.0f;
        out_rgb[2] = static_cast<float>(src_rgba8[idx + 2u]) / 255.0f;
    };

    for (uint32_t y = 0u; y < height; ++y) {
        const uint32_t ym1 = (y > 0u) ? (y - 1u) : 0u;
        const uint32_t yp1 = (y + 1u < height) ? (y + 1u) : (height - 1u);
        for (uint32_t x = 0u; x < width; ++x) {
            const uint32_t xm1 = (x > 0u) ? (x - 1u) : 0u;
            const uint32_t xp1 = (x + 1u < width) ? (x + 1u) : (width - 1u);

            float c[3], n[3], s[3], w[3], e[3];
            load_px(x, y, c);
            load_px(x, ym1, n);
            load_px(x, yp1, s);
            load_px(xm1, y, w);
            load_px(xp1, y, e);

            const float center_luma = compute_luma(c[0], c[1], c[2]);
            float lobe = base_w;
            if (center_luma < cfg_.ink_protect_threshold) {
                lobe *= 0.25f; // Preserve crisp comic ink outlines without halo lift
                st.ink_pixels_protected += 1ull;
            }

            const float denom = 1.0f + 4.0f * lobe;
            const size_t out_idx = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;

            for (int ch = 0; ch < 3; ++ch) {
                const float lo = std::min<float>({c[ch], n[ch], s[ch], w[ch], e[ch]});
                const float hi = std::max<float>({c[ch], n[ch], s[ch], w[ch], e[ch]});
                float val = (c[ch] + lobe * (n[ch] + s[ch] + w[ch] + e[ch])) / denom;
                if (cfg_.halo_clamp_enable) {
                    const float clamped = std::clamp<float>(val, lo, hi);
                    if (std::fabs(clamped - val) > 1e-5f) {
                        st.halo_clamps_applied += 1ull;
                    }
                    val = clamped;
                }
                val = std::clamp<float>(val, 0.0f, 1.0f);
                dst_rgba8[out_idx + static_cast<size_t>(ch)] = static_cast<uint8_t>(std::lround(val * 255.0f));
            }
        }
    }

    if (out_stats != nullptr) {
        *out_stats = st;
    }
    return true;
}

} // namespace vj::gfx
