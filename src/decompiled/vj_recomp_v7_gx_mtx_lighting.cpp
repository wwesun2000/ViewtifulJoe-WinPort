#include "vj_recomp_v7_gx_mtx_lighting.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

void vj_v7_mtx_perspective(VjV7Mtx44& m, float fovy_deg, float aspect, float z_near, float z_far) noexcept {
    m = {};
    const float rad = fovy_deg * 0.5f * 0.017453292519943295f;
    const float cot = 1.0f / std::tan(rad);
    const float inv_dz = 1.0f / (z_far - z_near);
    m[0][0] = cot / aspect;
    m[1][1] = cot;
    m[2][2] = -z_near * inv_dz;
    m[2][3] = -(z_far * z_near) * inv_dz;
    m[3][2] = -1.0f;
}

void vj_v7_mtx_ortho(VjV7Mtx44& m, float top, float bottom, float left, float right, float z_near, float z_far) noexcept {
    m = {};
    const float inv_dx = 1.0f / (right - left);
    const float inv_dy = 1.0f / (top - bottom);
    const float inv_dz = 1.0f / (z_far - z_near);
    m[0][0] = 2.0f * inv_dx;
    m[0][3] = -(right + left) * inv_dx;
    m[1][1] = 2.0f * inv_dy;
    m[1][3] = -(top + bottom) * inv_dy;
    m[2][2] = -1.0f * inv_dz;
    m[2][3] = -z_far * inv_dz;
    m[3][3] = 1.0f;
}

void vj_v7_mtx_concat(const VjV7Mtx34& a, const VjV7Mtx34& b, VjV7Mtx34& out_ab) noexcept {
    VjV7Mtx34 tmp{};
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 3u; ++c) {
            tmp[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
        }
        tmp[r][3] = a[r][0] * b[0][3] + a[r][1] * b[1][3] + a[r][2] * b[2][3] + a[r][3];
    }
    out_ab = tmp;
}

bool vj_v7_mtx_inverse(const VjV7Mtx34& s, VjV7Mtx34& out_inv) noexcept {
    const float c00 = s[1][1] * s[2][2] - s[1][2] * s[2][1];
    const float c01 = s[1][2] * s[2][0] - s[1][0] * s[2][2];
    const float c02 = s[1][0] * s[2][1] - s[1][1] * s[2][0];
    const float det = s[0][0] * c00 + s[0][1] * c01 + s[0][2] * c02;
    if (std::fabs(det) < 1e-8f) {
        return false;
    }
    const float inv_det = 1.0f / det;
    VjV7Mtx34 r{};
    r[0][0] = c00 * inv_det;
    r[0][1] = (s[0][2] * s[2][1] - s[0][1] * s[2][2]) * inv_det;
    r[0][2] = (s[0][1] * s[1][2] - s[0][2] * s[1][1]) * inv_det;
    r[1][0] = c01 * inv_det;
    r[1][1] = (s[0][0] * s[2][2] - s[0][2] * s[2][0]) * inv_det;
    r[1][2] = (s[0][2] * s[1][0] - s[0][0] * s[1][2]) * inv_det;
    r[2][0] = c02 * inv_det;
    r[2][1] = (s[0][1] * s[2][0] - s[0][0] * s[2][1]) * inv_det;
    r[2][2] = (s[0][0] * s[1][1] - s[0][1] * s[1][0]) * inv_det;

    for (size_t row = 0u; row < 3u; ++row) {
        r[row][3] = -(r[row][0] * s[0][3] + r[row][1] * s[1][3] + r[row][2] * s[2][3]);
    }
    out_inv = r;
    return true;
}

bool vj_v7_gx_load_pos_mtx_imm(VjV7GxMtxLightingState& st, const VjV7Mtx34& mtx, uint32_t slot_idx) noexcept {
    if (slot_idx >= kVjV7GxMaxPosMtxSlots) {
        return false;
    }
    st.pos_mtx_slots[slot_idx] = mtx;
    return true;
}

VjV7ToonRampCoords vj_v7_xf_compute_toon_ramp_srtg(
    const std::array<VjV7XfLight, kVjV7XfMaxLights>& lights,
    const VjV7Vec3& world_normal,
    float ambient,
    float ramp_v
) noexcept {
    const float nlen = std::sqrt(world_normal[0] * world_normal[0] +
                                 world_normal[1] * world_normal[1] +
                                 world_normal[2] * world_normal[2]);
    VjV7Vec3 n = world_normal;
    if (nlen > 1e-6f) {
        n[0] /= nlen; n[1] /= nlen; n[2] /= nlen;
    }
    float diff = ambient;
    for (const auto& l : lights) {
        if (!l.enabled) continue;
        const float llen = std::sqrt(l.dir[0] * l.dir[0] + l.dir[1] * l.dir[1] + l.dir[2] * l.dir[2]);
        if (llen <= 1e-6f) continue;
        const float dot = (n[0] * l.dir[0] + n[1] * l.dir[1] + n[2] * l.dir[2]) / llen;
        if (dot > 0.0f) {
            diff += dot * l.intensity;
        }
    }
    VjV7ToonRampCoords out{};
    out.diffuse_sum = diff;
    out.srtg_u = std::clamp(diff, 0.0f, 1.0f);
    out.srtg_v = std::clamp(ramp_v, 0.0f, 1.0f);
    return out;
}

} // namespace vj::decompiled
