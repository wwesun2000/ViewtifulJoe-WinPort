#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::gfx {

inline constexpr uint32_t kMinCelInternalScale = 1u;
inline constexpr uint32_t kMaxCelInternalScale = 6u;

struct CelOutlineConfig {
    uint32_t             base_width        = 640u;
    uint32_t             base_height       = 480u;
    uint32_t             internal_scale    = 1u;   // Clamped to [1, 6]
    float                base_thickness_px = 1.5f; // Desired outline width in native 480p pixels
    float                depth_threshold   = 0.04f;
    float                normal_threshold  = 0.35f;
    float                depth_weight      = 1.0f;
    float                normal_weight     = 0.85f;
    float                edge_smoothness   = 0.12f;
    bool                 enable_depth_edge = true;
    bool                 enable_normal_edge = true;
    std::array<float, 4> ink_color_rgba{ 0.04f, 0.03f, 0.05f, 1.0f };
};

struct CelOutlineKernelParams {
    uint32_t target_width           = 640u;
    uint32_t target_height          = 480u;
    uint32_t clamped_scale          = 1u;
    float    scaled_thickness_px    = 1.5f;
    float    normalized_thickness_y = 1.5f / 480.0f;
    float    sobel_step_u           = 1.5f / 640.0f;
    float    sobel_step_v           = 1.5f / 480.0f;
};

struct CelGBuffer {
    uint32_t                             width  = 0u;
    uint32_t                             height = 0u;
    std::vector<float>                   depth{};   // Linearized depth in [0, 1]
    std::vector<std::array<float, 3>>    normals{}; // View-space unit normals
    std::vector<std::array<float, 4>>    color{};   // Base cel-shaded RGBA
};

struct CelOutlineEvalResult {
    uint32_t                          width              = 0u;
    uint32_t                          height             = 0u;
    std::vector<float>                edge_mask{};       // Soft edge strength [0, 1]
    std::vector<std::array<float, 4>> composited_rgba{}; // Scene blended with comic ink
    uint32_t                          ink_pixel_count    = 0u;
    float                             ink_coverage_ratio = 0.0f;
};

class CelOutlinePass {
public:
    // Computes scale-compensated Sobel step parameters so outline thickness stays invariant from 1x (480p) to 6x (2880p).
    [[nodiscard]] static CelOutlineKernelParams compute_kernel_params(const CelOutlineConfig& cfg) noexcept;

    // CPU reference 3x3 Sobel depth + normal comic ink evaluator for deterministic verification.
    [[nodiscard]] static CelOutlineEvalResult evaluate_buffer(
        const CelOutlineConfig& cfg,
        const CelGBuffer& gbuf
    );

    // Generates keyword-safe HLSL PS_5_0 shader implementing scale-compensated Sobel depth/normal ink outlines.
    [[nodiscard]] static std::string generate_hlsl_ps50(const CelOutlineConfig& cfg);
};

} // namespace vj::gfx
