#include "vj_gx_indirect_tex_pass.hpp"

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

void test_fixed_point_matrix_packing_and_scale_divisors() {
    vj::gfx::IndTexMtx2x3 mtx{};
    mtx.m[0] = {0.5f, -0.5f, 1.5f};   // 1.5 clamps to +1.0 -> +1023
    mtx.m[1] = {-1.5f, 0.25f, 0.0f};  // -1.5 clamps to -1.0 -> -1024
    mtx.scale_exp = 60;               // clamps to +46

    const auto packed = vj::gfx::VjGxIndirectTexPass::pack_ind_mtx_fixed(mtx);
    VJ_EXPECT(packed.q10[0][0] == 512);
    VJ_EXPECT(packed.q10[0][1] == -512);
    VJ_EXPECT(packed.q10[0][2] == 1023);
    VJ_EXPECT(packed.q10[1][0] == -1024);
    VJ_EXPECT(packed.q10[1][1] == 256);
    VJ_EXPECT(packed.q10[1][2] == 0);
    VJ_EXPECT(packed.scale_exp == 46);

    // Negative scale clamp (-30 -> -17)
    mtx.scale_exp = -30;
    VJ_EXPECT(vj::gfx::VjGxIndirectTexPass::pack_ind_mtx_fixed(mtx).scale_exp == -17);

    // Scale divisors Div1..Div256
    VJ_EXPECT(vj::gfx::VjGxIndirectTexPass::scale_divisor(vj::gfx::IndTexScale::Div1) == 1u);
    VJ_EXPECT(vj::gfx::VjGxIndirectTexPass::scale_divisor(vj::gfx::IndTexScale::Div16) == 16u);
    VJ_EXPECT(vj::gfx::VjGxIndirectTexPass::scale_divisor(vj::gfx::IndTexScale::Div256) == 256u);

    // Wrap moduli
    VJ_EXPECT(vj::gfx::VjGxIndirectTexPass::wrap_modulus(vj::gfx::IndTexWrap::Wrap256) == 256u);
    VJ_EXPECT(vj::gfx::VjGxIndirectTexPass::wrap_modulus(vj::gfx::IndTexWrap::Wrap16) == 16u);
    VJ_EXPECT(vj::gfx::VjGxIndirectTexPass::wrap_modulus(vj::gfx::IndTexWrap::Off) == 0u);
}

void test_heat_haze_undersea_refraction_and_hlsl_safety() {
    vj::gfx::VjGxIndirectTexPass ind;

    // Apply Fire Leo Heat Haze preset
    ind.apply_effect_preset(vj::gfx::IndTexEffectPreset::FireLeoHeatHaze, 1.0f);
    VJ_EXPECT(ind.tev_binding(0u).enabled);
    VJ_EXPECT(ind.tev_binding(0u).wrap_s == vj::gfx::IndTexWrap::Wrap128);

    // Neutral indirect texel (128, 128, 128) with STU bias -> zero UV delta
    const auto zero_d = ind.evaluate_tev_indirect_uv(0u, 130.0f, 64.0f, 128u, 128u, 128u);
    VJ_EXPECT(std::fabs(zero_d.du) < 1e-5f);
    VJ_EXPECT(std::fabs(zero_d.dv) < 1e-5f);
    VJ_EXPECT(std::fabs(zero_d.wrapped_u - 2.0f) < 1e-4f); // 130 % 128 = 2

    // Positive & negative indirect texel offsets stay bounded and symmetric
    const auto pos_d = ind.evaluate_tev_indirect_uv(0u, 10.0f, 10.0f, 255u, 255u, 128u);
    const auto neg_d = ind.evaluate_tev_indirect_uv(0u, 10.0f, 10.0f, 1u, 1u, 128u);
    VJ_EXPECT(pos_d.du > 0.0f && pos_d.dv > 0.0f);
    VJ_EXPECT(neg_d.du < 0.0f && neg_d.dv < 0.0f);
    VJ_EXPECT(std::fabs(pos_d.du + neg_d.du) < 1e-4f);
    VJ_EXPECT(std::fabs(pos_d.dv + neg_d.dv) < 1e-4f);

    // Mach Speed warp emphasizes horizontal delta over vertical delta
    ind.apply_effect_preset(vj::gfx::IndTexEffectPreset::MachSpeedWarp, 1.0f);
    const auto mach_d = ind.evaluate_tev_indirect_uv(0u, 0.5f, 0.5f, 255u, 255u, 128u);
    VJ_EXPECT(std::fabs(mach_d.du) > std::fabs(mach_d.dv));

    // Uniform payload & HLSL snippet safety (no reserved keywords pass/in/out/sample)
    const auto ubo = ind.build_uniform_payload(0u);
    VJ_EXPECT(ubo.bias_mask == static_cast<uint32_t>(vj::gfx::IndTexBiasSel::STU));
    VJ_EXPECT(ubo.mtx_rows[0] > 0.4f);

    const std::string expr = ind.emit_hlsl_perturb_expr(0u);
    VJ_EXPECT(expr.find("uv_perturbed") != std::string::npos);
    VJ_EXPECT(expr.find("pass") == std::string::npos);
    VJ_EXPECT(expr.find("sample") == std::string::npos);
}

} // namespace

int main() {
    test_fixed_point_matrix_packing_and_scale_divisors();
    test_heat_haze_undersea_refraction_and_hlsl_safety();

    std::cout << "test_gx_indirect_tex_pass: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
