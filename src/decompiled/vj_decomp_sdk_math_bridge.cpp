#include "vj_decomp_sdk_math_bridge.hpp"

#include <bit>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kPiF = 3.14159265358979323846f;

void write_be_f32(uint8_t* dst, float val) noexcept {
    const uint32_t bits = std::bit_cast<uint32_t>(val);
    dst[0] = static_cast<uint8_t>((bits >> 24u) & 0xFFu);
    dst[1] = static_cast<uint8_t>((bits >> 16u) & 0xFFu);
    dst[2] = static_cast<uint8_t>((bits >> 8u) & 0xFFu);
    dst[3] = static_cast<uint8_t>(bits & 0xFFu);
}

float read_be_f32(const uint8_t* src) noexcept {
    const uint32_t bits = (static_cast<uint32_t>(src[0]) << 24u) |
                          (static_cast<uint32_t>(src[1]) << 16u) |
                          (static_cast<uint32_t>(src[2]) << 8u)  |
                          static_cast<uint32_t>(src[3]);
    return std::bit_cast<float>(bits);
}

} // namespace

SdkMathMtx34 SdkMathMtx34::identity() noexcept {
    SdkMathMtx34 r{};
    r.m[0][0] = 1.0f;
    r.m[1][1] = 1.0f;
    r.m[2][2] = 1.0f;
    return r;
}

SdkMathMtx44 SdkMathMtx44::identity() noexcept {
    SdkMathMtx44 r{};
    r.m[0][0] = 1.0f;
    r.m[1][1] = 1.0f;
    r.m[2][2] = 1.0f;
    r.m[3][3] = 1.0f;
    return r;
}

SdkMathMtx44 VjDecompSdkMathBridge::c_mtx_perspective(
    float fovy_deg,
    float aspect,
    float z_near,
    float z_far
) noexcept {
    SdkMathMtx44 r{};
    const float half_rad = (fovy_deg * 0.5f) * (kPiF / 180.0f);
    const float tan_half = std::tan(half_rad);
    if (std::fabs(tan_half) < 1e-7f || std::fabs(aspect) < 1e-7f || std::fabs(z_far - z_near) < 1e-7f) {
        return SdkMathMtx44::identity();
    }
    const float cot = 1.0f / tan_half;
    const float inv_depth = 1.0f / (z_far - z_near);

    r.m[0][0] = cot / aspect;
    r.m[1][1] = cot;
    r.m[2][2] = -z_near * inv_depth;
    r.m[2][3] = -(z_far * z_near) * inv_depth;
    r.m[3][2] = -1.0f;
    return r;
}

SdkMathMtx34 VjDecompSdkMathBridge::c_mtx_light_perspective(
    float fovy_deg,
    float aspect,
    float scale_s,
    float scale_t,
    float trans_s,
    float trans_t
) noexcept {
    SdkMathMtx34 r{};
    const float half_rad = (fovy_deg * 0.5f) * (kPiF / 180.0f);
    const float tan_half = std::tan(half_rad);
    if (std::fabs(tan_half) < 1e-7f || std::fabs(aspect) < 1e-7f) {
        return SdkMathMtx34::identity();
    }
    const float cot = 1.0f / tan_half;

    // Dolphin SDK C_MTXLightPerspective mapping eye-space -> projective (S, T, Q)
    r.m[0][0] = (cot / aspect) * scale_s;
    r.m[0][2] = -trans_s;
    r.m[1][1] = cot * scale_t;
    r.m[1][2] = -trans_t;
    r.m[2][2] = -1.0f;
    return r;
}

SdkMathMtx44 VjDecompSdkMathBridge::c_mtx_ortho(
    float top,
    float bottom,
    float left,
    float right,
    float z_near,
    float z_far
) noexcept {
    SdkMathMtx44 r{};
    const float dx = right - left;
    const float dy = top - bottom;
    const float dz = z_far - z_near;
    if (std::fabs(dx) < 1e-7f || std::fabs(dy) < 1e-7f || std::fabs(dz) < 1e-7f) {
        return SdkMathMtx44::identity();
    }

    r.m[0][0] = 2.0f / dx;
    r.m[0][3] = -(right + left) / dx;
    r.m[1][1] = 2.0f / dy;
    r.m[1][3] = -(top + bottom) / dy;
    r.m[2][2] = -1.0f / dz;
    r.m[2][3] = -z_far / dz;
    r.m[3][3] = 1.0f;
    return r;
}

