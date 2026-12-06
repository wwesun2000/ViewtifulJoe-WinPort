#include "runtime/vj_ppc_fp_fpu_ieee.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>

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

void test_rounding_modes_and_fprf() {
    using namespace vj::runtime;
    VjPpcFpFpuIeee fpu;
    PPCContext ctx{};

    // Test rounding directions on frsp of 1.0 + 2^-24 + 2^-25 (between 1.0f and nextafter(1.0f))
    // Specifically 1.0 + 2^-25 is strictly > 1.0f and < 1.0f + 2^-23.
    const double mid_pos = 1.0 + std::ldexp(1.0, -25);
    const float f_one = 1.0f;
    const float f_next = std::nextafter(1.0f, 2.0f);

    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::Nearest);
    auto r_rn = fpu.frsp(ctx, mid_pos, false);
    CHECK(static_cast<float>(r_rn.value) == f_one);
    CHECK(r_rn.fprf == FpuIeeeFprfClass::PosNormal);

    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::TowardPosInf);
    auto r_rp = fpu.frsp(ctx, mid_pos, false);
    CHECK(static_cast<float>(r_rp.value) == f_next);

    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::TowardNegInf);
    auto r_rm = fpu.frsp(ctx, -mid_pos, false);
    CHECK(static_cast<float>(r_rm.value) == -f_next);
    CHECK(r_rm.fprf == FpuIeeeFprfClass::NegNormal);

    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::TowardZero);
    auto r_rz = fpu.frsp(ctx, -mid_pos, false);
    CHECK(static_cast<float>(r_rz.value) == -f_one);

    // Negative zero preservation: -0.0 + -0.0 = -0.0; +0.0 + -0.0 = +0.0 (RN), -0.0 (RM)
    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::Nearest);
    auto nz1 = fpu.fadd(ctx, -0.0, -0.0, false, false);
    CHECK(VjPpcFpFpuIeee::is_neg_zero(nz1.value));
    CHECK(nz1.fprf == FpuIeeeFprfClass::NegZero);

    auto pz1 = fpu.fadd(ctx, 0.0, -0.0, false, false);
    CHECK(!VjPpcFpFpuIeee::is_neg_zero(pz1.value));
    CHECK(pz1.fprf == FpuIeeeFprfClass::PosZero);

    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::TowardNegInf);
    auto nz2 = fpu.fadd(ctx, 0.0, -0.0, false, false);
    CHECK(VjPpcFpFpuIeee::is_neg_zero(nz2.value));

    // Multiplication sign of zero: -5.0 * +0.0 = -0.0
    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::Nearest);
    auto nz3 = fpu.fmul(ctx, -5.0, 0.0, false, false);
    CHECK(VjPpcFpFpuIeee::is_neg_zero(nz3.value));

    // Denormal FPRF classification
    const double pos_denorm = std::numeric_limits<double>::denorm_min();
    CHECK(VjPpcFpFpuIeee::classify_fprf(pos_denorm) == FpuIeeeFprfClass::PosDenorm);
    CHECK(VjPpcFpFpuIeee::classify_fprf(-pos_denorm) == FpuIeeeFprfClass::NegDenorm);
}

void test_fma_and_nan_payloads() {
    using namespace vj::runtime;
    VjPpcFpFpuIeee fpu;
    PPCContext ctx{};
    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::Nearest);

    // fmadds: a * c + b in single precision
    auto r1 = fpu.fmadds(ctx, 2.5, 4.0, -3.0, false);
    CHECK(r1.value == 7.0);
    CHECK(!r1.exception_raised);

    // fnmsubs: -(a * c - b)
    auto r2 = fpu.fnmsubs(ctx, 3.0, 5.0, 2.0, false);
    CHECK(r2.value == -13.0);

    // FMA precision advantage: (1.0 + 2^-26) * (1.0 - 2^-26) - 1.0 == -2^-52 (not 0)
    const double a = 1.0 + std::ldexp(1.0, -26);
    const double c = 1.0 - std::ldexp(1.0, -26);
    auto r_fma = fpu.fmsub(ctx, a, c, 1.0, false, false);
    CHECK(r_fma.value == -std::ldexp(1.0, -52));

    // SNaN payload quietening and VXSNAN/FX/VX/CR1 propagation
    const uint64_t snan_bits = 0x7FF0000000001234ull;
    const double snan = VjPpcFpFpuIeee::bits_to_double(snan_bits);
    CHECK(VjPpcFpFpuIeee::is_snan_bits(snan_bits));
    auto r_snan = fpu.fadd(ctx, snan, 1.0, false, true);
    CHECK(VjPpcFpFpuIeee::is_qnan_bits(r_snan.raw_bits));
    CHECK((r_snan.raw_bits & 0x0000FFFFFFFFFFFFull) == 0x1234ull);
    CHECK((ctx.fpscr & kFpuIeeeFpscrVxSnan) != 0u);
    CHECK((ctx.fpscr & kFpuIeeeFpscrVx) != 0u);
    CHECK((ctx.fpscr & kFpuIeeeFpscrFx) != 0u);
    CHECK(r_snan.fprf == FpuIeeeFprfClass::QNaN);
    CHECK((ctx.cr[1] & 0x8u) != 0u); // FX bit propagated to CR1

    // Inf - Inf raises VXISI; 0 * Inf raises VXIMZ; 0 / 0 raises VXZDZ; 1 / 0 raises ZX
    VjPpcFpFpuIeee::clear_fpscr_exceptions(ctx);
    const double pinf = std::numeric_limits<double>::infinity();
    auto r_isi = fpu.fsub(ctx, pinf, pinf, false, false);
    CHECK(r_isi.exception_raised && (ctx.fpscr & kFpuIeeeFpscrVxIsi) != 0u);

    VjPpcFpFpuIeee::clear_fpscr_exceptions(ctx);
    auto r_imz = fpu.fmul(ctx, 0.0, pinf, false, false);
    CHECK(r_imz.exception_raised && (ctx.fpscr & kFpuIeeeFpscrVxImz) != 0u);

    VjPpcFpFpuIeee::clear_fpscr_exceptions(ctx);
    auto r_zdz = fpu.fdiv(ctx, 0.0, 0.0, false, false);
    CHECK(r_zdz.exception_raised && (ctx.fpscr & kFpuIeeeFpscrVxZdz) != 0u);

    VjPpcFpFpuIeee::clear_fpscr_exceptions(ctx);
    auto r_zx = fpu.fdiv(ctx, -1.0, 0.0, false, false);
    CHECK(r_zx.exception_raised && (ctx.fpscr & kFpuIeeeFpscrZx) != 0u);
    CHECK(r_zx.fprf == FpuIeeeFprfClass::NegInf);
}

