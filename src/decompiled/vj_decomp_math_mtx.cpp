#include "vj_decomp_math_mtx.hpp"

#include <cmath>

namespace vj::decompiled {

// ============================================================================
// Vector Operations
// ============================================================================

Vec3 PSVECAdd(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 PSVECSubtract(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 PSVECScale(const Vec3& src, float scale) noexcept {
    return Vec3{src.x * scale, src.y * scale, src.z * scale};
}

float PSVECDotProduct(const Vec3& a, const Vec3& b) noexcept {
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}

Vec3 PSVECCrossProduct(const Vec3& a, const Vec3& b) noexcept {
    return Vec3{
        (a.y * b.z) - (a.z * b.y),
        (a.z * b.x) - (a.x * b.z),
        (a.x * b.y) - (a.y * b.x)
    };
}

float PSVECSquareMag(const Vec3& v) noexcept {
    return PSVECDotProduct(v, v);
}

float PSVECMag(const Vec3& v) noexcept {
    return std::sqrt(PSVECSquareMag(v));
}

Vec3 PSVECNormalize(const Vec3& src) noexcept {
    const float mag = PSVECMag(src);
    if (mag <= 1e-12f) {
        return Vec3{0.0f, 0.0f, 0.0f};
    }
    const float inv = 1.0f / mag;
    return PSVECScale(src, inv);
}

// ============================================================================
// 3x4 Matrix Operations
// ============================================================================

void PSMTXIdentity(Mtx34& m) noexcept {
    m[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    m[1] = {0.0f, 1.0f, 0.0f, 0.0f};
    m[2] = {0.0f, 0.0f, 1.0f, 0.0f};
}

void PSMTXCopy(const Mtx34& src, Mtx34& dst) noexcept {
    dst = src;
}

void PSMTXConcat(const Mtx34& a, const Mtx34& b, Mtx34& ab) noexcept {
    Mtx34 tmp{};
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 3u; ++c) {
            tmp[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
        }
        tmp[r][3] = a[r][0] * b[0][3] + a[r][1] * b[1][3] + a[r][2] * b[2][3] + a[r][3];
    }
    ab = tmp;
}

uint32_t PSMTXInverse(const Mtx34& src, Mtx34& inv) noexcept {
    const float m00 = src[0][0], m01 = src[0][1], m02 = src[0][2], m03 = src[0][3];
    const float m10 = src[1][0], m11 = src[1][1], m12 = src[1][2], m13 = src[1][3];
    const float m20 = src[2][0], m21 = src[2][1], m22 = src[2][2], m23 = src[2][3];

    const float c00 = m11 * m22 - m12 * m21;
    const float c01 = m12 * m20 - m10 * m22;
    const float c02 = m10 * m21 - m11 * m20;

    const float det = m00 * c00 + m01 * c01 + m02 * c02;
    if (std::fabs(det) <= 1e-12f) {
        return 0u;
    }

    const float inv_det = 1.0f / det;
    Mtx34 tmp{};
    tmp[0][0] = c00 * inv_det;
    tmp[0][1] = (m02 * m21 - m01 * m22) * inv_det;
    tmp[0][2] = (m01 * m12 - m02 * m11) * inv_det;

    tmp[1][0] = c01 * inv_det;
    tmp[1][1] = (m00 * m22 - m02 * m20) * inv_det;
    tmp[1][2] = (m02 * m10 - m00 * m12) * inv_det;

    tmp[2][0] = c02 * inv_det;
    tmp[2][1] = (m01 * m20 - m00 * m21) * inv_det;
    tmp[2][2] = (m00 * m11 - m01 * m10) * inv_det;

    tmp[0][3] = -(tmp[0][0] * m03 + tmp[0][1] * m13 + tmp[0][2] * m23);
    tmp[1][3] = -(tmp[1][0] * m03 + tmp[1][1] * m13 + tmp[1][2] * m23);
    tmp[2][3] = -(tmp[2][0] * m03 + tmp[2][1] * m13 + tmp[2][2] * m23);

    inv = tmp;
    return 1u;
}

void PSMTXTrans(Mtx34& m, float tx, float ty, float tz) noexcept {
    PSMTXIdentity(m);
    m[0][3] = tx;
    m[1][3] = ty;
    m[2][3] = tz;
}

void PSMTXScale(Mtx34& m, float sx, float sy, float sz) noexcept {
    PSMTXIdentity(m);
    m[0][0] = sx;
    m[1][1] = sy;
    m[2][2] = sz;
}

void PSMTXRotRad(Mtx34& m, char axis, float rad) noexcept {
    const float s = std::sin(rad);
    const float c = std::cos(rad);
    PSMTXIdentity(m);
    if (axis == 'x' || axis == 'X') {
        m[1][1] = c;
        m[1][2] = -s;
        m[2][1] = s;
        m[2][2] = c;
    } else if (axis == 'y' || axis == 'Y') {
        m[0][0] = c;
        m[0][2] = s;
        m[2][0] = -s;
        m[2][2] = c;
    } else if (axis == 'z' || axis == 'Z') {
        m[0][0] = c;
        m[0][1] = -s;
        m[1][0] = s;
        m[1][1] = c;
    }
}

void PSMTXQuat(Mtx34& m, const Quat& q) noexcept {
    const Quat nq = C_QUATNormalize(q);
    const float xx = nq.x * nq.x;
    const float yy = nq.y * nq.y;
    const float zz = nq.z * nq.z;
    const float xy = nq.x * nq.y;
    const float xz = nq.x * nq.z;
    const float yz = nq.y * nq.z;
    const float wx = nq.w * nq.x;
    const float wy = nq.w * nq.y;
    const float wz = nq.w * nq.z;

    m[0] = {1.0f - 2.0f * (yy + zz), 2.0f * (xy - wz),        2.0f * (xz + wy),        0.0f};
    m[1] = {2.0f * (xy + wz),        1.0f - 2.0f * (xx + zz), 2.0f * (yz - wx),        0.0f};
    m[2] = {2.0f * (xz - wy),        2.0f * (yz + wx),        1.0f - 2.0f * (xx + yy), 0.0f};
}

Vec3 PSMTXMultVec(const Mtx34& m, const Vec3& src) noexcept {
    return Vec3{
        m[0][0] * src.x + m[0][1] * src.y + m[0][2] * src.z + m[0][3],
        m[1][0] * src.x + m[1][1] * src.y + m[1][2] * src.z + m[1][3],
        m[2][0] * src.x + m[2][1] * src.y + m[2][2] * src.z + m[2][3]
    };
}

void C_MTXLookAt(Mtx34& m, const Vec3& cam_pos, const Vec3& cam_up, const Vec3& target) noexcept {
    const Vec3 v_look = PSVECNormalize(PSVECSubtract(cam_pos, target));
    const Vec3 v_right = PSVECNormalize(PSVECCrossProduct(cam_up, v_look));
    const Vec3 v_up = PSVECCrossProduct(v_look, v_right);

    m[0] = {v_right.x, v_right.y, v_right.z, -PSVECDotProduct(cam_pos, v_right)};
    m[1] = {v_up.x,    v_up.y,    v_up.z,    -PSVECDotProduct(cam_pos, v_up)};
    m[2] = {v_look.x,  v_look.y,  v_look.z,  -PSVECDotProduct(cam_pos, v_look)};
}

// ============================================================================
// 4x4 Projection Matrix & Widescreen Aspect Scaler
// ============================================================================

void C_MTXPerspective(
    Mtx44& m,
    float fov_y_deg,
    float aspect,
    float near_z,
    float far_z
) noexcept {
    m = {};
    const float half_rad = (fov_y_deg * 0.5f) * kDegToRad;
    const float tan_half = std::tan(half_rad);
    const float cot = (std::fabs(tan_half) > 1e-12f) ? (1.0f / tan_half) : 1.0f;
    const float safe_aspect = (std::fabs(aspect) > 1e-12f) ? aspect : kAspect4x3;
    const float dz = far_z - near_z;
    const float inv_dz = (std::fabs(dz) > 1e-12f) ? (1.0f / dz) : 1.0f;

    m[0][0] = cot / safe_aspect;
    m[1][1] = cot;
    m[2][2] = -near_z * inv_dz;
    m[2][3] = -(far_z * near_z) * inv_dz;
    m[3][2] = -1.0f;
    m[3][3] = 0.0f;
}

void C_MTXOrtho(
    Mtx44& m,
    float top,
    float bottom,
    float left,
    float right,
    float near_z,
    float far_z
) noexcept {
    m = {};
    const float dx = right - left;
    const float dy = top - bottom;
    const float dz = far_z - near_z;
    const float inv_dx = (std::fabs(dx) > 1e-12f) ? (1.0f / dx) : 1.0f;
    const float inv_dy = (std::fabs(dy) > 1e-12f) ? (1.0f / dy) : 1.0f;
    const float inv_dz = (std::fabs(dz) > 1e-12f) ? (1.0f / dz) : 1.0f;

    m[0][0] = 2.0f * inv_dx;
    m[0][3] = -(right + left) * inv_dx;
    m[1][1] = 2.0f * inv_dy;
    m[1][3] = -(top + bottom) * inv_dy;
    m[2][2] = -1.0f * inv_dz;
    m[2][3] = -far_z * inv_dz;
    m[3][3] = 1.0f;
}

Vec4 MTX44MultVec3(const Mtx44& m, const Vec3& v) noexcept {
    return Vec4{
        m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3],
        m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3],
        m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3],
        m[3][0] * v.x + m[3][1] * v.y + m[3][2] * v.z + m[3][3]
    };
}

