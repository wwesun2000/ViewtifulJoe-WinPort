#include "runtime/vj_gx_pe_zcomp_blender.hpp"

#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_z_compare_and_early_reject() {
    using namespace vj::runtime;
    GxPePipelineState st{};
    st.z_compare_enable = true;
    st.z_func = GxPeCompareOp::LEqual;
    st.z_update_enable = true;
    st.z_comp_before_tex = true;

    const GxPePixel dst{10u, 20u, 30u, 255u, 1000u};
    const GxPePixel far_src{200u, 200u, 200u, 255u, 2000u};
    const GxPePixel near_src{120u, 130u, 140u, 255u, 500u};

    auto r_rej = VjGxPeZcompBlender::shade_pixel(st, far_src, dst);
    CHECK(!r_rej.passed_z);
    CHECK(r_rej.early_z_rejected);
    CHECK(!r_rej.wrote_color && !r_rej.wrote_z);
    CHECK(r_rej.out_pixel.r == 10u && r_rej.out_pixel.z24 == 1000u);

    auto r_pass = VjGxPeZcompBlender::shade_pixel(st, near_src, dst);
    CHECK(r_pass.passed_z && r_pass.passed_alpha);
    CHECK(!r_pass.early_z_rejected);
    CHECK(r_pass.wrote_color && r_pass.wrote_z);
    CHECK(r_pass.out_pixel.r == 120u && r_pass.out_pixel.z24 == 500u);

    // GREATER Z test
    st.z_func = GxPeCompareOp::Greater;
    auto r_gt = VjGxPeZcompBlender::shade_pixel(st, far_src, dst);
    CHECK(r_gt.passed_z && r_gt.out_pixel.z24 == 2000u);

    // ALWAYS Z test with z_update_enable = false preserves dst Z
    st.z_func = GxPeCompareOp::Always;
    st.z_update_enable = false;
    auto r_aw = VjGxPeZcompBlender::shade_pixel(st, near_src, dst);
    CHECK(r_aw.passed_z && !r_aw.wrote_z && r_aw.out_pixel.z24 == 1000u);
}

void test_dual_alpha_compare_and_dst_alpha() {
    using namespace vj::runtime;
    GxPePipelineState st{};
    st.z_compare_enable = false;
    st.z_comp_before_tex = false;
    st.alpha_comp0 = GxPeCompareOp::GEqual;
    st.alpha_ref0 = 64u;
    st.alpha_logic = GxPeAlphaLogic::And;
    st.alpha_comp1 = GxPeCompareOp::LEqual;
    st.alpha_ref1 = 192u;

    CHECK(VjGxPeZcompBlender::eval_alpha_compare(st, 128u));
    CHECK(!VjGxPeZcompBlender::eval_alpha_compare(st, 32u));
    CHECK(!VjGxPeZcompBlender::eval_alpha_compare(st, 220u));

    st.alpha_logic = GxPeAlphaLogic::Or;
    CHECK(VjGxPeZcompBlender::eval_alpha_compare(st, 32u));  // <= 192
    CHECK(VjGxPeZcompBlender::eval_alpha_compare(st, 220u)); // >= 64

    st.alpha_logic = GxPeAlphaLogic::Xor;
    CHECK(!VjGxPeZcompBlender::eval_alpha_compare(st, 128u)); // both true -> false
    CHECK(VjGxPeZcompBlender::eval_alpha_compare(st, 32u));   // false xor true -> true

    // Destination alpha overwrite
    st.alpha_comp0 = GxPeCompareOp::Always;
    st.alpha_comp1 = GxPeCompareOp::Always;
    st.alpha_logic = GxPeAlphaLogic::And;
    st.dst_alpha_enable = true;
    st.dst_alpha_value = 0x7Fu;
    const GxPePixel src{100u, 150u, 200u, 255u, 0u};
    const GxPePixel dst{0u, 0u, 0u, 0u, 0u};
    auto r = VjGxPeZcompBlender::shade_pixel(st, src, dst);
    CHECK(r.out_pixel.r == 100u && r.out_pixel.a == 0x7Fu);
}

void test_blending_clamping_and_logic_ops() {
    using namespace vj::runtime;
    GxPePipelineState st{};
    st.z_compare_enable = false;

    // Additive blend clamping (One + One)
    st.blend_mode = GxPeBlendMode::Blend;
    st.src_factor = GxPeBlendFactor::One;
    st.dst_factor = GxPeBlendFactor::One;
    const GxPePixel src{200u, 100u, 50u, 255u, 0u};
    const GxPePixel dst{150u, 200u, 10u, 255u, 0u};
    auto r_add = VjGxPeZcompBlender::shade_pixel(st, src, dst);
    CHECK(r_add.out_pixel.r == 255u);
    CHECK(r_add.out_pixel.g == 255u);
    CHECK(r_add.out_pixel.b == 60u);

    // Standard alpha blend (SrcAlpha, InvSrcAlpha) at ~50% alpha (128/255)
    st.src_factor = GxPeBlendFactor::SrcAlpha;
    st.dst_factor = GxPeBlendFactor::InvSrcAlpha;
    const GxPePixel s_half{200u, 0u, 100u, 128u, 0u};
    const GxPePixel d_base{100u, 200u, 100u, 255u, 0u};
    auto r_ab = VjGxPeZcompBlender::shade_pixel(st, s_half, d_base);
    CHECK(r_ab.out_pixel.r >= 149u && r_ab.out_pixel.r <= 151u);
    CHECK(r_ab.out_pixel.g >= 99u && r_ab.out_pixel.g <= 101u);
    CHECK(r_ab.out_pixel.b == 100u);

    // Subtract blend clamping at 0
    st.blend_mode = GxPeBlendMode::Subtract;
    auto r_sub = VjGxPeZcompBlender::shade_pixel(st, src, dst);
    CHECK(r_sub.out_pixel.r == 0u);   // 150 - 200 -> 0
    CHECK(r_sub.out_pixel.g == 100u); // 200 - 100 -> 100
    CHECK(r_sub.out_pixel.b == 0u);   // 10 - 50 -> 0

    // Logic ops: XOR, AND, INV
    st.blend_mode = GxPeBlendMode::Logic;
    st.logic_op = GxPeLogicOp::Xor;
    auto r_xor = VjGxPeZcompBlender::shade_pixel(st, GxPePixel{0xF0u, 0x0Fu, 0xAAu, 0xFFu, 0u},
                                                 GxPePixel{0x0Fu, 0x0Fu, 0x55u, 0x00u, 0u});
    CHECK(r_xor.out_pixel.r == 0xFFu && r_xor.out_pixel.g == 0x00u && r_xor.out_pixel.b == 0xFFu);

    st.logic_op = GxPeLogicOp::And;
    auto r_and = VjGxPeZcompBlender::shade_pixel(st, GxPePixel{0xF0u, 0x3Cu, 0x00u, 0xFFu, 0u},
                                                 GxPePixel{0x3Fu, 0x0Fu, 0xFFu, 0xFFu, 0u});
    CHECK(r_and.out_pixel.r == 0x30u && r_and.out_pixel.g == 0x0Cu && r_and.out_pixel.b == 0x00u);
}

} // namespace

int main() {
    test_z_compare_and_early_reject();
    test_dual_alpha_compare_and_dst_alpha();
    test_blending_clamping_and_logic_ops();

    std::cout << "VjGxPeZcompBlender tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
