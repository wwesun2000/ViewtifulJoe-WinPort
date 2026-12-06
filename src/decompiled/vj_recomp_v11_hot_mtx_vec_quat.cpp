#include "vj_recomp_v11_hot_mtx_vec_quat.hpp"

#include <array>
#include <bit>
#include <cmath>

namespace vj {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kEps = 1.0e-12f;

[[nodiscard]] bool check_range(uint32_t va, size_t bytes, size_t mem1_size, size_t& out_off) noexcept {
    const size_t off = static_cast<size_t>(va & 0x1FFFFFFFu);
    if (off > mem1_size || bytes > (mem1_size - off)) {
        return false;
    }
    out_off = off;
    return true;
}

void read_f32_array(const uint8_t* base, float* out, size_t count) noexcept {
    for (size_t i = 0u; i < count; ++i) {
        out[i] = vj_v11_read_be_f32(base + i * 4u);
    }
}

void write_f32_array(uint8_t* base, const float* in, size_t count) noexcept {
    for (size_t i = 0u; i < count; ++i) {
        vj_v11_write_be_f32(base + i * 4u, in[i]);
    }
}

[[nodiscard]] bool is_finite_vec3(const std::array<float, 3>& v) noexcept {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

} // namespace

bool VjV11HotMathEntryTable::register_entry(uint32_t entry_va, VjV11HotMathOp op) {
    if (op == VjV11HotMathOp::None || (entry_va & 3u) != 0u) {
        return false;
    }
    if (entry_va < kMem1Base || entry_va >= (kMem1Base + kMem1Size)) {
        return false;
    }
    entries_[entry_va] = op;
    return true;
}

VjV11HotMathOp VjV11HotMathEntryTable::lookup(uint32_t pc_va) const noexcept {
    const auto it = entries_.find(pc_va);
    return (it != entries_.end()) ? it->second : VjV11HotMathOp::None;
}

float vj_v11_read_be_f32(const uint8_t* ptr) noexcept {
    const uint32_t bits =
        (static_cast<uint32_t>(ptr[0]) << 24u) |
        (static_cast<uint32_t>(ptr[1]) << 16u) |
        (static_cast<uint32_t>(ptr[2]) << 8u) |
        static_cast<uint32_t>(ptr[3]);
    return std::bit_cast<float>(bits);
}

void vj_v11_write_be_f32(uint8_t* ptr, float value) noexcept {
    const uint32_t bits = std::bit_cast<uint32_t>(value);
    ptr[0] = static_cast<uint8_t>((bits >> 24u) & 0xFFu);
    ptr[1] = static_cast<uint8_t>((bits >> 16u) & 0xFFu);
    ptr[2] = static_cast<uint8_t>((bits >> 8u) & 0xFFu);
    ptr[3] = static_cast<uint8_t>(bits & 0xFFu);
}

bool vj_v11_mtx_concat(uint8_t* mem1, size_t mem1_size, uint32_t a_va, uint32_t b_va, uint32_t ab_va) noexcept {
    size_t ao = 0u, bo = 0u, co = 0u;
    if (mem1 == nullptr || !check_range(a_va, 48u, mem1_size, ao) || !check_range(b_va, 48u, mem1_size, bo) ||
        !check_range(ab_va, 48u, mem1_size, co)) {
        return false;
    }
    std::array<float, 12> a{};
    std::array<float, 12> b{};
    std::array<float, 12> c{};
    read_f32_array(mem1 + ao, a.data(), 12u);
    read_f32_array(mem1 + bo, b.data(), 12u);

    for (size_t r = 0u; r < 3u; ++r) {
        const size_t r4 = r * 4u;
        for (size_t col = 0u; col < 3u; ++col) {
            c[r4 + col] = a[r4 + 0u] * b[0u + col] + a[r4 + 1u] * b[4u + col] + a[r4 + 2u] * b[8u + col];
        }
        c[r4 + 3u] = a[r4 + 0u] * b[3u] + a[r4 + 1u] * b[7u] + a[r4 + 2u] * b[11u] + a[r4 + 3u];
    }
    write_f32_array(mem1 + co, c.data(), 12u);
    return true;
}

bool vj_v11_mtx_mult_vec(uint8_t* mem1, size_t mem1_size, uint32_t m_va, uint32_t src_va, uint32_t dst_va) noexcept {
    size_t mo = 0u, so = 0u, doff = 0u;
    if (mem1 == nullptr || !check_range(m_va, 48u, mem1_size, mo) || !check_range(src_va, 12u, mem1_size, so) ||
        !check_range(dst_va, 12u, mem1_size, doff)) {
        return false;
    }
    std::array<float, 12> m{};
    std::array<float, 3> v{};
    read_f32_array(mem1 + mo, m.data(), 12u);
    read_f32_array(mem1 + so, v.data(), 3u);
    const std::array<float, 3> out = {
        m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3],
        m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7],
        m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11]
    };
    write_f32_array(mem1 + doff, out.data(), 3u);
    return true;
}