SdkMathMtx34 VjDecompSdkMathBridge::c_mtx_look_at(
    const SdkMathVec3& cam_pos,
    const SdkMathVec3& cam_up,
    const SdkMathVec3& target
) noexcept {
    const SdkMathVec3 look  = ps_vec_normalize(ps_vec_subtract(cam_pos, target));
    const SdkMathVec3 right = ps_vec_normalize(ps_vec_cross_product(cam_up, look));
    const SdkMathVec3 up    = ps_vec_cross_product(look, right);

    SdkMathMtx34 r{};
    r.m[0][0] = right.x; r.m[0][1] = right.y; r.m[0][2] = right.z; r.m[0][3] = -ps_vec_dot_product(right, cam_pos);
    r.m[1][0] = up.x;    r.m[1][1] = up.y;    r.m[1][2] = up.z;    r.m[1][3] = -ps_vec_dot_product(up, cam_pos);
    r.m[2][0] = look.x;  r.m[2][1] = look.y;  r.m[2][2] = look.z;  r.m[2][3] = -ps_vec_dot_product(look, cam_pos);
    return r;
}

SdkMathMtx34 VjDecompSdkMathBridge::ps_mtx_concat(
    const SdkMathMtx34& a,
    const SdkMathMtx34& b
) noexcept {
    SdkMathMtx34 out{};
    for (size_t row = 0u; row < 3u; ++row) {
        for (size_t col = 0u; col < 3u; ++col) {
            out.m[row][col] = a.m[row][0] * b.m[0][col] +
                              a.m[row][1] * b.m[1][col] +
                              a.m[row][2] * b.m[2][col];
        }
        out.m[row][3] = a.m[row][0] * b.m[0][3] +
                        a.m[row][1] * b.m[1][3] +
                        a.m[row][2] * b.m[2][3] +
                        a.m[row][3];
    }
    return out;
}

bool VjDecompSdkMathBridge::ps_mtx_inverse(const SdkMathMtx34& s, SdkMathMtx34& out_inv) noexcept {
    const float det =
        s.m[0][0] * (s.m[1][1] * s.m[2][2] - s.m[1][2] * s.m[2][1]) -
        s.m[0][1] * (s.m[1][0] * s.m[2][2] - s.m[1][2] * s.m[2][0]) +
        s.m[0][2] * (s.m[1][0] * s.m[2][1] - s.m[1][1] * s.m[2][0]);

    if (std::fabs(det) < 1e-7f) {
        return false;
    }

    const float inv_det = 1.0f / det;
    SdkMathMtx34 inv{};
    inv.m[0][0] =  (s.m[1][1] * s.m[2][2] - s.m[1][2] * s.m[2][1]) * inv_det;
    inv.m[0][1] = -(s.m[0][1] * s.m[2][2] - s.m[0][2] * s.m[2][1]) * inv_det;
    inv.m[0][2] =  (s.m[0][1] * s.m[1][2] - s.m[0][2] * s.m[1][1]) * inv_det;

    inv.m[1][0] = -(s.m[1][0] * s.m[2][2] - s.m[1][2] * s.m[2][0]) * inv_det;
    inv.m[1][1] =  (s.m[0][0] * s.m[2][2] - s.m[0][2] * s.m[2][0]) * inv_det;
    inv.m[1][2] = -(s.m[0][0] * s.m[1][2] - s.m[0][2] * s.m[1][0]) * inv_det;

    inv.m[2][0] =  (s.m[1][0] * s.m[2][1] - s.m[1][1] * s.m[2][0]) * inv_det;
    inv.m[2][1] = -(s.m[0][0] * s.m[2][1] - s.m[0][1] * s.m[2][0]) * inv_det;
    inv.m[2][2] =  (s.m[0][0] * s.m[1][1] - s.m[0][1] * s.m[1][0]) * inv_det;

    inv.m[0][3] = -(inv.m[0][0] * s.m[0][3] + inv.m[0][1] * s.m[1][3] + inv.m[0][2] * s.m[2][3]);
    inv.m[1][3] = -(inv.m[1][0] * s.m[0][3] + inv.m[1][1] * s.m[1][3] + inv.m[1][2] * s.m[2][3]);
    inv.m[2][3] = -(inv.m[2][0] * s.m[0][3] + inv.m[2][1] * s.m[1][3] + inv.m[2][2] * s.m[2][3]);

    out_inv = inv;
    return true;
}

