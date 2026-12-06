#include "runtime/vj_ppc_fp_fpu_ieee.hpp"

#include <bit>
#include <cfenv>
#include <cmath>
#include <limits>

namespace vj::runtime {

namespace {

class ScopedHostRoundingMode {
public:
    explicit ScopedHostRoundingMode(FpuIeeeRoundingMode mode) noexcept
        : prev_mode_(std::fegetround()) {
        int fe_mode = FE_TONEAREST;
        switch (mode) {
            case FpuIeeeRoundingMode::Nearest:      fe_mode = FE_TONEAREST; break;
            case FpuIeeeRoundingMode::TowardZero:   fe_mode = FE_TOWARDZERO; break;
            case FpuIeeeRoundingMode::TowardPosInf: fe_mode = FE_UPWARD; break;
            case FpuIeeeRoundingMode::TowardNegInf: fe_mode = FE_DOWNWARD; break;
        }
        (void)std::fesetround(fe_mode);
    }

    ~ScopedHostRoundingMode() noexcept {
        (void)std::fesetround(prev_mode_);
    }

    ScopedHostRoundingMode(const ScopedHostRoundingMode&) = delete;
    ScopedHostRoundingMode& operator=(const ScopedHostRoundingMode&) = delete;

private:
    int prev_mode_ = FE_TONEAREST;
};

constexpr uint32_t kAllVxBits =
    kFpuIeeeFpscrVxSnan | kFpuIeeeFpscrVxIsi | kFpuIeeeFpscrVxIdi |
    kFpuIeeeFpscrVxZdz | kFpuIeeeFpscrVxImz | kFpuIeeeFpscrVxCvi |
    kFpuIeeeFpscrVxSqrt;

} // namespace

uint64_t VjPpcFpFpuIeee::double_to_bits(double v) noexcept {
    return std::bit_cast<uint64_t>(v);
}

double VjPpcFpFpuIeee::bits_to_double(uint64_t bits) noexcept {
    return std::bit_cast<double>(bits);
}

bool VjPpcFpFpuIeee::is_nan_bits(uint64_t bits) noexcept {
    return ((bits & kDoubleExpMask) == kDoubleExpMask) && ((bits & kDoubleFracMask) != 0ull);
}

bool VjPpcFpFpuIeee::is_snan_bits(uint64_t bits) noexcept {
    return is_nan_bits(bits) && ((bits & kDoubleQuietBit) == 0ull);
}

bool VjPpcFpFpuIeee::is_qnan_bits(uint64_t bits) noexcept {
    return is_nan_bits(bits) && ((bits & kDoubleQuietBit) != 0ull);
}

bool VjPpcFpFpuIeee::is_inf_bits(uint64_t bits) noexcept {
    return ((bits & kDoubleExpMask) == kDoubleExpMask) && ((bits & kDoubleFracMask) == 0ull);
}

bool VjPpcFpFpuIeee::is_zero_bits(uint64_t bits) noexcept {
    return (bits & ~kDoubleSignMask) == 0ull;
}

bool VjPpcFpFpuIeee::is_neg_zero(double v) noexcept {
    return double_to_bits(v) == kDoubleSignMask;
}

double VjPpcFpFpuIeee::quieten_nan(double v) noexcept {
    const uint64_t bits = double_to_bits(v);
    if (!is_nan_bits(bits)) {
        return bits_to_double(kCanonicalQNaNBits);
    }
    return bits_to_double(bits | kDoubleQuietBit);
}

FpuIeeeFprfClass VjPpcFpFpuIeee::classify_fprf(double v) noexcept {
    const uint64_t bits = double_to_bits(v);
    const bool neg = (bits & kDoubleSignMask) != 0ull;
    const uint64_t exp = bits & kDoubleExpMask;
    const uint64_t frac = bits & kDoubleFracMask;

    if (exp == kDoubleExpMask) {
        if (frac != 0ull) {
            return FpuIeeeFprfClass::QNaN;
        }
        return neg ? FpuIeeeFprfClass::NegInf : FpuIeeeFprfClass::PosInf;
    }
    if (exp == 0ull) {
        if (frac == 0ull) {
            return neg ? FpuIeeeFprfClass::NegZero : FpuIeeeFprfClass::PosZero;
        }
        return neg ? FpuIeeeFprfClass::NegDenorm : FpuIeeeFprfClass::PosDenorm;
    }
    return neg ? FpuIeeeFprfClass::NegNormal : FpuIeeeFprfClass::PosNormal;
}

void VjPpcFpFpuIeee::set_rounding_mode(PPCContext& ctx, FpuIeeeRoundingMode mode) noexcept {
    ctx.fpscr = (ctx.fpscr & ~kFpuIeeeFpscrRnMask) | (static_cast<uint32_t>(mode) & kFpuIeeeFpscrRnMask);
}

FpuIeeeRoundingMode VjPpcFpFpuIeee::get_rounding_mode(const PPCContext& ctx) noexcept {
    return static_cast<FpuIeeeRoundingMode>(ctx.fpscr & kFpuIeeeFpscrRnMask);
}

void VjPpcFpFpuIeee::update_fprf(PPCContext& ctx, double v) noexcept {
    const uint32_t code = static_cast<uint32_t>(classify_fprf(v)) & 0x1Fu;
    ctx.fpscr = (ctx.fpscr & ~kFpuIeeeFpscrFprfMask) | (code << 12u);
}

void VjPpcFpFpuIeee::raise_fpscr_flag(PPCContext& ctx, uint32_t flag_mask) noexcept {
    if (flag_mask == 0u) {
        return;
    }
    ctx.fpscr |= flag_mask;
    ctx.fpscr |= kFpuIeeeFpscrFx;
    if ((ctx.fpscr & kAllVxBits) != 0u) {
        ctx.fpscr |= kFpuIeeeFpscrVx;
    }
}

void VjPpcFpFpuIeee::clear_fpscr_exceptions(PPCContext& ctx) noexcept {
    const uint32_t keep_mask = kFpuIeeeFpscrFprfMask | kFpuIeeeFpscrRnMask;
    ctx.fpscr &= keep_mask;
}

void VjPpcFpFpuIeee::store_fpr(PPCContext& ctx, uint32_t frd, double val, bool single_prec) noexcept {
    const uint32_t idx = frd & 31u;
    if (single_prec) {
        const float fval = static_cast<float>(val);
        ctx.ps0[idx] = fval;
        ctx.ps1[idx] = fval;
        ctx.f[idx] = static_cast<double>(fval);
    } else {
        ctx.f[idx] = val;
        ctx.ps0[idx] = static_cast<float>(val);
    }
}

FpuIeeeOpResult VjPpcFpFpuIeee::finalize_op(
    PPCContext& ctx,
    double val,
    bool single_prec,
    bool rc,
    bool raised
) const noexcept {
    double final_val = val;
    if (single_prec && !is_nan_bits(double_to_bits(val))) {
        const float fval = static_cast<float>(val);
        final_val = static_cast<double>(fval);
    }
    update_fprf(ctx, final_val);
    if (rc) {
        ctx.update_cr1_from_fpscr();
    }
    FpuIeeeOpResult res{};
    res.value = final_val;
    res.raw_bits = double_to_bits(final_val);
    res.fprf = classify_fprf(final_val);
    res.new_fpscr = ctx.fpscr;
    res.exception_raised = raised;
    return res;
}

FpuIeeeOpResult VjPpcFpFpuIeee::fadd(
    PPCContext& ctx, double a, double b, bool single_prec, bool rc
) const noexcept {
    const uint64_t ba = double_to_bits(a);
    const uint64_t bb = double_to_bits(b);
    bool raised = false;

    if (is_nan_bits(ba) || is_nan_bits(bb)) {
        if (is_snan_bits(ba) || is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
            raised = true;
        }
        const double q = is_nan_bits(ba) ? quieten_nan(a) : quieten_nan(b);
        return finalize_op(ctx, q, single_prec, rc, raised);
    }
    if (is_inf_bits(ba) && is_inf_bits(bb) && ((ba ^ bb) & kDoubleSignMask) != 0ull) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxIsi);
        return finalize_op(ctx, bits_to_double(kCanonicalQNaNBits), single_prec, rc, true);
    }

    ScopedHostRoundingMode guard(get_rounding_mode(ctx));
    volatile double va = a;
    volatile double vb = b;
    const double sum = va + vb;
    return finalize_op(ctx, sum, single_prec, rc, raised);
}

