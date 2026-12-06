#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Cel-Shading Comic Ink Outline Weight
// Compensation (1x..6x) & Adaptive FXAA / MSAA 4x Compositor
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct CelAa* identifiers to coexist cleanly with
// vj_cel_outline_pass.hpp, vj_gfx_postprocess_pipeline.hpp, and vj_config.hpp.
// ============================================================================

#include <array>
#include <cstdint>
#include <vector>

namespace vj::gfx {

inline constexpr uint32_t kCelAaMinScale     = 1u;
inline constexpr uint32_t kCelAaMaxScale     = 6u;
inline constexpr uint32_t kCelAaBaseWidth    = 640u;
inline constexpr uint32_t kCelAaBaseHeight   = 480u;

enum class CelAaMode : uint8_t {
    Off    = 0u,
    Fxaa   = 1u,
    Msaa4x = 2u
};

enum class CelAaStageKind : uint8_t {
    SceneGeometry3D   = 0u,
    MsaaResolve       = 1u,
    SobelComicOutline = 2u,
    FxaaEdgeSmooth    = 3u,
    Hud2DOverlay      = 4u
};

struct CelAaConfig {
    uint32_t  internal_scale     = 2u;    // 1x..6x
    CelAaMode aa_mode            = CelAaMode::Fxaa;
    float     base_ink_px_1x     = 1.25f; // Native 480p comic ink weight
    float     depth_edge_thresh  = 0.012f;
    float     normal_edge_thresh = 0.25f;
    float     ink_opacity        = 1.0f;
    bool      preserve_comic_ink = true;  // Run Sobel outline after MSAA resolve / before HUD
};

// Unified 64-byte push-constant / cbuffer payload shared identically by Vulkan 1.3 and D3D11
struct CelAaPushConstants {
    float    inv_rt_width        = 1.0f / 640.0f;
    float    inv_rt_height       = 1.0f / 480.0f;
    float    ink_thickness_px    = 1.25f;
    float    sobel_step_px       = 1.0f;
    float    depth_threshold     = 0.012f;
    float    normal_threshold    = 0.25f;
    float    fxaa_subpix_quality = 0.75f;
    float    fxaa_edge_threshold = 0.125f;
    float    ink_color_r         = 0.0f;
    float    ink_color_g         = 0.0f;
    float    ink_color_b         = 0.0f;
    float    ink_opacity         = 1.0f;
    uint32_t scale_factor        = 1u;
    uint32_t aa_mode_id          = 0u;
    uint32_t msaa_sample_count   = 1u;
    uint32_t parity_magic        = 0x564A4341u; // "VJCA"
};

static_assert(sizeof(CelAaPushConstants) == 64u, "CelAaPushConstants must be 64 bytes for Vulkan/D3D11 parity");

struct CelAaRenderPlan {
    uint32_t                    rt_width          = 640u;
    uint32_t                    rt_height         = 480u;
    uint32_t                    msaa_samples      = 1u;
    CelAaPushConstants          vk_push_constants{};
    CelAaPushConstants          d3d11_cbuffer{};
    std::vector<CelAaStageKind> stage_order{};
    bool                        backend_parity_ok = true;
};

class VjCelAaCompositor {
public:
    VjCelAaCompositor() noexcept = default;

    void configure(const CelAaConfig& cfg) noexcept;
    [[nodiscard]] const CelAaConfig& config() const noexcept { return cfg_; }

    [[nodiscard]] static uint32_t clamp_scale(uint32_t scale) noexcept;
    [[nodiscard]] static float compute_compensated_ink_px(float base_ink_1x, uint32_t scale) noexcept;
    [[nodiscard]] static float compute_stabilized_depth_thresh(float base_thresh, uint32_t scale) noexcept;

    [[nodiscard]] CelAaRenderPlan build_render_plan() const;

    // CPU reference Sobel gradient magnitude evaluator over a 3x3 luminance/depth patch.
    [[nodiscard]] static float evaluate_sobel_3x3(const std::array<float, 9u>& patch) noexcept;

private:
    CelAaConfig cfg_{};
};

} // namespace vj::gfx