uint32_t vj_v11_mtx_inverse(uint8_t* mem1, size_t mem1_size, uint32_t src_va, uint32_t inv_va) noexcept {
    size_t so = 0u, io = 0u;
    if (mem1 == nullptr || !check_range(src_va, 48u, mem1_size, so) || !check_range(inv_va, 48u, mem1_size, io)) {
        return 0u;
    }
    std::array<float, 12> m{};
    read_f32_array(mem1 + so, m.data(), 12u);

    const float det =
        m[0] * (m[5] * m[10] - m[6] * m[9]) -
        m[1] * (m[4] * m[10] - m[6] * m[8]) +
        m[2] * (m[4] * m[9] - m[5] * m[8]);
    if (!std::isfinite(det) || std::fabs(det) <= kEps) {
        return 0u;
    }
    const float inv_det = 1.0f / det;
    std::array<float, 12> inv{};
    inv[0] = (m[5] * m[10] - m[6] * m[9]) * inv_det;
    inv[1] = (m[2] * m[9] - m[1] * m[10]) * inv_det;
    inv[2] = (m[1] * m[6] - m[2] * m[5]) * inv_det;

    inv[4] = (m[6] * m[8] - m[4] * m[10]) * inv_det;
    inv[5] = (m[0] * m[10] - m[2] * m[8]) * inv_det;
    inv[6] = (m[2] * m[4] - m[0] * m[6]) * inv_det;

    inv[8] = (m[4] * m[9] - m[5] * m[8]) * inv_det;
    inv[9] = (m[1] * m[8] - m[0] * m[9]) * inv_det;
    inv[10] = (m[0] * m[5] - m[1] * m[4]) * inv_det;

    inv[3] = -(inv[0] * m[3] + inv[1] * m[7] + inv[2] * m[11]);
    inv[7] = -(inv[4] * m[3] + inv[5] * m[7] + inv[6] * m[11]);
    inv[11] = -(inv[8] * m[3] + inv[9] * m[7] + inv[10] * m[11]);

    write_f32_array(mem1 + io, inv.data(), 12u);
    return 1u;
}

bool vj_v11_mtx_transpose(uint8_t* mem1, size_t mem1_size, uint32_t src_va, uint32_t dst_va) noexcept {
    size_t so = 0u, doff = 0u;
    if (mem1 == nullptr || !check_range(src_va, 48u, mem1_size, so) || !check_range(dst_va, 48u, mem1_size, doff)) {
        return false;
    }
    std::array<float, 12> m{};
    read_f32_array(mem1 + so, m.data(), 12u);
    const std::array<float, 12> t = {
        m[0], m[4], m[8], 0.0f,
        m[1], m[5], m[9], 0.0f,
        m[2], m[6], m[10], 0.0f
    };
    write_f32_array(mem1 + doff, t.data(), 12u);
    return true;
}