FpuIeeeOpResult VjPpcFpFpuIeee::fsub(
    PPCContext& ctx, double a, double b, bool single_prec, bool rc
) const noexcept {
    const uint64_t ba = double_to_bits(a);
    const uint64_t bb = double_to_bits(b);
    bool raised = false;

    if (is_nan_bits(ba) || is_nan_bits(bb)) {
        if (is_snan_bits(ba) || is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
            raised = true;
        }
        const double q = is_nan_bits(ba) ? quieten_nan(a) : quieten_nan(b);
        return finalize_op(ctx, q, single_prec, rc, raised);
    }
    if (is_inf_bits(ba) && is_inf_bits(bb) && ((ba ^ bb) & kDoubleSignMask) == 0ull) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxIsi);
        return finalize_op(ctx, bits_to_double(kCanonicalQNaNBits), single_prec, rc, true);
    }

    ScopedHostRoundingMode guard(get_rounding_mode(ctx));
    volatile double va = a;
    volatile double vb = b;
    const double diff = va - vb;
    return finalize_op(ctx, diff, single_prec, rc, raised);
}

FpuIeeeOpResult VjPpcFpFpuIeee::fmul(
    PPCContext& ctx, double a, double c, bool single_prec, bool rc
) const noexcept {
    const uint64_t ba = double_to_bits(a);
    const uint64_t bc = double_to_bits(c);
    bool raised = false;

    if (is_nan_bits(ba) || is_nan_bits(bc)) {
        if (is_snan_bits(ba) || is_snan_bits(bc)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
            raised = true;
        }
        const double q = is_nan_bits(ba) ? quieten_nan(a) : quieten_nan(c);
        return finalize_op(ctx, q, single_prec, rc, raised);
    }
    if ((is_inf_bits(ba) && is_zero_bits(bc)) || (is_zero_bits(ba) && is_inf_bits(bc))) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxImz);
        return finalize_op(ctx, bits_to_double(kCanonicalQNaNBits), single_prec, rc, true);
    }

    ScopedHostRoundingMode guard(get_rounding_mode(ctx));
    volatile double va = a;
    volatile double vc = c;
    const double prod = va * vc;
    return finalize_op(ctx, prod, single_prec, rc, raised);
}

