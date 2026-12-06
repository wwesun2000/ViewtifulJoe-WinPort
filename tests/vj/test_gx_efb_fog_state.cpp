#include "vj_gx_efb_fog_state.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_alpha_compare_and_hlsl_snippet() {
    vj::gfx::VjGxEfbFogState st;

    // Classic cel-shaded cutout: alpha >= 128 AND alpha <= 240
    st.gx_set_alpha_compare(
        vj::gfx::EfbFogCompareOp::GEqual, 128u,
        vj::gfx::EfbFogAlphaLogicOp::And,
        vj::gfx::EfbFogCompareOp::LEqual, 240u
    );
    VJ_EXPECT(!st.evaluate_alpha_test(127u));
    VJ_EXPECT(st.evaluate_alpha_test(128u));
    VJ_EXPECT(st.evaluate_alpha_test(200u));
    VJ_EXPECT(st.evaluate_alpha_test(240u));
    VJ_EXPECT(!st.evaluate_alpha_test(241u));

    const std::string hlsl = st.emit_alpha_test_hlsl_expr();
    VJ_EXPECT(hlsl.find("alpha_u8 >=") != std::string::npos);
    VJ_EXPECT(hlsl.find("&&") != std::string::npos);
    // Verify zero HLSL reserved keywords
    VJ_EXPECT(hlsl.find("pass") == std::string::npos);
    VJ_EXPECT(hlsl.find("sample") == std::string::npos);

    // Xnor check
    st.gx_set_alpha_compare(
        vj::gfx::EfbFogCompareOp::Equal, 64u,
        vj::gfx::EfbFogAlphaLogicOp::Xnor,
        vj::gfx::EfbFogCompareOp::Equal, 64u
    );
    VJ_EXPECT(st.evaluate_alpha_test(64u));
    VJ_EXPECT(st.evaluate_alpha_test(10u));
}

void test_fog_ubo_and_linear_exp_curves() {
    vj::gfx::VjGxEfbFogState st;

    // Fog None -> factor 0
    VJ_EXPECT(std::fabs(st.evaluate_fog_factor(0.5f)) < 1e-6f);

    // Ortho linear fog: near=0, far=100, start=20, end=80
    st.gx_set_fog(vj::gfx::EfbFogMode::OrthoLin, 20.0f, 80.0f, 0.0f, 100.0f, 0x704020FFu);
    const auto ubo_o = st.build_fog_ubo();
    VJ_EXPECT(ubo_o.mode_id == static_cast<uint32_t>(vj::gfx::EfbFogMode::OrthoLin));
    VJ_EXPECT(std::fabs(ubo_o.color_a - 1.0f) < 1e-5f);
    VJ_EXPECT(std::fabs(st.evaluate_fog_factor(0.10f) - 0.0f) < 1e-5f); // z=10 < start=20 -> 0
    VJ_EXPECT(std::fabs(st.evaluate_fog_factor(0.50f) - 0.5f) < 1e-4f); // z=50 midway -> 0.5
    VJ_EXPECT(std::fabs(st.evaluate_fog_factor(0.90f) - 1.0f) < 1e-5f); // z=90 > end=80 -> 1

    // Perspective Exp vs Exp2 monotonicity
    st.gx_set_fog(vj::gfx::EfbFogMode::PerspExp, 10.0f, 100.0f, 1.0f, 500.0f, 0x102030FFu);
    const float exp_mid = st.evaluate_fog_factor(0.95f);
    VJ_EXPECT(exp_mid > 0.0f && exp_mid <= 1.0f);

    st.gx_set_fog(vj::gfx::EfbFogMode::PerspExp2, 10.0f, 100.0f, 1.0f, 500.0f, 0x102030FFu);
    const float exp2_mid = st.evaluate_fog_factor(0.95f);
    VJ_EXPECT(exp2_mid > 0.0f && exp2_mid <= 1.0f);
}

void test_efb_copy_bounds_clear_z24_and_backend_parity() {
    vj::gfx::VjGxEfbFogState st;

    st.gx_set_copy_clear(0x112233FFu, 0xFF123456u);
    VJ_EXPECT(st.clear_values().rgba8 == 0x112233FFu);
    VJ_EXPECT(st.clear_values().z24 == 0x00123456u); // Masked to 24 bits

    // Valid RGBA8 & YUY2 EFB copy rects
    vj::gfx::EfbFogCopyRect rgba_rect{0u, 0u, 640u, 480u, vj::gfx::EfbFogCopyFormat::Rgba8, true};
    vj::gfx::EfbFogCopyRect yuy2_rect{0u, 0u, 640u, 480u, vj::gfx::EfbFogCopyFormat::Yuy2, true};
    VJ_EXPECT(st.validate_efb_copy_rect(rgba_rect));
    VJ_EXPECT(st.compute_efb_copy_bytes(rgba_rect) == 640u * 480u * 4u);
    VJ_EXPECT(st.validate_efb_copy_rect(yuy2_rect));
    VJ_EXPECT(st.compute_efb_copy_bytes(yuy2_rect) == 640u * 480u * 2u);

    // Odd-width YUY2 and out-of-bounds copy rejected
    vj::gfx::EfbFogCopyRect bad_yuy2{0u, 0u, 639u, 480u, vj::gfx::EfbFogCopyFormat::Yuy2, false};
    vj::gfx::EfbFogCopyRect oob_rect{100u, 0u, 600u, 480u, vj::gfx::EfbFogCopyFormat::Rgba8, false};
    VJ_EXPECT(!st.validate_efb_copy_rect(bad_yuy2));
    VJ_EXPECT(!st.validate_efb_copy_rect(oob_rect));

    // Vulkan 1.3 vs D3D11 blend & depth parity
    st.gx_set_z_mode(true, vj::gfx::EfbFogCompareOp::Less, true);
    st.gx_set_blend_mode(
        vj::gfx::EfbFogBlendType::Subtract,
        vj::gfx::EfbFogBlendFactor::SrcAlpha,
        vj::gfx::EfbFogBlendFactor::InvSrcAlpha
    );
    const auto parity = st.build_backend_parity();
    VJ_EXPECT(parity.parity_verified);
    VJ_EXPECT(parity.depth_test_enable && parity.depth_write_enable);
    VJ_EXPECT(parity.blend_enable);
    VJ_EXPECT(parity.vk_compare_op == 1u && parity.d3d_compare_func == 2u);
    VJ_EXPECT(parity.vk_blend_op == 2u && parity.d3d_blend_op == 3u);
}

} // namespace

int main() {
    test_alpha_compare_and_hlsl_snippet();
    test_fog_ubo_and_linear_exp_curves();
    test_efb_copy_bounds_clear_z24_and_backend_parity();

    std::cout << "test_gx_efb_fog_state: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