SdkMathVec3 VjDecompSdkMathBridge::ps_vec_add(const SdkMathVec3& a, const SdkMathVec3& b) noexcept {
    return SdkMathVec3{a.x + b.x, a.y + b.y, a.z + b.z};
}

SdkMathVec3 VjDecompSdkMathBridge::ps_vec_subtract(const SdkMathVec3& a, const SdkMathVec3& b) noexcept {
    return SdkMathVec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

SdkMathVec3 VjDecompSdkMathBridge::ps_vec_scale(const SdkMathVec3& src, float scale) noexcept {
    return SdkMathVec3{src.x * scale, src.y * scale, src.z * scale};
}

SdkMathVec3 VjDecompSdkMathBridge::ps_vec_normalize(const SdkMathVec3& src) noexcept {
    const float mag2 = src.x * src.x + src.y * src.y + src.z * src.z;
    if (mag2 < 1e-12f) {
        return SdkMathVec3{};
    }
    const float inv_mag = 1.0f / std::sqrt(mag2);
    return SdkMathVec3{src.x * inv_mag, src.y * inv_mag, src.z * inv_mag};
}

float VjDecompSdkMathBridge::ps_vec_dot_product(const SdkMathVec3& a, const SdkMathVec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

SdkMathVec3 VjDecompSdkMathBridge::ps_vec_cross_product(const SdkMathVec3& a, const SdkMathVec3& b) noexcept {
    return SdkMathVec3{
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

bool VjDecompSdkMathBridge::write_be_mtx34(
    std::span<uint8_t> mem,
    size_t offset,
    const SdkMathMtx34& mtx
) noexcept {
    if (offset > mem.size() || (mem.size() - offset) < kSdkMathMtx34Bytes) {
        return false;
    }
    size_t pos = offset;
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            write_be_f32(&mem[pos], mtx.m[r][c]);
            pos += 4u;
        }
    }
    return true;
}

bool VjDecompSdkMathBridge::read_be_mtx34(
    std::span<const uint8_t> mem,
    size_t offset,
    SdkMathMtx34& out
) noexcept {
    if (offset > mem.size() || (mem.size() - offset) < kSdkMathMtx34Bytes) {
        return false;
    }
    size_t pos = offset;
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            out.m[r][c] = read_be_f32(&mem[pos]);
            pos += 4u;
        }
    }
    return true;
}

bool VjDecompSdkMathBridge::write_be_mtx44(
    std::span<uint8_t> mem,
    size_t offset,
    const SdkMathMtx44& mtx
) noexcept {
    if (offset > mem.size() || (mem.size() - offset) < kSdkMathMtx44Bytes) {
        return false;
    }
    size_t pos = offset;
    for (size_t r = 0u; r < 4u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            write_be_f32(&mem[pos], mtx.m[r][c]);
            pos += 4u;
        }
    }
    return true;
}

bool VjDecompSdkMathBridge::read_be_mtx44(
    std::span<const uint8_t> mem,
    size_t offset,
    SdkMathMtx44& out
) noexcept {
    if (offset > mem.size() || (mem.size() - offset) < kSdkMathMtx44Bytes) {
        return false;
    }
    size_t pos = offset;
    for (size_t r = 0u; r < 4u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            out.m[r][c] = read_be_f32(&mem[pos]);
            pos += 4u;
        }
    }
    return true;
}

} // namespace vj::decompiled
