#include "../../src/decompiled/vj_recomp_v7_gx_mtx_lighting.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace vj::decompiled;
    constexpr float kEps = 1e-5f;

    // 1. MTXPerspective check (50 deg, 16:9)
    VjV7Mtx44 persp{};
    vj_v7_mtx_perspective(persp, 50.0f, 16.0f / 9.0f, 1.0f, 1000.0f);
    const float expected_cot = 1.0f / std::tan(25.0f * 0.017453292519943295f);
    assert(std::fabs(persp[1][1] - expected_cot) <= kEps);
    assert(std::fabs(persp[0][0] - (expected_cot / (16.0f / 9.0f))) <= kEps);
    assert(std::fabs(persp[3][2] + 1.0f) <= kEps);

    // 2. MTXOrtho check (512x448 EFB)
    VjV7Mtx44 ortho{};
    vj_v7_mtx_ortho(ortho, 0.0f, 448.0f, 0.0f, 512.0f, 0.0f, 1.0f);
    assert(std::fabs(ortho[0][0] - (2.0f / 512.0f)) <= kEps);
    assert(std::fabs(ortho[0][3] + 1.0f) <= kEps);
    assert(std::fabs(ortho[1][1] + (2.0f / 448.0f)) <= kEps);
    assert(std::fabs(ortho[1][3] - 1.0f) <= kEps);

    // 3. MTXConcat + MTXInverse -> A * inv(A) == Identity within 1e-5f
    VjV7Mtx34 m = {{
        {2.0f, 0.5f, 0.0f, 10.0f},
        {0.0f, 1.5f, 0.25f, -4.0f},
        {0.0f, 0.0f, 3.0f, 7.5f},
    }};
    VjV7Mtx34 inv{};
    assert(vj_v7_mtx_inverse(m, inv));
    VjV7Mtx34 prod{};
    vj_v7_mtx_concat(m, inv, prod);
    for (size_t r = 0u; r < 3u; ++r) {
        for (size_t c = 0u; c < 4u; ++c) {
            const float target = (r == c) ? 1.0f : 0.0f;
            assert(std::fabs(prod[r][c] - target) <= kEps);
        }
    }

    // 4. GXLoadPosMtxImm slot bounds
    VjV7GxMtxLightingState st{};
    assert(vj_v7_gx_load_pos_mtx_imm(st, m, 0u));
    assert(!vj_v7_gx_load_pos_mtx_imm(st, m, 10u));

    // 5. XF 8-light diffuse + GX_TG_SRTG Toon Ramp coordinate calculation
    st.xf_lights[0] = {true, {0.0f, 1.0f, 0.0f}, 0.6f};
    st.xf_lights[1] = {true, {0.0f, 0.0f, 1.0f}, 0.5f};
    const auto coords = vj_v7_xf_compute_toon_ramp_srtg(st.xf_lights, {0.0f, 1.0f, 0.0f}, 0.15f, 0.5f);
    assert(std::fabs(coords.srtg_u - 0.75f) <= kEps);
    assert(std::fabs(coords.srtg_v - 0.5f) <= kEps);

    std::cout << "[PASS] test_recomp_v7_gx_mtx_lighting\n";
    return 0;
}