bool vj_v11_mtx_look_at(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint32_t cam_pos_va, uint32_t cam_up_va, uint32_t target_va) noexcept {
    size_t doff = 0u, po = 0u, uo = 0u, to = 0u;
    if (mem1 == nullptr || !check_range(dst_va, 48u, mem1_size, doff) || !check_range(cam_pos_va, 12u, mem1_size, po) ||
        !check_range(cam_up_va, 12u, mem1_size, uo) || !check_range(target_va, 12u, mem1_size, to)) {
        return false;
    }
    std::array<float, 3> pos{}, up{}, tgt{};
    read_f32_array(mem1 + po, pos.data(), 3u);
    read_f32_array(mem1 + uo, up.data(), 3u);
    read_f32_array(mem1 + to, tgt.data(), 3u);
    if (!is_finite_vec3(pos) || !is_finite_vec3(up) || !is_finite_vec3(tgt)) {
        return false;
    }

    // Look vector z = normalize(pos - tgt) (right-handed camera looking down -Z)
    std::array<float, 3> z = {pos[0] - tgt[0], pos[1] - tgt[1], pos[2] - tgt[2]};
    const float zlen = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    if (zlen <= kEps) {
        return false;
    }
    z[0] /= zlen; z[1] /= zlen; z[2] /= zlen;

    // Right vector x = normalize(up x z)
    std::array<float, 3> x = {
        up[1] * z[2] - up[2] * z[1],
        up[2] * z[0] - up[0] * z[2],
        up[0] * z[1] - up[1] * z[0]
    };
    const float xlen = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (xlen <= kEps) {
        return false;
    }
    x[0] /= xlen; x[1] /= xlen; x[2] /= xlen;

    // Recomputed up vector y = z x x
    const std::array<float, 3> y = {
        z[1] * x[2] - z[2] * x[1],
        z[2] * x[0] - z[0] * x[2],
        z[0] * x[1] - z[1] * x[0]
    };

    const std::array<float, 12> out = {
        x[0], x[1], x[2], -(x[0] * pos[0] + x[1] * pos[1] + x[2] * pos[2]),
        y[0], y[1], y[2], -(y[0] * pos[0] + y[1] * pos[1] + y[2] * pos[2]),
        z[0], z[1], z[2], -(z[0] * pos[0] + z[1] * pos[1] + z[2] * pos[2])
    };
    write_f32_array(mem1 + doff, out.data(), 12u);
    return true;
}

bool vj_v11_mtx_perspective(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_4x4_va, float fovy_deg, float aspect, float near_z, float far_z) noexcept {
    size_t doff = 0u;
    if (mem1 == nullptr || !check_range(dst_4x4_va, 64u, mem1_size, doff)) {
        return false;
    }
    if (!std::isfinite(fovy_deg) || !std::isfinite(aspect) || !std::isfinite(near_z) || !std::isfinite(far_z)) {
        return false;
    }
    if (fovy_deg <= 0.0f || fovy_deg >= 180.0f || std::fabs(aspect) <= kEps || std::fabs(far_z - near_z) <= kEps) {
        return false;
    }
    const float angle_rad = fovy_deg * 0.5f * (kPi / 180.0f);
    const float cot = 1.0f / std::tan(angle_rad);
    const float inv_nf = 1.0f / (far_z - near_z);

    // Dolphin GX 4x4 perspective matrix (NDC Z in [-1, 0])
    const std::array<float, 16> m = {
        cot / aspect, 0.0f, 0.0f, 0.0f,
        0.0f, cot, 0.0f, 0.0f,
        0.0f, 0.0f, -near_z * inv_nf, -(far_z * near_z) * inv_nf,
        0.0f, 0.0f, -1.0f, 0.0f
    };
    write_f32_array(mem1 + doff, m.data(), 16u);
    return true;
}

bool vj_v11_vec_normalize(uint8_t* mem1, size_t mem1_size, uint32_t src_va, uint32_t dst_va) noexcept {
    size_t so = 0u, doff = 0u;
    if (mem1 == nullptr || !check_range(src_va, 12u, mem1_size, so) || !check_range(dst_va, 12u, mem1_size, doff)) {
        return false;
    }
    std::array<float, 3> v{};
    read_f32_array(mem1 + so, v.data(), 3u);
    if (!is_finite_vec3(v)) {
        const std::array<float, 3> zero = {0.0f, 0.0f, 0.0f};
        write_f32_array(mem1 + doff, zero.data(), 3u);
        return false;
    }
    const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len <= kEps) {
        const std::array<float, 3> zero = {0.0f, 0.0f, 0.0f};
        write_f32_array(mem1 + doff, zero.data(), 3u);
        return false;
    }
    const float inv = 1.0f / len;
    const std::array<float, 3> out = {v[0] * inv, v[1] * inv, v[2] * inv};
    write_f32_array(mem1 + doff, out.data(), 3u);
    return true;
}

