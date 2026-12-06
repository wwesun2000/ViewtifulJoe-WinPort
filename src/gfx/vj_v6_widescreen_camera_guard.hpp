#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

inline constexpr float kVjV6NativeAspect4x3 = 4.0f / 3.0f;
inline constexpr float kVjV6Aspect16x9 = 16.0f / 9.0f;
inline constexpr float kVjV6Aspect21x9 = 21.0f / 9.0f;

enum class VjV6MatrixLayout : uint8_t {
    RowMajor = 0u,
    ColumnMajor = 1u
};

enum class VjV6CameraProjectionKind : uint8_t {
    Unknown = 0u,
    Perspective = 1u,
    Orthographic = 2u
};

struct VjV6WidescreenCameraConfig {
    // Default Read-Only Shadow Mode: computes patched projection copy without mutating caller buffer
    // unless shadow_mode == false AND apply_in_place == true.
    bool shadow_mode = true;
    bool apply_in_place = false;
    float native_aspect = kVjV6NativeAspect4x3;
    float target_aspect = kVjV6Aspect16x9;
    float cull_margin_padding = 1.05f;
    VjV6MatrixLayout layout = VjV6MatrixLayout::RowMajor;
};

struct VjV6CameraGuardResult {
    VjV6CameraProjectionKind detected_kind = VjV6CameraProjectionKind::Unknown;
    bool shadow_mode_active = true;
    bool mutated_in_place = false;
    bool is_2d_hud_preserved = false;
    float hor_plus_scale = 1.0f;
    float vertical_fov_deg = 0.0f;
    float horizontal_fov_deg = 0.0f;
    float frustum_cull_margin_factor = 1.0f;
    std::array<float, 16> patched_matrix{};
};

struct VjV6CameraParityCheck {
    bool parity_passed = true;
    bool y_flip_verified = true;
    float max_abs_error = 0.0f;
    float vulkan_m00 = 0.0f;
    float d3d11_m00 = 0.0f;
    float vulkan_m11 = 0.0f;
    float d3d11_m11 = 0.0f;
    std::string summary;
};

class VjV6WidescreenCameraGuard {
public:
    explicit VjV6WidescreenCameraGuard(const VjV6WidescreenCameraConfig& config = VjV6WidescreenCameraConfig{}) noexcept;

    [[nodiscard]] const VjV6WidescreenCameraConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_mode; }
    void configure(const VjV6WidescreenCameraConfig& config) noexcept;

    [[nodiscard]] static VjV6CameraProjectionKind classify_matrix(
        const float mtx[16],
        VjV6MatrixLayout layout = VjV6MatrixLayout::RowMajor
    ) noexcept;

    [[nodiscard]] static float compute_hor_plus_scale(
        float native_aspect,
        float target_aspect
    ) noexcept;

    [[nodiscard]] static float compute_cull_margin_factor(
        float native_aspect,
        float target_aspect,
        float padding = 1.05f
    ) noexcept;

    [[nodiscard]] static float extract_vertical_fov_deg(
        const float mtx[16],
        VjV6MatrixLayout layout = VjV6MatrixLayout::RowMajor
    ) noexcept;

    // Evaluates a 4x4 projection matrix (16 floats). Enforces Rule 3:
    // 3D perspective frustums expand horizontally (Hor+); 2D ortho HUD/FMV stays centered 4:3.
    [[nodiscard]] VjV6CameraGuardResult evaluate_projection(
        float* caller_mtx,
        uint32_t hint_proj_type = 0u
    ) const noexcept;

    // Builds reference D3D11 ([0,1] Z, Y-up) and Vulkan 1.3 ([0,1] Z, Y-flipped) perspective matrices.
    [[nodiscard]] static std::array<float, 16> build_d3d11_perspective(
        float fovy_deg,
        float aspect,
        float z_near,
        float z_far
    ) noexcept;

    [[nodiscard]] static std::array<float, 16> build_vulkan_perspective(
        float fovy_deg,
        float aspect,
        float z_near,
        float z_far
    ) noexcept;

    // Compares Vulkan 1.3 (Y-flipped clip [0,1]) vs D3D11 ([0,1]) projection matrices for aspect parity.
    [[nodiscard]] static VjV6CameraParityCheck verify_vulkan_d3d11_parity(
        const std::array<float, 16>& vulkan_mtx,
        const std::array<float, 16>& d3d11_mtx,
        float epsilon = 1e-6f
    );

private:
    VjV6WidescreenCameraConfig config_{};
};

} // namespace vj
