#include "vj_v15_sdk_native_math_mem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_set>

namespace vj::runtime {

namespace {

constexpr size_t kMaxMemOpBytes = 4u * 1024u * 1024u; // 4 MB safety cap

thread_local VjV15SdkNativeStats g_stats{};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Quat4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

using Mtx34 = std::array<float, 12u>;

Vec3 read_vec3(const Memory& mem, uint32_t addr) noexcept {
    return Vec3{
        mem.read_f32(addr),
        mem.read_f32(addr + 4u),
        mem.read_f32(addr + 8u),
    };
}

void write_vec3(Memory& mem, uint32_t addr, const Vec3& v) {
    mem.write_f32(addr, v.x);
    mem.write_f32(addr + 4u, v.y);
    mem.write_f32(addr + 8u, v.z);
}

Quat4 read_quat(const Memory& mem, uint32_t addr) noexcept {
    return Quat4{
        mem.read_f32(addr),
        mem.read_f32(addr + 4u),
        mem.read_f32(addr + 8u),
        mem.read_f32(addr + 12u),
    };
}

void write_quat(Memory& mem, uint32_t addr, const Quat4& q) {
    mem.write_f32(addr, q.x);
    mem.write_f32(addr + 4u, q.y);
    mem.write_f32(addr + 8u, q.z);
    mem.write_f32(addr + 12u, q.w);
}

Mtx34 read_mtx34(const Memory& mem, uint32_t addr) noexcept {
    Mtx34 m{};
    for (uint32_t i = 0u; i < 12u; ++i) {
        m[i] = mem.read_f32(addr + i * 4u);
    }
    return m;
}

void write_mtx34(Memory& mem, uint32_t addr, const Mtx34& m) {
    for (uint32_t i = 0u; i < 12u; ++i) {
        mem.write_f32(addr + i * 4u, m[i]);
    }
}

void set_ret_f32(PPCContext& ctx, float val) noexcept {
    ctx.f[1]   = static_cast<double>(val);
    ctx.ps0[1] = val;
    ctx.ps1[1] = val;
}

Vec3 normalize_vec3(const Vec3& v) noexcept {
    const float sq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (sq <= 1e-24f) {
        return Vec3{0.0f, 0.0f, 0.0f};
    }
    const float inv = 1.0f / std::sqrt(sq);
    return Vec3{v.x * inv, v.y * inv, v.z * inv};
}

uint8_t* fast_mem1_ptr(Memory& mem, uint32_t addr, size_t len) noexcept {
    if (len == 0u || addr < kGcRamBase) {
        return nullptr;
    }
    const uint32_t off = (addr & ~0x40000000u) - kGcRamBase;
    if (off >= kGcRamSize || len > static_cast<size_t>(kGcRamSize - off)) {
        return nullptr;
    }
    return mem.writable_ram(off, len);
}

const uint8_t* fast_mem1_cptr(const Memory& mem, uint32_t addr, size_t len) noexcept {
    if (len == 0u || addr < kGcRamBase) {
        return nullptr;
    }
    const uint32_t off = (addr & ~0x40000000u) - kGcRamBase;
    if (off >= kGcRamSize || len > static_cast<size_t>(kGcRamSize - off)) {
        return nullptr;
    }
    return mem.raw_ram() + off;
}

const std::unordered_set<std::string>& supported_name_set() {
    static const std::unordered_set<std::string> kNames = {
        // PSVEC / C_VEC
        "PSVECAdd", "PSVECSubtract", "PSVECScale", "PSVECNormalize",
        "PSVECDotProduct", "PSVECCrossProduct", "PSVECMag", "PSVECSquareMag",
        "PSVECDistance", "PSVECSquareDistance", "C_VECHalfAngle", "C_VECReflect",
        // PSMTX / C_MTX
        "PSMTXCopy", "PSMTXTransApply", "PSMTXScaleApply", "PSMTXRotRad",
        "PSMTXRotAxisRad", "PSMTXQuat", "C_MTXLookAt",
        "PSMTXMultVecArray", "PSMTXMultVecArraySR",
        // C_QUAT / PSQUAT
        "PSQUATAdd", "C_QUATAdd", "PSQUATSubtract", "C_QUATSubtract",
        "PSQUATMultiply", "C_QUATMultiply", "PSQUATNormalize", "C_QUATNormalize",
        "PSQUATInverse", "C_QUATInverse", "C_QUATSlerp",
        // Standard C memory/string
        "memmove", "memcmp", "strlen", "strcpy", "strncpy", "strcmp", "strncmp",
        // Standard trig/math
        "sinf", "cosf", "tanf", "atan2f", "sqrtf", "fabsf", "floorf", "ceilf",
    };
    return kNames;
}

} // namespace

bool is_supported_sdk_math_mem(const std::string& name) noexcept {
    return supported_name_set().find(name) != supported_name_set().end();
}

const VjV15SdkNativeStats& get_sdk_math_mem_stats() noexcept {
    return g_stats;
}

void reset_sdk_math_mem_stats() noexcept {
    g_stats = VjV15SdkNativeStats{};
}

bool dispatch_sdk_math_mem(const std::string& name, PPCContext& ctx, Memory& mem) {
    // ------------------------------------------------------------------
    // 1. PSVEC / C_VEC Vector Suite
    // ------------------------------------------------------------------
    if (name == "PSVECAdd") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        const Vec3 b = read_vec3(mem, ctx.r[4]);
        write_vec3(mem, ctx.r[5], Vec3{a.x + b.x, a.y + b.y, a.z + b.z});
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECSubtract") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        const Vec3 b = read_vec3(mem, ctx.r[4]);
        write_vec3(mem, ctx.r[5], Vec3{a.x - b.x, a.y - b.y, a.z - b.z});
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECScale") {
        const Vec3 s = read_vec3(mem, ctx.r[3]);
        const float k = static_cast<float>(ctx.f[1]);
        write_vec3(mem, ctx.r[4], Vec3{s.x * k, s.y * k, s.z * k});
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECNormalize") {
        const Vec3 s = read_vec3(mem, ctx.r[3]);
        write_vec3(mem, ctx.r[4], normalize_vec3(s));
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECDotProduct") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        const Vec3 b = read_vec3(mem, ctx.r[4]);
        set_ret_f32(ctx, a.x * b.x + a.y * b.y + a.z * b.z);
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECCrossProduct") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        const Vec3 b = read_vec3(mem, ctx.r[4]);
        write_vec3(mem, ctx.r[5], Vec3{
            a.y * b.z - a.z * b.y,
            a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x,
        });
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECSquareMag") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        set_ret_f32(ctx, a.x * a.x + a.y * a.y + a.z * a.z);
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECMag") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        set_ret_f32(ctx, std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z));
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECSquareDistance") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        const Vec3 b = read_vec3(mem, ctx.r[4]);
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float dz = a.z - b.z;
        set_ret_f32(ctx, dx * dx + dy * dy + dz * dz);
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSVECDistance") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        const Vec3 b = read_vec3(mem, ctx.r[4]);
        const float dx = a.x - b.x;
        const float dy = a.y - b.y;
        const float dz = a.z - b.z;
        set_ret_f32(ctx, std::sqrt(dx * dx + dy * dy + dz * dz));
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "C_VECHalfAngle") {
        const Vec3 a = read_vec3(mem, ctx.r[3]);
        const Vec3 b = read_vec3(mem, ctx.r[4]);
        const Vec3 neg_sum{-(a.x + b.x), -(a.y + b.y), -(a.z + b.z)};
        write_vec3(mem, ctx.r[5], normalize_vec3(neg_sum));
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "C_VECReflect") {
        const Vec3 src = normalize_vec3(read_vec3(mem, ctx.r[3]));
        const Vec3 nrm = normalize_vec3(read_vec3(mem, ctx.r[4]));
        const float d = src.x * nrm.x + src.y * nrm.y + src.z * nrm.z;
        const Vec3 refl{
            src.x - 2.0f * d * nrm.x,
            src.y - 2.0f * d * nrm.y,
            src.z - 2.0f * d * nrm.z,
        };
        write_vec3(mem, ctx.r[5], normalize_vec3(refl));
        ++g_stats.vec_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }

    // ------------------------------------------------------------------
    // 2. PSMTX / C_MTX Matrix Suite
    // ------------------------------------------------------------------
    if (name == "PSMTXCopy") {
        const Mtx34 m = read_mtx34(mem, ctx.r[3]);
        write_mtx34(mem, ctx.r[4], m);
        ++g_stats.mtx_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSMTXTransApply") {
        Mtx34 m = read_mtx34(mem, ctx.r[3]);
        m[3]  += static_cast<float>(ctx.f[1]);
        m[7]  += static_cast<float>(ctx.f[2]);
        m[11] += static_cast<float>(ctx.f[3]);
        write_mtx34(mem, ctx.r[4], m);
        ++g_stats.mtx_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSMTXScaleApply") {
        Mtx34 m = read_mtx34(mem, ctx.r[3]);
        const float sx = static_cast<float>(ctx.f[1]);
        const float sy = static_cast<float>(ctx.f[2]);
        const float sz = static_cast<float>(ctx.f[3]);
        for (uint32_t c = 0u; c < 4u; ++c) {
            m[0u + c] *= sx;
            m[4u + c] *= sy;
            m[8u + c] *= sz;
        }
        write_mtx34(mem, ctx.r[4], m);
        ++g_stats.mtx_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSMTXRotRad") {
        const char axis = static_cast<char>(ctx.r[4] & 0xFFu);
        const float rad = static_cast<float>(ctx.f[1]);
        const float s = std::sin(rad);
        const float c = std::cos(rad);
        Mtx34 m{1.0f, 0.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f};
        if (axis == 'x' || axis == 'X') {
            m[5] = c;  m[6] = -s;
            m[9] = s;  m[10] = c;
        } else if (axis == 'y' || axis == 'Y') {
            m[0] = c;  m[2] = s;
            m[8] = -s; m[10] = c;
        } else if (axis == 'z' || axis == 'Z') {
            m[0] = c;  m[1] = -s;
            m[4] = s;  m[5] = c;
        }
        write_mtx34(mem, ctx.r[3], m);
        ++g_stats.mtx_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSMTXRotAxisRad") {
        const Vec3 u = normalize_vec3(read_vec3(mem, ctx.r[4]));
        const float rad = static_cast<float>(ctx.f[1]);
        const float s = std::sin(rad);
        const float c = std::cos(rad);
        const float t = 1.0f - c;
        const Mtx34 m{
            t * u.x * u.x + c,       t * u.x * u.y - s * u.z, t * u.x * u.z + s * u.y, 0.0f,
            t * u.x * u.y + s * u.z, t * u.y * u.y + c,       t * u.y * u.z - s * u.x, 0.0f,
            t * u.x * u.z - s * u.y, t * u.y * u.z + s * u.x, t * u.z * u.z + c,       0.0f,
        };
        write_mtx34(mem, ctx.r[3], m);
        ++g_stats.mtx_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSMTXQuat") {
        const Quat4 q = read_quat(mem, ctx.r[4]);
        const float len_sq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
        const float s = (len_sq > 1e-24f) ? (2.0f / len_sq) : 0.0f;
        const float xs = q.x * s, ys = q.y * s, zs = q.z * s;
        const float wx = q.w * xs, wy = q.w * ys, wz = q.w * zs;
        const float xx = q.x * xs, xy = q.x * ys, xz = q.x * zs;
        const float yy = q.y * ys, yz = q.y * zs, zz = q.z * zs;
        const Mtx34 m{
            1.0f - (yy + zz), xy - wz,          xz + wy,          0.0f,
            xy + wz,          1.0f - (xx + zz), yz - wx,          0.0f,
            xz - wy,          yz + wx,          1.0f - (xx + yy), 0.0f,
        };
        write_mtx34(mem, ctx.r[3], m);
        ++g_stats.mtx_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "C_MTXLookAt") {
        const Vec3 pos = read_vec3(mem, ctx.r[4]);
        const Vec3 up  = read_vec3(mem, ctx.r[5]);
        const Vec3 tgt = read_vec3(mem, ctx.r[6]);
        const Vec3 look = normalize_vec3(Vec3{pos.x - tgt.x, pos.y - tgt.y, pos.z - tgt.z});
        const Vec3 right = normalize_vec3(Vec3{
            up.y * look.z - up.z * look.y,
            up.z * look.x - up.x * look.z,
            up.x * look.y - up.y * look.x,
        });
        const Vec3 true_up{
            look.y * right.z - look.z * right.y,
            look.z * right.x - look.x * right.z,
            look.x * right.y - look.y * right.x,
        };
        const Mtx34 m{
            right.x,   right.y,   right.z,   -(pos.x * right.x   + pos.y * right.y   + pos.z * right.z),
            true_up.x, true_up.y, true_up.z, -(pos.x * true_up.x + pos.y * true_up.y + pos.z * true_up.z),
            look.x,    look.y,    look.z,    -(pos.x * look.x    + pos.y * look.y    + pos.z * look.z),
        };
        write_mtx34(mem, ctx.r[3], m);
        ++g_stats.mtx_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSMTXMultVecArray" || name == "PSMTXMultVecArraySR") {
        const Mtx34 m = read_mtx34(mem, ctx.r[3]);
        const uint32_t src_addr = ctx.r[4];
        const uint32_t dst_addr = ctx.r[5];
        const uint32_t count = ctx.r[6];
        if (count > 65536u) return false;
        const bool with_trans = (name == "PSMTXMultVecArray");
        for (uint32_t i = 0u; i < count; ++i) {
            const Vec3 v = read_vec3(mem, src_addr + i * 12u);
            const Vec3 out{
                m[0] * v.x + m[1] * v.y + m[2] * v.z + (with_trans ? m[3] : 0.0f),
                m[4] * v.x + m[5] * v.y + m[6] * v.z + (with_trans ? m[7] : 0.0f),
                m[8] * v.x + m[9] * v.y + m[10] * v.z + (with_trans ? m[11] : 0.0f),
            };
            write_vec3(mem, dst_addr + i * 12u, out);
        }
        ++g_stats.mtx_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }

    // ------------------------------------------------------------------
    // 3. C_QUAT / PSQUAT Quaternion Suite
    // ------------------------------------------------------------------
    if (name == "PSQUATAdd" || name == "C_QUATAdd") {
        const Quat4 p = read_quat(mem, ctx.r[3]);
        const Quat4 q = read_quat(mem, ctx.r[4]);
        write_quat(mem, ctx.r[5], Quat4{p.x + q.x, p.y + q.y, p.z + q.z, p.w + q.w});
        ++g_stats.quat_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSQUATSubtract" || name == "C_QUATSubtract") {
        const Quat4 p = read_quat(mem, ctx.r[3]);
        const Quat4 q = read_quat(mem, ctx.r[4]);
        write_quat(mem, ctx.r[5], Quat4{p.x - q.x, p.y - q.y, p.z - q.z, p.w - q.w});
        ++g_stats.quat_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSQUATMultiply" || name == "C_QUATMultiply") {
        const Quat4 p = read_quat(mem, ctx.r[3]);
        const Quat4 q = read_quat(mem, ctx.r[4]);
        write_quat(mem, ctx.r[5], Quat4{
            p.w * q.x + p.x * q.w + p.y * q.z - p.z * q.y,
            p.w * q.y + p.y * q.w + p.z * q.x - p.x * q.z,
            p.w * q.z + p.z * q.w + p.x * q.y - p.y * q.x,
            p.w * q.w - p.x * q.x - p.y * q.y - p.z * q.z,
        });
        ++g_stats.quat_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSQUATNormalize" || name == "C_QUATNormalize") {
        const Quat4 p = read_quat(mem, ctx.r[3]);
        const float sq = p.x * p.x + p.y * p.y + p.z * p.z + p.w * p.w;
        if (sq <= 1e-24f) {
            write_quat(mem, ctx.r[4], Quat4{0.0f, 0.0f, 0.0f, 0.0f});
        } else {
            const float inv = 1.0f / std::sqrt(sq);
            write_quat(mem, ctx.r[4], Quat4{p.x * inv, p.y * inv, p.z * inv, p.w * inv});
        }
        ++g_stats.quat_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "PSQUATInverse" || name == "C_QUATInverse") {
        const Quat4 p = read_quat(mem, ctx.r[3]);
        const float sq = p.x * p.x + p.y * p.y + p.z * p.z + p.w * p.w;
        const float inv = (sq > 1e-24f) ? (1.0f / sq) : 1.0f;
        write_quat(mem, ctx.r[4], Quat4{-p.x * inv, -p.y * inv, -p.z * inv, p.w * inv});
        ++g_stats.quat_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "C_QUATSlerp") {
        const Quat4 p = read_quat(mem, ctx.r[3]);
        Quat4 q = read_quat(mem, ctx.r[4]);
        const float t = static_cast<float>(ctx.f[1]);
        float cos_t = p.x * q.x + p.y * q.y + p.z * q.z + p.w * q.w;
        if (cos_t < 0.0f) {
            cos_t = -cos_t;
            q.x = -q.x; q.y = -q.y; q.z = -q.z; q.w = -q.w;
        }
        float scale_p = 1.0f - t;
        float scale_q = t;
        if (1.0f - cos_t > 1e-4f) {
            const float theta = std::acos(std::clamp(cos_t, -1.0f, 1.0f));
            const float sin_t = std::sin(theta);
            if (std::fabs(sin_t) > 1e-6f) {
                scale_p = std::sin((1.0f - t) * theta) / sin_t;
                scale_q = std::sin(t * theta) / sin_t;
            }
        }
        write_quat(mem, ctx.r[5], Quat4{
            scale_p * p.x + scale_q * q.x,
            scale_p * p.y + scale_q * q.y,
            scale_p * p.z + scale_q * q.z,
            scale_p * p.w + scale_q * q.w,
        });
        ++g_stats.quat_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }

    // ------------------------------------------------------------------
    // 4. Standard C Memory & String Hot Functions (MEM1 Fast Path)
    // ------------------------------------------------------------------
    if (name == "memmove") {
        const uint32_t dst = ctx.r[3];
        const uint32_t src = ctx.r[4];
        const size_t n = ctx.r[5];
        if (n > kMaxMemOpBytes) return false;
        uint8_t* dp = fast_mem1_ptr(mem, dst, n);
        const uint8_t* sp = fast_mem1_cptr(mem, src, n);
        if (dp != nullptr && sp != nullptr) {
            std::memmove(dp, sp, n);
        } else if (n != 0u) {
            return false;
        }
        ctx.r[3] = dst;
        ++g_stats.mem_str_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "memcmp") {
        const uint32_t a = ctx.r[3];
        const uint32_t b = ctx.r[4];
        const size_t n = ctx.r[5];
        if (n > kMaxMemOpBytes) return false;
        const uint8_t* ap = fast_mem1_cptr(mem, a, n);
        const uint8_t* bp = fast_mem1_cptr(mem, b, n);
        int32_t res = 0;
        if (ap != nullptr && bp != nullptr) {
            res = static_cast<int32_t>(std::memcmp(ap, bp, n));
        } else {
            for (size_t i = 0u; i < n; ++i) {
                const uint8_t ca = mem.read_u8(a + static_cast<uint32_t>(i));
                const uint8_t cb = mem.read_u8(b + static_cast<uint32_t>(i));
                if (ca != cb) {
                    res = static_cast<int32_t>(ca) - static_cast<int32_t>(cb);
                    break;
                }
            }
        }
        ctx.r[3] = static_cast<uint32_t>(res);
        ++g_stats.mem_str_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "strlen" || name == "strcpy") {
        const uint32_t src = name == "strlen" ? ctx.r[3] : ctx.r[4];
        const auto* first = fast_mem1_cptr(mem, src, 1);
        if (!first) return false;
        const size_t available = kGcRamSize - static_cast<size_t>(first - mem.execution_ram());
        const auto* end = static_cast<const uint8_t*>(std::memchr(first, 0, available));
        if (!end) return false;
        const auto len = static_cast<size_t>(end - first);
        if (name == "strlen") ctx.r[3] = static_cast<uint32_t>(len);
        else {
            auto* dest = fast_mem1_ptr(mem, ctx.r[3], len + 1);
            if (!dest) return false;
            std::memmove(dest, first, len + 1);
        }
        ++g_stats.mem_str_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "strncpy") {
        const uint32_t dst = ctx.r[3];
        const uint32_t src = ctx.r[4];
        const size_t n = ctx.r[5];
        if (n > kMaxMemOpBytes) return false;
        bool ended = false;
        for (size_t i = 0u; i < n; ++i) {
            uint8_t ch = 0u;
            if (!ended) {
                ch = mem.read_u8(src + static_cast<uint32_t>(i));
                if (ch == 0u) {
                    ended = true;
                }
            }
            mem.write_u8(dst + static_cast<uint32_t>(i), ch);
        }
        ctx.r[3] = dst;
        ++g_stats.mem_str_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "strcmp" || name == "strncmp") {
        const uint32_t a = ctx.r[3];
        const uint32_t b = ctx.r[4];
        const size_t limit = name == "strncmp" ? ctx.r[5] : kGcRamSize;
        if (name == "strncmp" && limit > kMaxMemOpBytes) return false;
        int32_t res = 0;
        for (size_t i = 0u; i < limit; ++i) {
            const uint8_t ca = mem.read_u8(a + static_cast<uint32_t>(i));
            const uint8_t cb = mem.read_u8(b + static_cast<uint32_t>(i));
            if (i + 1 == limit && name == "strcmp" && ca == cb && ca != 0u) return false;
            if (ca != cb || ca == 0u) {
                res = static_cast<int32_t>(ca) - static_cast<int32_t>(cb);
                break;
            }
        }
        ctx.r[3] = static_cast<uint32_t>(res);
        ++g_stats.mem_str_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }

    // ------------------------------------------------------------------
    // 5. Standard Trig & Math Functions (PPC ABI f[1]/f[2] -> f[1])
    // ------------------------------------------------------------------
    if (name == "sinf") {
        set_ret_f32(ctx, std::sin(static_cast<float>(ctx.f[1])));
        ++g_stats.trig_math_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "cosf") {
        set_ret_f32(ctx, std::cos(static_cast<float>(ctx.f[1])));
        ++g_stats.trig_math_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "tanf") {
        set_ret_f32(ctx, std::tan(static_cast<float>(ctx.f[1])));
        ++g_stats.trig_math_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "atan2f") {
        set_ret_f32(ctx, std::atan2(static_cast<float>(ctx.f[1]), static_cast<float>(ctx.f[2])));
        ++g_stats.trig_math_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "sqrtf") {
        set_ret_f32(ctx, std::sqrt(static_cast<float>(ctx.f[1])));
        ++g_stats.trig_math_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "fabsf") {
        set_ret_f32(ctx, std::fabs(static_cast<float>(ctx.f[1])));
        ++g_stats.trig_math_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "floorf") {
        set_ret_f32(ctx, std::floor(static_cast<float>(ctx.f[1])));
        ++g_stats.trig_math_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }
    if (name == "ceilf") {
        set_ret_f32(ctx, std::ceil(static_cast<float>(ctx.f[1])));
        ++g_stats.trig_math_calls;
        ctx.pc = ctx.lr & ~3u;
        return true;
    }

    return false;
}

} // namespace vj::runtime