bool is_perspective_mtx44(const Mtx44& m) noexcept {
    return (std::fabs(m[3][2]) > 1e-6f) && (std::fabs(m[3][3]) < 1e-6f);
}

bool widen_perspective_43_to_aspect(
    Mtx44& m,
    float target_aspect,
    float base_aspect
) noexcept {
    if (!is_perspective_mtx44(m) || target_aspect <= 1e-6f || base_aspect <= 1e-6f) {
        return false;
    }
    const float scale_x = base_aspect / target_aspect;
    m[0][0] *= scale_x;
    m[0][2] *= scale_x;
    return true;
}

// ============================================================================
// Quaternion Operations
// ============================================================================

Quat C_QUATNormalize(const Quat& q) noexcept {
    const float mag = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (mag <= 1e-12f) {
        return Quat{0.0f, 0.0f, 0.0f, 1.0f};
    }
    const float inv = 1.0f / mag;
    return Quat{q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

Quat C_QUATMultiply(const Quat& p, const Quat& q) noexcept {
    return Quat{
        p.w * q.x + p.x * q.w + p.y * q.z - p.z * q.y,
        p.w * q.y - p.x * q.z + p.y * q.w + p.z * q.x,
        p.w * q.z + p.x * q.y - p.y * q.x + p.z * q.w,
        p.w * q.w - p.x * q.x - p.y * q.y - p.z * q.z
    };
}

Quat C_QUATSlerp(const Quat& p, const Quat& q, float t) noexcept {
    const Quat np = C_QUATNormalize(p);
    Quat nq = C_QUATNormalize(q);
    float dot = np.x * nq.x + np.y * nq.y + np.z * nq.z + np.w * nq.w;
    if (dot < 0.0f) {
        dot = -dot;
        nq.x = -nq.x;
        nq.y = -nq.y;
        nq.z = -nq.z;
        nq.w = -nq.w;
    }
    if (dot > 0.9995f) {
        return C_QUATNormalize(Quat{
            np.x + t * (nq.x - np.x),
            np.y + t * (nq.y - np.y),
            np.z + t * (nq.z - np.z),
            np.w + t * (nq.w - np.w)
        });
    }
    const float theta = std::acos(dot);
    const float sin_t = std::sin(theta);
    const float w0 = std::sin((1.0f - t) * theta) / sin_t;
    const float w1 = std::sin(t * theta) / sin_t;
    return C_QUATNormalize(Quat{
        w0 * np.x + w1 * nq.x,
        w0 * np.y + w1 * nq.y,
        w0 * np.z + w1 * nq.z,
        w0 * np.w + w1 * nq.w
    });
}

} // namespace vj::decompiled
