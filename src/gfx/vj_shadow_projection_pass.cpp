#include "vj_shadow_projection_pass.hpp"

#include <cmath>

namespace vj::gfx {

namespace {

constexpr float kPi = 3.14159265358979323846f;

} // namespace

void VjShadowProjectionPass::reset() noexcept {
    stats_ = {};
}

bool VjShadowProjectionPass::is_valid_aspect(float aspect) noexcept {
    return std::isfinite(aspect) && aspect > 0.05f && aspect < 20.0f;
}

ShadowProjMtx3x4 VjShadowProjectionPass::build_light_perspective(
    const ShadowProjFrustum& frustum,
    float camera_aspect
) noexcept {
    ShadowProjMtx3x4 out{};
    if (!std::isfinite(frustum.fovy_deg) || frustum.fovy_deg <= 1.0f || frustum.fovy_deg >= 179.0f ||
        !is_valid_aspect(frustum.base_aspect) || !is_valid_aspect(camera_aspect)) {
        stats_.rejected_degenerate += 1ull;
        return out;
    }

    // World-space character shadows & spotlights must stay locked to base_aspect
    // so widening the camera from 4:3 -> 16:9 -> 21:9 never stretches or drifts shadows.
    const float effective_aspect =
        (frustum.kind == ShadowProjKind::ScreenSpaceOverlay) ? camera_aspect : frustum.base_aspect;

    const float half_rad = (frustum.fovy_deg * 0.5f) * (kPi / 180.0f);
    const float cot      = 1.0f / std::tan(half_rad);

    out.m[0u]  = (cot / effective_aspect) * frustum.scale_s;
    out.m[1u]  = 0.0f;
    out.m[2u]  = -frustum.trans_s;
    out.m[3u]  = 0.0f;

    out.m[4u]  = 0.0f;
    out.m[5u]  = cot * frustum.scale_t;
    out.m[6u]  = -frustum.trans_t;
    out.m[7u]  = 0.0f;

    out.m[8u]  = 0.0f;
    out.m[9u]  = 0.0f;
    out.m[10u] = -1.0f;
    out.m[11u] = 0.0f;

    stats_.matrices_built += 1ull;
    if (frustum.kind == ShadowProjKind::ScreenSpaceOverlay) {
        stats_.screen_space_passed += 1ull;
    } else if (std::fabs(camera_aspect - frustum.base_aspect) > 1e-4f) {
        stats_.matrices_compensated += 1ull;
    }
    return out;
}

ShadowProjMtx3x4 VjShadowProjectionPass::guard_widened_matrix(
    const ShadowProjMtx3x4& widened_mtx,
    ShadowProjKind kind,
    float base_aspect,
    float target_aspect
) noexcept {
    if (!is_valid_aspect(base_aspect) || !is_valid_aspect(target_aspect)) {
        stats_.rejected_degenerate += 1ull;
        return widened_mtx;
    }

    ShadowProjMtx3x4 out = widened_mtx;
    if (kind == ShadowProjKind::ScreenSpaceOverlay) {
        stats_.screen_space_passed += 1ull;
        return out;
    }

    // Undo horizontal aspect expansion (target_aspect / base_aspect) on row 0 column 0
    const float ratio = target_aspect / base_aspect;
    out.m[0u] *= ratio;
    stats_.matrices_compensated += 1ull;
    return out;
}

ShadowProjUvSample VjShadowProjectionPass::project_point_uv(
    const ShadowProjMtx3x4& mtx,
    float x,
    float y,
    float z
) noexcept {
    const float q = mtx.m[8u] * x + mtx.m[9u] * y + mtx.m[10u] * z + mtx.m[11u];
    if (!std::isfinite(q) || std::fabs(q) < 1e-6f) {
        return ShadowProjUvSample{0.0f, 0.0f, false};
    }
    const float s = mtx.m[0u] * x + mtx.m[1u] * y + mtx.m[2u] * z + mtx.m[3u];
    const float t = mtx.m[4u] * x + mtx.m[5u] * y + mtx.m[6u] * z + mtx.m[7u];
    const float u = s / q;
    const float v = t / q;
    if (!std::isfinite(u) || !std::isfinite(v)) {
        return ShadowProjUvSample{0.0f, 0.0f, false};
    }
    return ShadowProjUvSample{u, v, true};
}

bool VjShadowProjectionPass::uv_within_parity(
    const ShadowProjUvSample& a,
    const ShadowProjUvSample& b,
    float epsilon
) noexcept {
    if (!a.valid || !b.valid) {
        return false;
    }
    return (std::fabs(a.u - b.u) <= epsilon) && (std::fabs(a.v - b.v) <= epsilon);
}

} // namespace vj::gfx
