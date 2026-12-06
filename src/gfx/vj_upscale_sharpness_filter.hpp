#pragma once

// ============================================================================
// Viewtiful Joe WinPort — RCAS Contrast-Adaptive Comic Line Crispness
// & 1x..6x Upscale Sharpness Filter (CPU Reference + 32-Byte GPU UBO)
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct SharpRcas* identifiers to coexist cleanly with
// vj_cel_aa_compositor.hpp and vj_config.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::gfx {

struct SharpRcasConfig {
    bool     enabled               = true;
    float    strength              = 0.5f;  // Clamped to [0.0 .. 1.0]
    uint32_t upscale_factor        = 2u;    // Clamped to [1 .. 6]
    float    ink_protect_threshold = 0.14f; // Protects dark comic ink outlines
    bool     halo_clamp_enable     = true;  // Clamps output to local 5-tap [lo, hi]
};

struct SharpRcasGpuUbo {
    float    strength              = 0.5f;
    float    rcas_lobe_weight      = -0.10f;
    float    inv_width             = 1.0f / 1280.0f;
    float    inv_height            = 1.0f / 720.0f;
    float    ink_protect_threshold = 0.14f;
    uint32_t upscale_factor        = 2u;
    uint32_t halo_clamp_enable     = 1u;
    uint32_t enabled               = 1u;
};

static_assert(sizeof(SharpRcasGpuUbo) == 32u, "SharpRcasGpuUbo must be 32-byte std140/cbuffer aligned");

struct SharpRcasFilterStats {
    uint64_t pixels_processed     = 0ull;
    uint64_t ink_pixels_protected = 0ull;
    uint64_t halo_clamps_applied  = 0ull;
};

class VjUpscaleSharpnessFilter {
public:
    static constexpr uint32_t kMinUpscaleFactor = 1u;
    static constexpr uint32_t kMaxUpscaleFactor = 6u;

    explicit VjUpscaleSharpnessFilter(const SharpRcasConfig& cfg = SharpRcasConfig{}) noexcept;

    void set_config(const SharpRcasConfig& cfg) noexcept;
    [[nodiscard]] const SharpRcasConfig& config() const noexcept { return cfg_; }

    // Packs a deterministic 32-byte GPU constant buffer (UBO) for D3D11/Vulkan shaders.
    [[nodiscard]] SharpRcasGpuUbo pack_gpu_ubo(uint32_t width, uint32_t height) const noexcept;

    // Applies contrast-adaptive RCAS sharpening to an RGBA8 framebuffer (CPU reference).
    bool apply_rgba8(
        uint32_t width,
        uint32_t height,
        std::span<const uint8_t> src_rgba8,
        std::vector<uint8_t>& dst_rgba8,
        SharpRcasFilterStats* out_stats = nullptr
    ) const;

private:
    static float compute_luma(float r, float g, float b) noexcept;
    static float effective_lobe_weight(float strength, uint32_t upscale_factor) noexcept;

    SharpRcasConfig cfg_{};
};

} // namespace vj::gfx