FpuIeeeOpResult VjPpcFpFpuIeee::fdiv(
    PPCContext& ctx, double a, double b, bool single_prec, bool rc
) const noexcept {
    const uint64_t ba = double_to_bits(a);
    const uint64_t bb = double_to_bits(b);
    bool raised = false;

    if (is_nan_bits(ba) || is_nan_bits(bb)) {
        if (is_snan_bits(ba) || is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
            raised = true;
        }
        const double q = is_nan_bits(ba) ? quieten_nan(a) : quieten_nan(b);
        return finalize_op(ctx, q, single_prec, rc, raised);
    }
    if (is_zero_bits(ba) && is_zero_bits(bb)) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxZdz);
        return finalize_op(ctx, bits_to_double(kCanonicalQNaNBits), single_prec, rc, true);
    }
    if (is_inf_bits(ba) && is_inf_bits(bb)) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxIdi);
        return finalize_op(ctx, bits_to_double(kCanonicalQNaNBits), single_prec, rc, true);
    }
    if (is_zero_bits(bb)) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrZx);
        const uint64_t sign = (ba ^ bb) & kDoubleSignMask;
        return finalize_op(ctx, bits_to_double(sign | kDoubleExpMask), single_prec, rc, true);
    }

    ScopedHostRoundingMode guard(get_rounding_mode(ctx));
    volatile double va = a;
    volatile double vb = b;
    const double quot = va / vb;
    return finalize_op(ctx, quot, single_prec, rc, raised);
}

