#include "vj_v6_widescreen_camera_guard.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace vj {

namespace {

constexpr float kPi = 3.14159265358979323846f;

inline float elem(const float m[16], size_t row, size_t col, VjV6MatrixLayout layout) noexcept {
    return (layout == VjV6MatrixLayout::RowMajor) ? m[row * 4u + col] : m[col * 4u + row];
}

inline void set_elem(float m[16], size_t row, size_t col, VjV6MatrixLayout layout, float v) noexcept {
    if (layout == VjV6MatrixLayout::RowMajor) {
        m[row * 4u + col] = v;
    } else {
        m[col * 4u + row] = v;
    }
}

} // namespace

VjV6WidescreenCameraGuard::VjV6WidescreenCameraGuard(const VjV6WidescreenCameraConfig& config) noexcept
    : config_(config) {
    configure(config);
}

void VjV6WidescreenCameraGuard::configure(const VjV6WidescreenCameraConfig& config) noexcept {
    config_ = config;
    if (!std::isfinite(config_.native_aspect) || config_.native_aspect < 0.5f) {
        config_.native_aspect = kVjV6NativeAspect4x3;
    }
    if (!std::isfinite(config_.target_aspect) || config_.target_aspect < 1.0f) {
        config_.target_aspect = kVjV6NativeAspect4x3;
    }
    if (!std::isfinite(config_.cull_margin_padding) || config_.cull_margin_padding < 1.0f) {
        config_.cull_margin_padding = 1.0f;
    }
}

VjV6CameraProjectionKind VjV6WidescreenCameraGuard::classify_matrix(
    const float mtx[16],
    VjV6MatrixLayout layout
) noexcept {
    if (mtx == nullptr) {
        return VjV6CameraProjectionKind::Unknown;
    }
    const float m00 = elem(mtx, 0u, 0u, layout);
    const float m11 = elem(mtx, 1u, 1u, layout);
    const float m32 = elem(mtx, 3u, 2u, layout);
    const float m33 = elem(mtx, 3u, 3u, layout);

    if (!std::isfinite(m00) || !std::isfinite(m11) || std::fabs(m00) < 1e-6f || std::fabs(m11) < 1e-6f) {
        return VjV6CameraProjectionKind::Unknown;
    }
    if (std::fabs(m32) > 1e-5f && std::fabs(m33) < 1e-5f) {
        return VjV6CameraProjectionKind::Perspective;
    }
    if (std::fabs(m32) < 1e-5f && std::fabs(m33 - 1.0f) < 1e-4f) {
        return VjV6CameraProjectionKind::Orthographic;
    }
    return VjV6CameraProjectionKind::Unknown;
}

float VjV6WidescreenCameraGuard::compute_hor_plus_scale(
    float native_aspect,
    float target_aspect
) noexcept {
    if (!std::isfinite(native_aspect) || native_aspect <= 0.0f ||
        !std::isfinite(target_aspect) || target_aspect < 1.0f) {
        return 1.0f;
    }
    return native_aspect / target_aspect;
}

float VjV6WidescreenCameraGuard::compute_cull_margin_factor(
    float native_aspect,
    float target_aspect,
    float padding
) noexcept {
    if (!std::isfinite(native_aspect) || native_aspect <= 0.0f ||
        !std::isfinite(target_aspect) || target_aspect < 1.0f) {
        return 1.0f;
    }
    const float safe_pad = (std::isfinite(padding) && padding >= 1.0f) ? padding : 1.0f;
    const float ratio = target_aspect / native_aspect;
    return std::max(1.0f, ratio * safe_pad);
}

float VjV6WidescreenCameraGuard::extract_vertical_fov_deg(
    const float mtx[16],
    VjV6MatrixLayout layout
) noexcept {
    if (mtx == nullptr) {
        return 0.0f;
    }
    const float m11 = std::fabs(elem(mtx, 1u, 1u, layout));
    if (!std::isfinite(m11) || m11 < 1e-6f) {
        return 0.0f;
    }
    const float fovy_rad = 2.0f * std::atan(1.0f / m11);
    return fovy_rad * (180.0f / kPi);
}