void test_reciprocals_and_fctiwz() {
    using namespace vj::runtime;
    VjPpcFpFpuIeee fpu;
    PPCContext ctx{};

    // fres accuracy within 1/256 (0.0039) and edge cases
    auto re1 = fpu.fres(ctx, 4.0, false);
    CHECK(std::fabs(re1.value - 0.25) < 1e-5);
    auto re_neg_zero = fpu.fres(ctx, -0.0, false);
    CHECK(re_neg_zero.fprf == FpuIeeeFprfClass::NegInf);
    CHECK((ctx.fpscr & kFpuIeeeFpscrZx) != 0u);
    auto re_inf = fpu.fres(ctx, -std::numeric_limits<double>::infinity(), false);
    CHECK(VjPpcFpFpuIeee::is_neg_zero(re_inf.value));

    // frsqrte accuracy within 1/32 and negative input VXSQRT
    VjPpcFpFpuIeee::clear_fpscr_exceptions(ctx);
    auto rs1 = fpu.frsqrte(ctx, 9.0, false);
    CHECK(std::fabs(rs1.value - (1.0 / 3.0)) < 1e-5);
    auto rs_neg = fpu.frsqrte(ctx, -4.0, false);
    CHECK(rs_neg.exception_raised && (ctx.fpscr & kFpuIeeeFpscrVxSqrt) != 0u);
    CHECK(rs_neg.fprf == FpuIeeeFprfClass::QNaN);

    // fctiwz truncation toward zero, clamping, and NaN handling
    VjPpcFpFpuIeee::clear_fpscr_exceptions(ctx);
    auto c1 = fpu.fctiwz(ctx, -3.9, false);
    CHECK(c1.int_value == -3 && !c1.invalid_conversion);
    CHECK(static_cast<uint32_t>(c1.fpr_raw_bits & 0xFFFFFFFFull) == static_cast<uint32_t>(-3));

    auto c2 = fpu.fctiwz(ctx, 1e12, false);
    CHECK(c2.int_value == std::numeric_limits<int32_t>::max());
    CHECK(c2.invalid_conversion && (ctx.fpscr & kFpuIeeeFpscrVxCvi) != 0u);

    VjPpcFpFpuIeee::clear_fpscr_exceptions(ctx);
    auto c3 = fpu.fctiwz(ctx, -1e12, false);
    CHECK(c3.int_value == std::numeric_limits<int32_t>::min());
    CHECK(c3.invalid_conversion);

    // fctiw respects rounding mode (TowardPosInf: 2.1 -> 3)
    VjPpcFpFpuIeee::set_rounding_mode(ctx, FpuIeeeRoundingMode::TowardPosInf);
    auto c4 = fpu.fctiw(ctx, 2.1, false);
    CHECK(c4.int_value == 3 && !c4.invalid_conversion);

    // store_fpr mirrors single-precision into ps0/ps1/f
    VjPpcFpFpuIeee::store_fpr(ctx, 5u, 1.5, true);
    CHECK(ctx.ps0[5] == 1.5f && ctx.ps1[5] == 1.5f && ctx.f[5] == 1.5);
}

} // namespace

int main() {
    test_rounding_modes_and_fprf();
    test_fma_and_nan_payloads();
    test_reciprocals_and_fctiwz();

    std::cout << "VjPpcFpFpuIeee tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