FpuIeeeOpResult VjPpcFpFpuIeee::execute_fma_core(
    PPCContext& ctx,
    double a,
    double c,
    double b,
    bool sub_b,
    bool negate_res,
    bool single_prec,
    bool rc
) const noexcept {
    const uint64_t ba = double_to_bits(a);
    const uint64_t bc = double_to_bits(c);
    const uint64_t bb = double_to_bits(b);
    bool raised = false;

    // PowerPC NaN propagation priority for FMA: A -> B -> C (or A -> C -> B; A first, SNaN checked on all).
    if (is_nan_bits(ba) || is_nan_bits(bc) || is_nan_bits(bb)) {
        if (is_snan_bits(ba) || is_snan_bits(bc) || is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
            raised = true;
        }
        double q = bits_to_double(kCanonicalQNaNBits);
        if (is_nan_bits(ba)) {
            q = quieten_nan(a);
        } else if (is_nan_bits(bb)) {
            q = quieten_nan(b);
        } else {
            q = quieten_nan(c);
        }
        return finalize_op(ctx, q, single_prec, rc, raised);
    }

    if ((is_inf_bits(ba) && is_zero_bits(bc)) || (is_zero_bits(ba) && is_inf_bits(bc))) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxImz);
        return finalize_op(ctx, bits_to_double(kCanonicalQNaNBits), single_prec, rc, true);
    }

    const double b_eff = sub_b ? -b : b;
    const uint64_t bb_eff = double_to_bits(b_eff);
    if ((is_inf_bits(ba) || is_inf_bits(bc)) && is_inf_bits(bb_eff)) {
        const uint64_t prod_sign = (ba ^ bc) & kDoubleSignMask;
        const uint64_t b_sign = bb_eff & kDoubleSignMask;
        if (prod_sign != b_sign) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxIsi);
            return finalize_op(ctx, bits_to_double(kCanonicalQNaNBits), single_prec, rc, true);
        }
    }

    ScopedHostRoundingMode guard(get_rounding_mode(ctx));
    double r = std::fma(a, c, b_eff);
    if (negate_res && !is_nan_bits(double_to_bits(r))) {
        r = -r;
    }
    return finalize_op(ctx, r, single_prec, rc, raised);
}

FpuIeeeOpResult VjPpcFpFpuIeee::fmadd(
    PPCContext& ctx, double a, double c, double b, bool single_prec, bool rc
) const noexcept {
    return execute_fma_core(ctx, a, c, b, false, false, single_prec, rc);
}

FpuIeeeOpResult VjPpcFpFpuIeee::fmsub(
    PPCContext& ctx, double a, double c, double b, bool single_prec, bool rc
) const noexcept {
    return execute_fma_core(ctx, a, c, b, true, false, single_prec, rc);
}

FpuIeeeOpResult VjPpcFpFpuIeee::fnmadd(
    PPCContext& ctx, double a, double c, double b, bool single_prec, bool rc
) const noexcept {
    return execute_fma_core(ctx, a, c, b, false, true, single_prec, rc);
}

FpuIeeeOpResult VjPpcFpFpuIeee::fnmsub(
    PPCContext& ctx, double a, double c, double b, bool single_prec, bool rc
) const noexcept {
    return execute_fma_core(ctx, a, c, b, true, true, single_prec, rc);
}

FpuIeeeOpResult VjPpcFpFpuIeee::fres(PPCContext& ctx, double b, bool rc) const noexcept {
    const uint64_t bb = double_to_bits(b);
    if (is_nan_bits(bb)) {
        bool raised = false;
        if (is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
            raised = true;
        }
        return finalize_op(ctx, quieten_nan(b), true, rc, raised);
    }
    if (is_zero_bits(bb)) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrZx);
        const uint64_t sign = bb & kDoubleSignMask;
        return finalize_op(ctx, bits_to_double(sign | kDoubleExpMask), true, rc, true);
    }
    if (is_inf_bits(bb)) {
        const uint64_t sign = bb & kDoubleSignMask;
        return finalize_op(ctx, bits_to_double(sign), true, rc, false);
    }
    const float est = static_cast<float>(1.0 / b);
    return finalize_op(ctx, static_cast<double>(est), true, rc, false);
}

