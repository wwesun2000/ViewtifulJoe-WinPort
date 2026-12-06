#include "../../src/decompiled/vj_recomp_v11_hot_mtx_vec_quat.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <vector>

namespace {

bool approx(float a, float b, float eps = 1.0e-5f) {
    return std::fabs(a - b) <= eps;
}

void write_floats(std::vector<uint8_t>& mem, uint32_t off, const std::vector<float>& vals) {
    for (size_t i = 0u; i < vals.size(); ++i) {
        vj::vj_v11_write_be_f32(mem.data() + off + i * 4u, vals[i]);
    }
}

void test_mtx_concat_inverse_aliasing_and_vec() {
    std::vector<uint8_t> mem(16384u, 0u);
    // Rotation 90 deg around Z + translation (2, 3, 4)
    write_floats(mem, 0x100u, {
        0.0f, -1.0f, 0.0f, 2.0f,
        1.0f,  0.0f, 0.0f, 3.0f,
        0.0f,  0.0f, 1.0f, 4.0f
    });
    // Inverse in-place? First into 0x200
    assert(vj::vj_v11_mtx_inverse(mem.data(), mem.size(), 0x80000100u, 0x80000200u) == 1u);
    // Concat A * inv(A) into A (aliasing dst == srcA!)
    assert(vj::vj_v11_mtx_concat(mem.data(), mem.size(), 0x80000100u, 0x80000200u, 0x80000100u));
    const std::array<float, 12> id = {1,0,0,0, 0,1,0,0, 0,0,1,0};
    for (size_t i = 0u; i < 12u; ++i) {
        assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x100u + i * 4u), id[i]));
    }

    // Singular matrix inverse returns 0
    write_floats(mem, 0x300u, std::vector<float>(12u, 0.0f));
    assert(vj::vj_v11_mtx_inverse(mem.data(), mem.size(), 0x80000300u, 0x80000300u) == 0u);

    // MTXMultVec aliasing dst == src
    write_floats(mem, 0x400u, {2,0,0,1, 0,3,0,2, 0,0,4,3});
    write_floats(mem, 0x440u, {1.0f, 2.0f, 3.0f});
    assert(vj::vj_v11_mtx_mult_vec(mem.data(), mem.size(), 0x80000400u, 0x80000440u, 0x80000440u));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x440u), 3.0f));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x444u), 8.0f));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x448u), 15.0f));
}

void test_lookat_perspective_vec_and_quat() {
    std::vector<uint8_t> mem(16384u, 0u);
    // LookAt from (0,0,5) to (0,0,0) with up (0,1,0) -> translation z = -5
    write_floats(mem, 0x500u, {0.0f, 0.0f, 5.0f});
    write_floats(mem, 0x510u, {0.0f, 1.0f, 0.0f});
    write_floats(mem, 0x520u, {0.0f, 0.0f, 0.0f});
    assert(vj::vj_v11_mtx_look_at(mem.data(), mem.size(), 0x80000540u, 0x80000500u, 0x80000510u, 0x80000520u));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x540u + 11u * 4u), -5.0f));

    // Perspective 90 deg, aspect 1.0, n=1, f=101
    assert(vj::vj_v11_mtx_perspective(mem.data(), mem.size(), 0x80000600u, 90.0f, 1.0f, 1.0f, 101.0f));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x600u), 1.0f));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x600u + 5u * 4u), 1.0f));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x600u + 14u * 4u), -1.0f));

    // Zero-vector and NaN guards on VECNormalize
    write_floats(mem, 0x700u, {0.0f, 0.0f, 0.0f});
    assert(!vj::vj_v11_vec_normalize(mem.data(), mem.size(), 0x80000700u, 0x80000700u));
    write_floats(mem, 0x710u, {std::numeric_limits<float>::quiet_NaN(), 1.0f, 0.0f});
    assert(!vj::vj_v11_vec_normalize(mem.data(), mem.size(), 0x80000710u, 0x80000710u));

    // Cross product (1,0,0) x (0,1,0) = (0,0,1)
    write_floats(mem, 0x720u, {1.0f, 0.0f, 0.0f});
    write_floats(mem, 0x730u, {0.0f, 1.0f, 0.0f});
    assert(vj::vj_v11_vec_cross_product(mem.data(), mem.size(), 0x80000720u, 0x80000730u, 0x80000720u));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x728u), 1.0f));

    // QUATMtx from 90 deg Z rotation + QUATSlerp halfway between identity and 90 deg Z -> 45 deg Z
    write_floats(mem, 0x800u, {0,-1,0,0, 1,0,0,0, 0,0,1,0});
    assert(vj::vj_v11_quat_mtx(mem.data(), mem.size(), 0x80000840u, 0x80000800u));
    write_floats(mem, 0x860u, {0.0f, 0.0f, 0.0f, 1.0f});
    assert(vj::vj_v11_quat_slerp(mem.data(), mem.size(), 0x80000860u, 0x80000840u, 0x80000880u, 0.5f));
    const float sin22_5 = std::sin(22.5f * 3.1415926535f / 180.0f);
    const float cos22_5 = std::cos(22.5f * 3.1415926535f / 180.0f);
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x888u), sin22_5, 1.0e-4f));
    assert(approx(vj::vj_v11_read_be_f32(mem.data() + 0x88Cu), cos22_5, 1.0e-4f));
}

} // namespace

int main() {
    test_mtx_concat_inverse_aliasing_and_vec();
    test_lookat_perspective_vec_and_quat();
    std::cout << "[PASS] test_recomp_v11_hot_mtx_vec_quat (all 2 suites passed)\n";
    return 0;
}