VjV6CameraGuardResult VjV6WidescreenCameraGuard::evaluate_projection(
    float* caller_mtx,
    uint32_t hint_proj_type
) const noexcept {
    VjV6CameraGuardResult res{};
    res.shadow_mode_active = config_.shadow_mode;
    if (caller_mtx == nullptr) {
        return res;
    }
    for (size_t i = 0u; i < 16u; ++i) {
        res.patched_matrix[i] = caller_mtx[i];
    }

    VjV6CameraProjectionKind kind = classify_matrix(caller_mtx, config_.layout);
    if (hint_proj_type == 1u) {
        kind = VjV6CameraProjectionKind::Orthographic;
    }
    res.detected_kind = kind;

    if (kind != VjV6CameraProjectionKind::Perspective) {
        // Rule 3: 2D HUD / FMV stays strictly centered 4:3 with zero horizontal stretching.
        res.is_2d_hud_preserved = true;
        res.hor_plus_scale = 1.0f;
        res.frustum_cull_margin_factor = 1.0f;
        return res;
    }

    const float scale = compute_hor_plus_scale(config_.native_aspect, config_.target_aspect);
    res.hor_plus_scale = scale;
    res.frustum_cull_margin_factor = compute_cull_margin_factor(
        config_.native_aspect,
        config_.target_aspect,
        config_.cull_margin_padding
    );

    const float orig_m00 = elem(caller_mtx, 0u, 0u, config_.layout);
    const float patched_m00 = orig_m00 * scale;
    set_elem(res.patched_matrix.data(), 0u, 0u, config_.layout, patched_m00);

    res.vertical_fov_deg = extract_vertical_fov_deg(res.patched_matrix.data(), config_.layout);
    const float abs_m00 = std::fabs(patched_m00);
    if (abs_m00 > 1e-6f) {
        res.horizontal_fov_deg = 2.0f * std::atan(1.0f / abs_m00) * (180.0f / kPi);
    }

    if (!config_.shadow_mode && config_.apply_in_place) {
        set_elem(caller_mtx, 0u, 0u, config_.layout, patched_m00);
        res.mutated_in_place = true;
    }
    return res;
}

std::array<float, 16> VjV6WidescreenCameraGuard::build_d3d11_perspective(
    float fovy_deg,
    float aspect,
    float z_near,
    float z_far
) noexcept {
    std::array<float, 16> m{};
    const float rad = fovy_deg * (kPi / 180.0f);
    const float f = 1.0f / std::tan(rad * 0.5f);
    const float safe_aspect = std::max(0.1f, aspect);
    const float denom = std::max(1e-5f, z_near - z_far);
    // Row-major RH perspective mapping Z to [0, 1]
    m[0]  = f / safe_aspect;
    m[5]  = f;
    m[10] = z_far / denom;
    m[11] = (z_far * z_near) / denom;
    m[14] = -1.0f;
    m[15] = 0.0f;
    return m;
}

std::array<float, 16> VjV6WidescreenCameraGuard::build_vulkan_perspective(
    float fovy_deg,
    float aspect,
    float z_near,
    float z_far
) noexcept {
    auto m = build_d3d11_perspective(fovy_deg, aspect, z_near, z_far);
    // Vulkan 1.3 clip-space Y is inverted relative to D3D11 while preserving [0, 1] Z.
    m[5] = -m[5];
    return m;
}

VjV6CameraParityCheck VjV6WidescreenCameraGuard::verify_vulkan_d3d11_parity(
    const std::array<float, 16>& vulkan_mtx,
    const std::array<float, 16>& d3d11_mtx,
    float epsilon
) {
    VjV6CameraParityCheck chk{};
    chk.vulkan_m00 = vulkan_mtx[0];
    chk.d3d11_m00 = d3d11_mtx[0];
    chk.vulkan_m11 = vulkan_mtx[5];
    chk.d3d11_m11 = d3d11_mtx[5];

    float max_err = 0.0f;
    for (size_t i = 0u; i < 16u; ++i) {
        const float expected_vk = (i == 5u) ? -d3d11_mtx[i] : d3d11_mtx[i];
        const float err = std::fabs(vulkan_mtx[i] - expected_vk);
        if (err > max_err) {
            max_err = err;
        }
    }
    chk.max_abs_error = max_err;
    chk.y_flip_verified = (std::fabs(chk.vulkan_m11 + chk.d3d11_m11) <= epsilon) && (std::fabs(chk.d3d11_m11) > 1e-6f);
    chk.parity_passed = (max_err <= epsilon) && chk.y_flip_verified;

    std::ostringstream os;
    os << (chk.parity_passed ? "PASS" : "FAIL")
       << " max_abs_error=" << chk.max_abs_error
       << " vk_m00=" << chk.vulkan_m00
       << " d3d_m00=" << chk.d3d11_m00;
    chk.summary = os.str();
    return chk;
}

} // namespace vj