FpuIeeeOpResult VjPpcFpFpuIeee::frsqrte(PPCContext& ctx, double b, bool rc) const noexcept {
    const uint64_t bb = double_to_bits(b);
    if (is_nan_bits(bb)) {
        bool raised = false;
        if (is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
            raised = true;
        }
        return finalize_op(ctx, quieten_nan(b), false, rc, raised);
    }
    if (is_zero_bits(bb)) {
        raise_fpscr_flag(ctx, kFpuIeeeFpscrZx);
        const uint64_t sign = bb & kDoubleSignMask;
        return finalize_op(ctx, bits_to_double(sign | kDoubleExpMask), false, rc, true);
    }
    if ((bb & kDoubleSignMask) != 0ull) {
        // Negative non-zero input raises VXSQRT and returns canonical QNaN
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSqrt);
        return finalize_op(ctx, bits_to_double(kCanonicalQNaNBits), false, rc, true);
    }
    if (is_inf_bits(bb)) {
        return finalize_op(ctx, 0.0, false, rc, false);
    }
    const double est = 1.0 / std::sqrt(b);
    return finalize_op(ctx, est, false, rc, false);
}

FpuIeeeOpResult VjPpcFpFpuIeee::frsp(PPCContext& ctx, double b, bool rc) const noexcept {
    const uint64_t bb = double_to_bits(b);
    if (is_nan_bits(bb)) {
        bool raised = false;
        if (is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
            raised = true;
        }
        return finalize_op(ctx, quieten_nan(b), true, rc, raised);
    }
    ScopedHostRoundingMode guard(get_rounding_mode(ctx));
    volatile double vb = b;
    const float rounded = static_cast<float>(vb);
    return finalize_op(ctx, static_cast<double>(rounded), true, rc, false);
}

FpuIeeeIntConvResult VjPpcFpFpuIeee::fctiwz(PPCContext& ctx, double b, bool rc) const noexcept {
    FpuIeeeIntConvResult res{};
    const uint64_t bb = double_to_bits(b);
    int32_t out_i32 = 0;

    if (is_nan_bits(bb)) {
        if (is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
        }
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxCvi);
        out_i32 = std::numeric_limits<int32_t>::min();
        res.invalid_conversion = true;
    } else if (b >= 2147483647.0) {
        if (b > 2147483647.0) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxCvi);
            res.invalid_conversion = true;
        }
        out_i32 = std::numeric_limits<int32_t>::max();
    } else if (b <= -2147483648.0) {
        if (b < -2147483648.0) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxCvi);
            res.invalid_conversion = true;
        }
        out_i32 = std::numeric_limits<int32_t>::min();
    } else {
        out_i32 = static_cast<int32_t>(std::trunc(b));
    }

    if (rc) {
        ctx.update_cr1_from_fpscr();
    }
    res.int_value = out_i32;
    res.fpr_raw_bits = 0xFFF8000000000000ull | static_cast<uint64_t>(static_cast<uint32_t>(out_i32));
    res.new_fpscr = ctx.fpscr;
    return res;
}

FpuIeeeIntConvResult VjPpcFpFpuIeee::fctiw(PPCContext& ctx, double b, bool rc) const noexcept {
    FpuIeeeIntConvResult res{};
    const uint64_t bb = double_to_bits(b);
    int32_t out_i32 = 0;

    if (is_nan_bits(bb)) {
        if (is_snan_bits(bb)) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxSnan);
        }
        raise_fpscr_flag(ctx, kFpuIeeeFpscrVxCvi);
        out_i32 = std::numeric_limits<int32_t>::min();
        res.invalid_conversion = true;
    } else {
        ScopedHostRoundingMode guard(get_rounding_mode(ctx));
        const double rounded = std::rint(b);
        if (rounded > 2147483647.0) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxCvi);
            out_i32 = std::numeric_limits<int32_t>::max();
            res.invalid_conversion = true;
        } else if (rounded < -2147483648.0) {
            raise_fpscr_flag(ctx, kFpuIeeeFpscrVxCvi);
            out_i32 = std::numeric_limits<int32_t>::min();
            res.invalid_conversion = true;
        } else {
            out_i32 = static_cast<int32_t>(rounded);
        }
    }

    if (rc) {
        ctx.update_cr1_from_fpscr();
    }
    res.int_value = out_i32;
    res.fpr_raw_bits = 0xFFF8000000000000ull | static_cast<uint64_t>(static_cast<uint32_t>(out_i32));
    res.new_fpscr = ctx.fpscr;
    return res;
}

} // namespace vj::runtime
