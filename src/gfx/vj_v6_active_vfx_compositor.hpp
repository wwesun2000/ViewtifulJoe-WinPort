#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

// Verified GVFJ08 g_sys+0xAB8 VFX active bitmask flags
inline constexpr uint32_t kVjV6VfxBitSlow         = 0x00000001u;
inline constexpr uint32_t kVjV6VfxBitMachSpeed    = 0x00000002u;
inline constexpr uint32_t kVjV6VfxBitZoomIn       = 0x00000004u;
inline constexpr uint32_t kVjV6VfxBitForestLive   = 0x00008000u;
inline constexpr uint32_t kVjV6VfxBitFreePractice = 0x00200200u;

enum class VjV6VfxBackend : uint8_t {
    Vulkan13 = 0u,
    Direct3D11 = 1u
};

enum class VjV6VfxPriorityMode : uint8_t {
    None = 0u,
    SlowOnly = 1u,
    MachOnly = 2u,
    ZoomOnly = 3u,
    SlowPlusZoom = 4u,
    MachPlusZoom = 5u
};

// GPU constant buffer layout: 6 x float4 = 96 bytes, 16-byte aligned, zero C4324 padding.
struct alignas(16) VjV6ActiveVfxUniforms {
    // Row 0: Slow sepia tint RGB + slow blend weight [0..1]
    float slow_sepia_rgb_weight[4] = {1.06f, 0.89f, 0.62f, 0.0f};
    // Row 1: film_strip_height_norm, film_grain_intensity, grain_seed, target_aspect
    float slow_film_params[4] = {0.0f, 0.0f, 0.0f, 16.0f / 9.0f};
    // Row 2: Mach Speed 4-tap red-hot afterimage decay weights
    float mach_trail_weights[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    // Row 3: mach_weight, speedline_radial_stretch, center_u, center_v
    float mach_speedline_params[4] = {0.0f, 0.0f, 0.5f, 0.5f};
    // Row 4: zoom_weight, iris_radius, vignette_feather, circular_aspect_x
    float zoom_spotlight_params[4] = {0.0f, 1.0f, 0.15f, 16.0f / 9.0f};
    // Row 5: combined_flags_mask, active_priority_mode, frame_time_sec, pillar_seam_guard
    float meta_params[4] = {0.0f, 0.0f, 0.0f, 1.0f};
};

static_assert(sizeof(VjV6ActiveVfxUniforms) == 96u, "VjV6ActiveVfxUniforms must be 96 bytes (6x float4)");
static_assert(alignof(VjV6ActiveVfxUniforms) == 16u, "VjV6ActiveVfxUniforms must be 16-byte aligned");

struct VjV6VfxViewportScissor {
    float vp_x = 0.0f;
    float vp_y = 0.0f;
    float vp_w = 1920.0f;
    float vp_h = 1080.0f;
    uint32_t scissor_x = 0u;
    uint32_t scissor_y = 0u;
    uint32_t scissor_w = 1920u;
    uint32_t scissor_h = 1080u;
    bool covers_full_widescreen = true;
};

struct VjV6ActiveVfxConfig {
    bool shadow_mode = true;
    uint32_t render_width = 1920u;
    uint32_t render_height = 1080u;
    float blend_rate_per_sec = 8.0f;
    float slow_strip_height_norm = 0.095f;
    float slow_grain_max_intensity = 0.24f;
    float zoom_iris_target_radius = 0.42f;
    float zoom_feather = 0.14f;
};

struct VjV6ActiveVfxFrameOutput {
    bool shadow_mode_active = true;
    VjV6VfxBackend backend = VjV6VfxBackend::Vulkan13;
    VjV6VfxPriorityMode priority_mode = VjV6VfxPriorityMode::None;
    uint8_t uniform_alignment_padding[13]{};
    VjV6ActiveVfxUniforms uniforms{};
    VjV6VfxViewportScissor viewport_scissor{};
    uint8_t trailing_alignment_padding[12]{};
};

struct VjV6VfxUniformParityResult {
    bool parity_passed = true;
    float max_abs_diff = 0.0f;
    std::string summary;
};

class VjV6ActiveVfxCompositor {
public:
    explicit VjV6ActiveVfxCompositor(const VjV6ActiveVfxConfig& config = VjV6ActiveVfxConfig{}) noexcept;

    [[nodiscard]] const VjV6ActiveVfxConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_mode; }
    void configure(const VjV6ActiveVfxConfig& config) noexcept;
    void reset() noexcept;

    [[nodiscard]] static VjV6VfxPriorityMode resolve_priority_mode(uint32_t vfx_bitmask) noexcept;

    // Advances smooth frame-delta VFX blending and synthesizes GPU-ready uniforms + full-width viewport/scissor.
    [[nodiscard]] VjV6ActiveVfxFrameOutput synthesize_frame(
        uint32_t vfx_bitmask,
        float dt_seconds,
        uint64_t frame_index,
        VjV6VfxBackend backend = VjV6VfxBackend::Vulkan13
    ) noexcept;

    [[nodiscard]] static VjV6VfxUniformParityResult compare_vulkan_d3d11(
        const VjV6ActiveVfxFrameOutput& vulkan_out,
        const VjV6ActiveVfxFrameOutput& d3d11_out,
        float epsilon = 1e-6f
    );

private:
    static float approach(float current, float target, float max_delta) noexcept;

    VjV6ActiveVfxConfig config_{};
    float slow_weight_ = 0.0f;
    float mach_weight_ = 0.0f;
    float zoom_weight_ = 0.0f;
    float elapsed_time_ = 0.0f;
};

} // namespace vj
