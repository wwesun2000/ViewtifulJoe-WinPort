#include "decompiled/vj_lift_sdk_mtx_vec_quat.hpp"

#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kPiFloat = 3.14159265358979323846f;

inline bool validate_ctx(void* user_ctx, MtxVecQuatLiftContext*& out_ctx) noexcept {
    if (!user_ctx) return false;
    auto* ctx = static_cast<MtxVecQuatLiftContext*>(user_ctx);
    if (!ctx->cpu || !ctx->mem) return false;
    out_ctx = ctx;
    return true;
}

inline int32_t finish_call(MtxVecQuatLiftContext* ctx, int32_t rc = 0) noexcept {
    if (ctx->stats) ++ctx->stats->total_calls;
    ctx->cpu->pc = ctx->cpu->lr & 0xFFFFFFFCu;
    return rc;
}

struct Vec3f {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Quat4f {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

inline bool read_vec3(const vj::runtime::Memory& mem, uint32_t va, Vec3f& out) noexcept {
    if (!mem.is_valid_range(va, 12u)) return false;
    out.x = mem.read_f32(va + 0u);
    out.y = mem.read_f32(va + 4u);
    out.z = mem.read_f32(va + 8u);
    return true;
}

inline bool write_vec3(vj::runtime::Memory& mem, uint32_t va, const Vec3f& v) {
    if (!mem.is_valid_range(va, 12u)) return false;
    return mem.write_f32(va + 0u, v.x) &&
           mem.write_f32(va + 4u, v.y) &&
           mem.write_f32(va + 8u, v.z);
}

inline bool read_quat(const vj::runtime::Memory& mem, uint32_t va, Quat4f& out) noexcept {
    if (!mem.is_valid_range(va, 16u)) return false;
    out.x = mem.read_f32(va + 0u);
    out.y = mem.read_f32(va + 4u);
    out.z = mem.read_f32(va + 8u);
    out.w = mem.read_f32(va + 12u);
    return true;
}

inline bool write_quat(vj::runtime::Memory& mem, uint32_t va, const Quat4f& q) {
    if (!mem.is_valid_range(va, 16u)) return false;
    return mem.write_f32(va + 0u, q.x) &&
           mem.write_f32(va + 4u, q.y) &&
           mem.write_f32(va + 8u, q.z) &&
           mem.write_f32(va + 12u, q.w);
}

inline Vec3f vec_cross(const Vec3f& a, const Vec3f& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline float vec_dot(const Vec3f& a, const Vec3f& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3f vec_normalize(const Vec3f& v) noexcept {
    const float mag2 = vec_dot(v, v);
    if (mag2 <= 1e-12f) return {0.0f, 0.0f, 0.0f};
    const float inv = 1.0f / std::sqrt(mag2);
    return { v.x * inv, v.y * inv, v.z * inv };
}

// ============================================================================
// mtx.o Handlers
// ============================================================================

int32_t h_PSMTXIdentity(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    const BeMtx34 id = BeMtx34::identity();
    if (!id.write_to(*ctx->mem, ctx->cpu->r[3])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_PSMTXConcat(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    BeMtx34 a{};
    BeMtx34 b{};
    if (!BeMtx34::read_from(*ctx->mem, ctx->cpu->r[3], a) ||
        !BeMtx34::read_from(*ctx->mem, ctx->cpu->r[4], b)) {
        return finish_call(ctx, -2);
    }
    BeMtx34 ab{};
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 3u; ++c) {
            ab.m[r][c] = a.m[r][0] * b.m[0][c] +
                         a.m[r][1] * b.m[1][c] +
                         a.m[r][2] * b.m[2][c];
        }
        ab.m[r][3] = a.m[r][0] * b.m[0][3] +
                     a.m[r][1] * b.m[1][3] +
                     a.m[r][2] * b.m[2][3] +
                     a.m[r][3];
    }
    if (!ab.write_to(*ctx->mem, ctx->cpu->r[5])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_PSMTXTranspose(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    BeMtx34 src{};
    if (!BeMtx34::read_from(*ctx->mem, ctx->cpu->r[3], src)) return finish_call(ctx, -2);
    BeMtx34 dst{};
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 3u; ++c) {
            dst.m[r][c] = src.m[c][r];
        }
        dst.m[r][3] = 0.0f;
    }
    if (!dst.write_to(*ctx->mem, ctx->cpu->r[4])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_PSMTXInverse(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    BeMtx34 s{};
    if (!BeMtx34::read_from(*ctx->mem, ctx->cpu->r[3], s)) {
        ctx->cpu->r[3] = 0u;
        return finish_call(ctx, -2);
    }
    const float det =
        s.m[0][0] * (s.m[1][1] * s.m[2][2] - s.m[1][2] * s.m[2][1]) -
        s.m[0][1] * (s.m[1][0] * s.m[2][2] - s.m[1][2] * s.m[2][0]) +
        s.m[0][2] * (s.m[1][0] * s.m[2][1] - s.m[1][1] * s.m[2][0]);
    if (std::fabs(det) <= 1e-12f) {
        if (ctx->stats) ++ctx->stats->singular_inverts;
        ctx->cpu->r[3] = 0u;
        return finish_call(ctx);
    }
    const float inv_det = 1.0f / det;
    BeMtx34 inv{};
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

    if (!inv.write_to(*ctx->mem, ctx->cpu->r[4])) {
        ctx->cpu->r[3] = 0u;
        return finish_call(ctx, -2);
    }
    ctx->cpu->r[3] = 1u;
    return finish_call(ctx);
}

int32_t h_PSMTXRotTrig(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    const uint32_t dst_va = ctx->cpu->r[3];
    const char axis = static_cast<char>(ctx->cpu->r[4] & 0xFFu);
    const float sin_a = static_cast<float>(ctx->cpu->f[1]);
    const float cos_a = static_cast<float>(ctx->cpu->f[2]);
    BeMtx34 m = BeMtx34::identity();
    if (axis == 'x' || axis == 'X') {
        m.m[1][1] = cos_a;  m.m[1][2] = -sin_a;
        m.m[2][1] = sin_a;  m.m[2][2] = cos_a;
    } else if (axis == 'y' || axis == 'Y') {
        m.m[0][0] = cos_a;  m.m[0][2] = sin_a;
        m.m[2][0] = -sin_a; m.m[2][2] = cos_a;
    } else if (axis == 'z' || axis == 'Z') {
        m.m[0][0] = cos_a;  m.m[0][1] = -sin_a;
        m.m[1][0] = sin_a;  m.m[1][1] = cos_a;
    }
    if (!m.write_to(*ctx->mem, dst_va)) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_PSMTXTrans(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    BeMtx34 m = BeMtx34::identity();
    m.m[0][3] = static_cast<float>(ctx->cpu->f[1]);
    m.m[1][3] = static_cast<float>(ctx->cpu->f[2]);
    m.m[2][3] = static_cast<float>(ctx->cpu->f[3]);
    if (!m.write_to(*ctx->mem, ctx->cpu->r[3])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_PSMTXScale(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    BeMtx34 m{};
    m.m[0][0] = static_cast<float>(ctx->cpu->f[1]);
    m.m[1][1] = static_cast<float>(ctx->cpu->f[2]);
    m.m[2][2] = static_cast<float>(ctx->cpu->f[3]);
    if (!m.write_to(*ctx->mem, ctx->cpu->r[3])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_PSMTXQuat(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    Quat4f q{};
    if (!read_quat(*ctx->mem, ctx->cpu->r[4], q)) return finish_call(ctx, -2);
    const float n2 = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    const float s = (n2 > 1e-12f) ? (2.0f / n2) : 0.0f;
    const float xs = q.x * s, ys = q.y * s, zs = q.z * s;
    const float wx = q.w * xs, wy = q.w * ys, wz = q.w * zs;
    const float xx = q.x * xs, xy = q.x * ys, xz = q.x * zs;
    const float yy = q.y * ys, yz = q.y * zs, zz = q.z * zs;
    BeMtx34 m{};
    m.m[0][0] = 1.0f - (yy + zz); m.m[0][1] = xy - wz;          m.m[0][2] = xz + wy;          m.m[0][3] = 0.0f;
    m.m[1][0] = xy + wz;          m.m[1][1] = 1.0f - (xx + zz); m.m[1][2] = yz - wx;          m.m[1][3] = 0.0f;
    m.m[2][0] = xz - wy;          m.m[2][1] = yz + wx;          m.m[2][2] = 1.0f - (xx + yy); m.m[2][3] = 0.0f;
    if (!m.write_to(*ctx->mem, ctx->cpu->r[3])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_CMTXLookAt(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    Vec3f cam_pos{};
    Vec3f cam_up{};
    Vec3f target{};
    if (!read_vec3(*ctx->mem, ctx->cpu->r[4], cam_pos) ||
        !read_vec3(*ctx->mem, ctx->cpu->r[5], cam_up) ||
        !read_vec3(*ctx->mem, ctx->cpu->r[6], target)) {
        return finish_call(ctx, -2);
    }
    const Vec3f v_look = vec_normalize({ cam_pos.x - target.x, cam_pos.y - target.y, cam_pos.z - target.z });
    const Vec3f v_right = vec_normalize(vec_cross(cam_up, v_look));
    const Vec3f v_up = vec_cross(v_look, v_right);
    BeMtx34 m{};
    m.m[0][0] = v_right.x; m.m[0][1] = v_right.y; m.m[0][2] = v_right.z; m.m[0][3] = -vec_dot(cam_pos, v_right);
    m.m[1][0] = v_up.x;    m.m[1][1] = v_up.y;    m.m[1][2] = v_up.z;    m.m[1][3] = -vec_dot(cam_pos, v_up);
    m.m[2][0] = v_look.x;  m.m[2][1] = v_look.y;  m.m[2][2] = v_look.z;  m.m[2][3] = -vec_dot(cam_pos, v_look);
    if (!m.write_to(*ctx->mem, ctx->cpu->r[3])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_CMTXLightPerspective(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx_calls;
    const float fovy = static_cast<float>(ctx->cpu->f[1]);
    const float aspect = static_cast<float>(ctx->cpu->f[2]);
    const float scale_s = static_cast<float>(ctx->cpu->f[3]);
    const float scale_t = static_cast<float>(ctx->cpu->f[4]);
    const float trans_s = static_cast<float>(ctx->cpu->f[5]);
    const float trans_t = static_cast<float>(ctx->cpu->f[6]);
    const float half_rad = (fovy * 0.5f) * (kPiFloat / 180.0f);
    const float cot = 1.0f / std::tan(half_rad);
    BeMtx34 m{};
    m.m[0][0] = (cot / aspect) * scale_s;
    m.m[0][2] = -trans_s;
    m.m[1][1] = cot * scale_t;
    m.m[1][2] = -trans_t;
    m.m[2][2] = -1.0f;
    if (!m.write_to(*ctx->mem, ctx->cpu->r[3])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

// ============================================================================
// mtxvec.o Handlers
// ============================================================================

int32_t h_PSMTXMultVec(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtxvec_calls;
    BeMtx34 m{};
    Vec3f s{};
    if (!BeMtx34::read_from(*ctx->mem, ctx->cpu->r[3], m) ||
        !read_vec3(*ctx->mem, ctx->cpu->r[4], s)) {
        return finish_call(ctx, -2);
    }
    const Vec3f d{
        m.m[0][0] * s.x + m.m[0][1] * s.y + m.m[0][2] * s.z + m.m[0][3],
        m.m[1][0] * s.x + m.m[1][1] * s.y + m.m[1][2] * s.z + m.m[1][3],
        m.m[2][0] * s.x + m.m[2][1] * s.y + m.m[2][2] * s.z + m.m[2][3]
    };
    if (!write_vec3(*ctx->mem, ctx->cpu->r[5], d)) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_PSMTXMultVecSR(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtxvec_calls;
    BeMtx34 m{};
    Vec3f s{};
    if (!BeMtx34::read_from(*ctx->mem, ctx->cpu->r[3], m) ||
        !read_vec3(*ctx->mem, ctx->cpu->r[4], s)) {
        return finish_call(ctx, -2);
    }
    const Vec3f d{
        m.m[0][0] * s.x + m.m[0][1] * s.y + m.m[0][2] * s.z,
        m.m[1][0] * s.x + m.m[1][1] * s.y + m.m[1][2] * s.z,
        m.m[2][0] * s.x + m.m[2][1] * s.y + m.m[2][2] * s.z
    };
    if (!write_vec3(*ctx->mem, ctx->cpu->r[5], d)) return finish_call(ctx, -2);
    return finish_call(ctx);
}

// ============================================================================
// mtx44.o Handlers
// ============================================================================

int32_t h_CMTXPerspective(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx44_calls;
    const float fovy = static_cast<float>(ctx->cpu->f[1]);
    const float aspect = static_cast<float>(ctx->cpu->f[2]);
    const float z_near = static_cast<float>(ctx->cpu->f[3]);
    const float z_far = static_cast<float>(ctx->cpu->f[4]);
    const float half_rad = (fovy * 0.5f) * (kPiFloat / 180.0f);
    const float cot = 1.0f / std::tan(half_rad);
    const float inv_depth = 1.0f / (z_far - z_near);
    BeMtx44 m{};
    m.m[0][0] = cot / aspect;
    m.m[1][1] = cot;
    m.m[2][2] = -z_near * inv_depth;
    m.m[2][3] = -(z_far * z_near) * inv_depth;
    m.m[3][2] = -1.0f;
    if (!m.write_to(*ctx->mem, ctx->cpu->r[3])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_CMTXOrtho(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->mtx44_calls;
    const float top = static_cast<float>(ctx->cpu->f[1]);
    const float bottom = static_cast<float>(ctx->cpu->f[2]);
    const float left = static_cast<float>(ctx->cpu->f[3]);
    const float right = static_cast<float>(ctx->cpu->f[4]);
    const float z_near = static_cast<float>(ctx->cpu->f[5]);
    const float z_far = static_cast<float>(ctx->cpu->f[6]);
    const float inv_w = 1.0f / (right - left);
    const float inv_h = 1.0f / (top - bottom);
    const float inv_d = 1.0f / (z_far - z_near);
    BeMtx44 m{};
    m.m[0][0] = 2.0f * inv_w;
    m.m[0][3] = -(right + left) * inv_w;
    m.m[1][1] = 2.0f * inv_h;
    m.m[1][3] = -(top + bottom) * inv_h;
    m.m[2][2] = -1.0f * inv_d;
    m.m[2][3] = -z_far * inv_d;
    m.m[3][3] = 1.0f;
    if (!m.write_to(*ctx->mem, ctx->cpu->r[3])) return finish_call(ctx, -2);
    return finish_call(ctx);
}

// ============================================================================
// vec.o Handlers
// ============================================================================

int32_t h_PSVECAdd(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->vec_calls;
    Vec3f a{}, b{};
    if (!read_vec3(*ctx->mem, ctx->cpu->r[3], a) || !read_vec3(*ctx->mem, ctx->cpu->r[4], b)) {
        return finish_call(ctx, -2);
    }
    if (!write_vec3(*ctx->mem, ctx->cpu->r[5], { a.x + b.x, a.y + b.y, a.z + b.z })) {
        return finish_call(ctx, -2);
    }
    return finish_call(ctx);
}

int32_t h_PSVECSubtract(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->vec_calls;
    Vec3f a{}, b{};
    if (!read_vec3(*ctx->mem, ctx->cpu->r[3], a) || !read_vec3(*ctx->mem, ctx->cpu->r[4], b)) {
        return finish_call(ctx, -2);
    }
    if (!write_vec3(*ctx->mem, ctx->cpu->r[5], { a.x - b.x, a.y - b.y, a.z - b.z })) {
        return finish_call(ctx, -2);
    }
    return finish_call(ctx);
}

int32_t h_PSVECScale(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->vec_calls;
    Vec3f src{};
    if (!read_vec3(*ctx->mem, ctx->cpu->r[3], src)) return finish_call(ctx, -2);
    const float sc = static_cast<float>(ctx->cpu->f[1]);
    if (!write_vec3(*ctx->mem, ctx->cpu->r[4], { src.x * sc, src.y * sc, src.z * sc })) {
        return finish_call(ctx, -2);
    }
    return finish_call(ctx);
}

int32_t h_PSVECNormalize(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->vec_calls;
    Vec3f src{};
    if (!read_vec3(*ctx->mem, ctx->cpu->r[3], src)) return finish_call(ctx, -2);
    if (!write_vec3(*ctx->mem, ctx->cpu->r[4], vec_normalize(src))) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_PSVECMag(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->vec_calls;
    Vec3f v{};
    if (!read_vec3(*ctx->mem, ctx->cpu->r[3], v)) return finish_call(ctx, -2);
    const float mag = std::sqrt(vec_dot(v, v));
    ctx->cpu->f[1] = static_cast<double>(mag);
    ctx->cpu->ps0[1] = mag;
    return finish_call(ctx);
}

int32_t h_PSVECDotProduct(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->vec_calls;
    Vec3f a{}, b{};
    if (!read_vec3(*ctx->mem, ctx->cpu->r[3], a) || !read_vec3(*ctx->mem, ctx->cpu->r[4], b)) {
        return finish_call(ctx, -2);
    }
    const float d = vec_dot(a, b);
    ctx->cpu->f[1] = static_cast<double>(d);
    ctx->cpu->ps0[1] = d;
    return finish_call(ctx);
}

int32_t h_PSVECCrossProduct(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->vec_calls;
    Vec3f a{}, b{};
    if (!read_vec3(*ctx->mem, ctx->cpu->r[3], a) || !read_vec3(*ctx->mem, ctx->cpu->r[4], b)) {
        return finish_call(ctx, -2);
    }
    if (!write_vec3(*ctx->mem, ctx->cpu->r[5], vec_cross(a, b))) return finish_call(ctx, -2);
    return finish_call(ctx);
}

// ============================================================================
// quat.o Handlers
// ============================================================================

int32_t h_CQUATMtx(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->quat_calls;
    BeMtx34 m{};
    if (!BeMtx34::read_from(*ctx->mem, ctx->cpu->r[4], m)) return finish_call(ctx, -2);
    Quat4f q{};
    const float trace = m.m[0][0] + m.m[1][1] + m.m[2][2];
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f);
        q.w = s * 0.5f;
        const float inv = 0.5f / s;
        q.x = (m.m[2][1] - m.m[1][2]) * inv;
        q.y = (m.m[0][2] - m.m[2][0]) * inv;
        q.z = (m.m[1][0] - m.m[0][1]) * inv;
    } else if (m.m[0][0] >= m.m[1][1] && m.m[0][0] >= m.m[2][2]) {
        const float s = std::sqrt(1.0f + m.m[0][0] - m.m[1][1] - m.m[2][2]);
        q.x = s * 0.5f;
        const float inv = 0.5f / s;
        q.y = (m.m[0][1] + m.m[1][0]) * inv;
        q.z = (m.m[0][2] + m.m[2][0]) * inv;
        q.w = (m.m[2][1] - m.m[1][2]) * inv;
    } else if (m.m[1][1] >= m.m[2][2]) {
        const float s = std::sqrt(1.0f + m.m[1][1] - m.m[0][0] - m.m[2][2]);
        q.y = s * 0.5f;
        const float inv = 0.5f / s;
        q.x = (m.m[0][1] + m.m[1][0]) * inv;
        q.z = (m.m[1][2] + m.m[2][1]) * inv;
        q.w = (m.m[0][2] - m.m[2][0]) * inv;
    } else {
        const float s = std::sqrt(1.0f + m.m[2][2] - m.m[0][0] - m.m[1][1]);
        q.z = s * 0.5f;
        const float inv = 0.5f / s;
        q.x = (m.m[0][2] + m.m[2][0]) * inv;
        q.y = (m.m[1][2] + m.m[2][1]) * inv;
        q.w = (m.m[1][0] - m.m[0][1]) * inv;
    }
    if (!write_quat(*ctx->mem, ctx->cpu->r[3], q)) return finish_call(ctx, -2);
    return finish_call(ctx);
}

int32_t h_CQUATSlerp(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->quat_calls;
    Quat4f p{}, q{};
    if (!read_quat(*ctx->mem, ctx->cpu->r[3], p) || !read_quat(*ctx->mem, ctx->cpu->r[4], q)) {
        return finish_call(ctx, -2);
    }
    const float t = static_cast<float>(ctx->cpu->f[1]);
    float cos_th = p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w;
    float sign = 1.0f;
    if (cos_th < 0.0f) {
        cos_th = -cos_th;
        sign = -1.0f;
    }
    float s0 = 1.0f - t;
    float s1 = t * sign;
    if ((1.0f - cos_th) > 1e-5f) {
        const float clamped = (cos_th > 1.0f) ? 1.0f : cos_th;
        const float theta = std::acos(clamped);
        const float inv_sin = 1.0f / std::sin(theta);
        s0 = std::sin((1.0f - t) * theta) * inv_sin;
        s1 = std::sin(t * theta) * inv_sin * sign;
    }
    const Quat4f out{
        s0 * p.x + s1 * q.x,
        s0 * p.y + s1 * q.y,
        s0 * p.z + s1 * q.z,
        s0 * p.w + s1 * q.w
    };
    if (!write_quat(*ctx->mem, ctx->cpu->r[5], out)) return finish_call(ctx, -2);
    return finish_call(ctx);
}

// ============================================================================
// psmtx.o Handlers
// ============================================================================

int32_t h_PSMTXReorder(void* user_ctx, uint32_t, uint32_t) noexcept {
    MtxVecQuatLiftContext* ctx = nullptr;
    if (!validate_ctx(user_ctx, ctx)) return -1;
    if (ctx->stats) ++ctx->stats->psmtx_calls;
    BeMtx34 src{};
    if (!BeMtx34::read_from(*ctx->mem, ctx->cpu->r[3], src)) return finish_call(ctx, -2);
    // ROMtx column-major 4x3 layout: 12 BE floats
    const uint32_t dst_va = ctx->cpu->r[4];
    if (!ctx->mem->is_valid_range(dst_va, 48u)) return finish_call(ctx, -2);
    size_t idx = 0u;
    for (size_t c = 0u; c < 4u; ++c) {
        for (size_t r = 0u; r < 3u; ++r) {
            ctx->mem->write_f32(dst_va + static_cast<uint32_t>(idx * 4u), src.m[r][c]);
            ++idx;
        }
    }
    return finish_call(ctx);
}

struct HookBinding {
    uint32_t         ppc_va;
    const char*      unit_name;
    const char*      symbol_name;
    LiftedDispatchFn fn;
};

constexpr HookBinding kBindings[] = {
    { mtx_vec_quat_addrs::kPSMTXIdentity,        "mtx.o",    "PSMTXIdentity",        &h_PSMTXIdentity },
    { mtx_vec_quat_addrs::kPSMTXConcat,          "mtx.o",    "PSMTXConcat",          &h_PSMTXConcat },
    { mtx_vec_quat_addrs::kPSMTXTranspose,       "mtx.o",    "PSMTXTranspose",       &h_PSMTXTranspose },
    { mtx_vec_quat_addrs::kPSMTXInverse,         "mtx.o",    "PSMTXInverse",         &h_PSMTXInverse },
    { mtx_vec_quat_addrs::kPSMTXRotTrig,         "mtx.o",    "PSMTXRotTrig",         &h_PSMTXRotTrig },
    { mtx_vec_quat_addrs::kPSMTXTrans,           "mtx.o",    "PSMTXTrans",           &h_PSMTXTrans },
    { mtx_vec_quat_addrs::kPSMTXScale,           "mtx.o",    "PSMTXScale",           &h_PSMTXScale },
    { mtx_vec_quat_addrs::kPSMTXQuat,            "mtx.o",    "PSMTXQuat",            &h_PSMTXQuat },
    { mtx_vec_quat_addrs::kCMTXLookAt,           "mtx.o",    "C_MTXLookAt",          &h_CMTXLookAt },
    { mtx_vec_quat_addrs::kCMTXLightPerspective, "mtx.o",    "C_MTXLightPerspective",&h_CMTXLightPerspective },
    { mtx_vec_quat_addrs::kPSMTXMultVec,         "mtxvec.o", "PSMTXMultVec",         &h_PSMTXMultVec },
    { mtx_vec_quat_addrs::kPSMTXMultVecSR,       "mtxvec.o", "PSMTXMultVecSR",       &h_PSMTXMultVecSR },
    { mtx_vec_quat_addrs::kCMTXPerspective,      "mtx44.o",  "C_MTXPerspective",     &h_CMTXPerspective },
    { mtx_vec_quat_addrs::kCMTXOrtho,            "mtx44.o",  "C_MTXOrtho",           &h_CMTXOrtho },
    { mtx_vec_quat_addrs::kPSVECAdd,             "vec.o",    "PSVECAdd",             &h_PSVECAdd },
    { mtx_vec_quat_addrs::kPSVECSubtract,        "vec.o",    "PSVECSubtract",        &h_PSVECSubtract },
    { mtx_vec_quat_addrs::kPSVECScale,           "vec.o",    "PSVECScale",           &h_PSVECScale },
    { mtx_vec_quat_addrs::kPSVECNormalize,       "vec.o",    "PSVECNormalize",       &h_PSVECNormalize },
    { mtx_vec_quat_addrs::kPSVECMag,             "vec.o",    "PSVECMag",             &h_PSVECMag },
    { mtx_vec_quat_addrs::kPSVECDotProduct,      "vec.o",    "PSVECDotProduct",      &h_PSVECDotProduct },
    { mtx_vec_quat_addrs::kPSVECCrossProduct,    "vec.o",    "PSVECCrossProduct",    &h_PSVECCrossProduct },
    { mtx_vec_quat_addrs::kCQUATMtx,             "quat.o",   "C_QUATMtx",            &h_CQUATMtx },
    { mtx_vec_quat_addrs::kCQUATSlerp,           "quat.o",   "C_QUATSlerp",          &h_CQUATSlerp },
    { mtx_vec_quat_addrs::kPSMTXReorder,         "psmtx.o",  "PSMTXReorder",         &h_PSMTXReorder },
};

constexpr MtxVecQuatVerifiedSymbolEntry kVerifiedTable[] = {
    { mtx_vec_quat_addrs::kPSMTXIdentity,        "mtx.o",    "PSMTXIdentity" },
    { mtx_vec_quat_addrs::kPSMTXConcat,          "mtx.o",    "PSMTXConcat" },
    { mtx_vec_quat_addrs::kPSMTXTranspose,       "mtx.o",    "PSMTXTranspose" },
    { mtx_vec_quat_addrs::kPSMTXInverse,         "mtx.o",    "PSMTXInverse" },
    { mtx_vec_quat_addrs::kPSMTXRotTrig,         "mtx.o",    "PSMTXRotTrig" },
    { mtx_vec_quat_addrs::kPSMTXTrans,           "mtx.o",    "PSMTXTrans" },
    { mtx_vec_quat_addrs::kPSMTXScale,           "mtx.o",    "PSMTXScale" },
    { mtx_vec_quat_addrs::kPSMTXQuat,            "mtx.o",    "PSMTXQuat" },
    { mtx_vec_quat_addrs::kCMTXLookAt,           "mtx.o",    "C_MTXLookAt" },
    { mtx_vec_quat_addrs::kCMTXLightPerspective, "mtx.o",    "C_MTXLightPerspective" },
    { mtx_vec_quat_addrs::kPSMTXMultVec,         "mtxvec.o", "PSMTXMultVec" },
    { mtx_vec_quat_addrs::kPSMTXMultVecSR,       "mtxvec.o", "PSMTXMultVecSR" },
    { mtx_vec_quat_addrs::kCMTXPerspective,      "mtx44.o",  "C_MTXPerspective" },
    { mtx_vec_quat_addrs::kCMTXOrtho,            "mtx44.o",  "C_MTXOrtho" },
    { mtx_vec_quat_addrs::kPSVECAdd,             "vec.o",    "PSVECAdd" },
    { mtx_vec_quat_addrs::kPSVECSubtract,        "vec.o",    "PSVECSubtract" },
    { mtx_vec_quat_addrs::kPSVECScale,           "vec.o",    "PSVECScale" },
    { mtx_vec_quat_addrs::kPSVECNormalize,       "vec.o",    "PSVECNormalize" },
    { mtx_vec_quat_addrs::kPSVECMag,             "vec.o",    "PSVECMag" },
    { mtx_vec_quat_addrs::kPSVECDotProduct,      "vec.o",    "PSVECDotProduct" },
    { mtx_vec_quat_addrs::kPSVECCrossProduct,    "vec.o",    "PSVECCrossProduct" },
    { mtx_vec_quat_addrs::kCQUATMtx,             "quat.o",   "C_QUATMtx" },
    { mtx_vec_quat_addrs::kCQUATSlerp,           "quat.o",   "C_QUATSlerp" },
    { mtx_vec_quat_addrs::kPSMTXReorder,         "psmtx.o",  "PSMTXReorder" },
};

} // namespace

MtxVecQuatRegistrationResult register_mtx_vec_quat_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override) {
    MtxVecQuatRegistrationResult res{};
    for (const auto& b : kBindings) {
        ++res.total_attempted;
        const DispatchRegisterStatus st = reg.register_handler(b.ppc_va, b.symbol_name, b.fn, allow_override);
        if (st == DispatchRegisterStatus::Ok) {
            ++res.registered_count;
        } else {
            ++res.failed_count;
        }
    }
    return res;
}

const MtxVecQuatVerifiedSymbolEntry* mtx_vec_quat_verified_symbols(size_t& out_count) noexcept {
    out_count = sizeof(kVerifiedTable) / sizeof(kVerifiedTable[0]);
    return kVerifiedTable;
}

} // namespace vj::decompiled