bool vj_v11_vec_cross_product(
    uint8_t* mem1, size_t mem1_size, uint32_t a_va, uint32_t b_va, uint32_t axb_va) noexcept {
    size_t ao = 0u, bo = 0u, co = 0u;
    if (mem1 == nullptr || !check_range(a_va, 12u, mem1_size, ao) || !check_range(b_va, 12u, mem1_size, bo) ||
        !check_range(axb_va, 12u, mem1_size, co)) {
        return false;
    }
    std::array<float, 3> a{}, b{};
    read_f32_array(mem1 + ao, a.data(), 3u);
    read_f32_array(mem1 + bo, b.data(), 3u);
    const std::array<float, 3> c = {
        a[1] * b[2] - a[2] * b[1],
        a[2] * b[0] - a[0] * b[2],
        a[0] * b[1] - a[1] * b[0]
    };
    write_f32_array(mem1 + co, c.data(), 3u);
    return true;
}

bool vj_v11_quat_mtx(uint8_t* mem1, size_t mem1_size, uint32_t q_dst_va, uint32_t m_src_va) noexcept {
    size_t qo = 0u, mo = 0u;
    if (mem1 == nullptr || !check_range(q_dst_va, 16u, mem1_size, qo) || !check_range(m_src_va, 48u, mem1_size, mo)) {
        return false;
    }
    std::array<float, 12> m{};
    read_f32_array(mem1 + mo, m.data(), 12u);

    const float tr = m[0] + m[5] + m[10];
    std::array<float, 4> q{}; // x, y, z, w
    if (tr > 0.0f) {
        const float s = std::sqrt(tr + 1.0f) * 2.0f;
        q[3] = 0.25f * s;
        q[0] = (m[9] - m[6]) / s;
        q[1] = (m[2] - m[8]) / s;
        q[2] = (m[4] - m[1]) / s;
    } else if (m[0] > m[5] && m[0] > m[10]) {
        const float s = std::sqrt(1.0f + m[0] - m[5] - m[10]) * 2.0f;
        q[3] = (m[9] - m[6]) / s;
        q[0] = 0.25f * s;
        q[1] = (m[1] + m[4]) / s;
        q[2] = (m[2] + m[8]) / s;
    } else if (m[5] > m[10]) {
        const float s = std::sqrt(1.0f + m[5] - m[0] - m[10]) * 2.0f;
        q[3] = (m[2] - m[8]) / s;
        q[0] = (m[1] + m[4]) / s;
        q[1] = 0.25f * s;
        q[2] = (m[6] + m[9]) / s;
    } else {
        const float s = std::sqrt(1.0f + m[10] - m[0] - m[5]) * 2.0f;
        q[3] = (m[4] - m[1]) / s;
        q[0] = (m[2] + m[8]) / s;
        q[1] = (m[6] + m[9]) / s;
        q[2] = 0.25f * s;
    }
    write_f32_array(mem1 + qo, q.data(), 4u);
    return true;
}

bool vj_v11_quat_slerp(
    uint8_t* mem1, size_t mem1_size, uint32_t p_va, uint32_t q_va, uint32_t r_va, float t) noexcept {
    size_t po = 0u, qo = 0u, ro = 0u;
    if (mem1 == nullptr || !std::isfinite(t) || !check_range(p_va, 16u, mem1_size, po) ||
        !check_range(q_va, 16u, mem1_size, qo) || !check_range(r_va, 16u, mem1_size, ro)) {
        return false;
    }
    std::array<float, 4> p{}, q{};
    read_f32_array(mem1 + po, p.data(), 4u);
    read_f32_array(mem1 + qo, q.data(), 4u);

    float cos_theta = p[0] * q[0] + p[1] * q[1] + p[2] * q[2] + p[3] * q[3];
    if (cos_theta < 0.0f) {
        cos_theta = -cos_theta;
        for (float& c : q) {
            c = -c;
        }
    }
    float s0 = 1.0f - t;
    float s1 = t;
    if (cos_theta < 0.9995f) {
        const float theta = std::acos(cos_theta);
        const float sin_theta = std::sin(theta);
        if (sin_theta > kEps) {
            s0 = std::sin((1.0f - t) * theta) / sin_theta;
            s1 = std::sin(t * theta) / sin_theta;
        }
    }
    std::array<float, 4> out = {
        s0 * p[0] + s1 * q[0],
        s0 * p[1] + s1 * q[1],
        s0 * p[2] + s1 * q[2],
        s0 * p[3] + s1 * q[3]
    };
    const float norm = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
    if (norm > kEps) {
        for (float& c : out) {
            c /= norm;
        }
    }
    write_f32_array(mem1 + ro, out.data(), 4u);
    return true;
}

} // namespace vj
