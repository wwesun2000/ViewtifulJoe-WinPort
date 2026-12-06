#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Gekko PowerPC IEEE-754 FPU,
// FPSCR Rounding Modes, FPRF Classification & FMA/Reciprocal Validator
// Uses distinct FpuIeee* identifiers to coexist cleanly with vj_ppc_runtime.hpp.
// ============================================================================

#include <cstdint>

#include "runtime/vj_ppc_runtime.hpp"

namespace vj::runtime {

// PowerPC FPSCR bit masks (bit 0 = MSB .. bit 31 = LSB)
inline constexpr uint32_t kFpuIeeeFpscrFx      = (uint32_t{1u} << 31u);
inline constexpr uint32_t kFpuIeeeFpscrFex     = (uint32_t{1u} << 30u);
inline constexpr uint32_t kFpuIeeeFpscrVx      = (uint32_t{1u} << 29u);
inline constexpr uint32_t kFpuIeeeFpscrOx      = (uint32_t{1u} << 28u);
inline constexpr uint32_t kFpuIeeeFpscrUx      = (uint32_t{1u} << 27u);
inline constexpr uint32_t kFpuIeeeFpscrZx      = (uint32_t{1u} << 26u);
inline constexpr uint32_t kFpuIeeeFpscrXx      = (uint32_t{1u} << 25u);
inline constexpr uint32_t kFpuIeeeFpscrVxSnan  = (uint32_t{1u} << 24u);
inline constexpr uint32_t kFpuIeeeFpscrVxIsi   = (uint32_t{1u} << 23u);
inline constexpr uint32_t kFpuIeeeFpscrVxIdi   = (uint32_t{1u} << 22u);
inline constexpr uint32_t kFpuIeeeFpscrVxZdz   = (uint32_t{1u} << 21u);
inline constexpr uint32_t kFpuIeeeFpscrVxImz   = (uint32_t{1u} << 20u);
inline constexpr uint32_t kFpuIeeeFpscrVxCvi   = (uint32_t{1u} << 8u);
inline constexpr uint32_t kFpuIeeeFpscrVxSqrt  = (uint32_t{1u} << 9u);
inline constexpr uint32_t kFpuIeeeFpscrFprfMask = 0x0001F000u;
inline constexpr uint32_t kFpuIeeeFpscrRnMask   = 0x00000003u;

enum class FpuIeeeRoundingMode : uint8_t {
    Nearest = 0u,      // RN: Round to Nearest Even
    TowardZero = 1u,   // RZ: Round toward Zero
    TowardPosInf = 2u, // RP: Round toward +Infinity
    TowardNegInf = 3u  // RM: Round toward -Infinity
};

enum class FpuIeeeFprfClass : uint8_t {
    QNaN       = 0x11u, // C=1, FU=1
    NegInf     = 0x09u, // FL=1, FU=1
    NegNormal  = 0x08u, // FL=1
    NegDenorm  = 0x18u, // C=1, FL=1
    NegZero    = 0x12u, // C=1, FE=1
    PosZero    = 0x02u, // FE=1
    PosDenorm  = 0x14u, // C=1, FG=1
    PosNormal  = 0x04u, // FG=1
    PosInf     = 0x05u  // FG=1, FU=1
};

struct FpuIeeeOpResult {
    double value = 0.0;
    uint64_t raw_bits = 0ull;
    FpuIeeeFprfClass fprf = FpuIeeeFprfClass::PosZero;
    uint32_t new_fpscr = 0u;
    bool exception_raised = false;
};

struct FpuIeeeIntConvResult {
    int32_t int_value = 0;
    uint64_t fpr_raw_bits = 0ull;
    uint32_t new_fpscr = 0u;
    bool invalid_conversion = false;
};

class VjPpcFpFpuIeee {
public:
    static constexpr uint64_t kCanonicalQNaNBits = 0x7FF8000000000000ull;
    static constexpr uint64_t kDoubleQuietBit    = 0x0008000000000000ull;
    static constexpr uint64_t kDoubleExpMask     = 0x7FF0000000000000ull;
    static constexpr uint64_t kDoubleFracMask    = 0x000FFFFFFFFFFFFFull;
    static constexpr uint64_t kDoubleSignMask    = (uint64_t{1ull} << 63u);

    // ---- Bit / NaN / Classification Helpers ----
    [[nodiscard]] static uint64_t double_to_bits(double v) noexcept;
    [[nodiscard]] static double bits_to_double(uint64_t bits) noexcept;
    [[nodiscard]] static bool is_nan_bits(uint64_t bits) noexcept;
    [[nodiscard]] static bool is_snan_bits(uint64_t bits) noexcept;
    [[nodiscard]] static bool is_qnan_bits(uint64_t bits) noexcept;
    [[nodiscard]] static bool is_inf_bits(uint64_t bits) noexcept;
    [[nodiscard]] static bool is_zero_bits(uint64_t bits) noexcept;
    [[nodiscard]] static bool is_neg_zero(double v) noexcept;
    [[nodiscard]] static double quieten_nan(double v) noexcept;
    [[nodiscard]] static FpuIeeeFprfClass classify_fprf(double v) noexcept;

    // ---- FPSCR Control Helpers ----
    static void set_rounding_mode(PPCContext& ctx, FpuIeeeRoundingMode mode) noexcept;
    [[nodiscard]] static FpuIeeeRoundingMode get_rounding_mode(const PPCContext& ctx) noexcept;
    static void update_fprf(PPCContext& ctx, double v) noexcept;
    static void raise_fpscr_flag(PPCContext& ctx, uint32_t flag_mask) noexcept;
    static void clear_fpscr_exceptions(PPCContext& ctx) noexcept;

    // ---- Core Arithmetic & FMA ----
    [[nodiscard]] FpuIeeeOpResult fadd(PPCContext& ctx, double a, double b, bool single_prec = false, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeOpResult fsub(PPCContext& ctx, double a, double b, bool single_prec = false, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeOpResult fmul(PPCContext& ctx, double a, double c, bool single_prec = false, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeOpResult fdiv(PPCContext& ctx, double a, double b, bool single_prec = false, bool rc = false) const noexcept;

    [[nodiscard]] FpuIeeeOpResult fmadd(PPCContext& ctx, double a, double c, double b, bool single_prec = false, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeOpResult fmsub(PPCContext& ctx, double a, double c, double b, bool single_prec = false, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeOpResult fnmadd(PPCContext& ctx, double a, double c, double b, bool single_prec = false, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeOpResult fnmsub(PPCContext& ctx, double a, double c, double b, bool single_prec = false, bool rc = false) const noexcept;

    [[nodiscard]] FpuIeeeOpResult fmadds(PPCContext& ctx, double a, double c, double b, bool rc = false) const noexcept {
        return fmadd(ctx, a, c, b, true, rc);
    }
    [[nodiscard]] FpuIeeeOpResult fnmsubs(PPCContext& ctx, double a, double c, double b, bool rc = false) const noexcept {
        return fnmsub(ctx, a, c, b, true, rc);
    }

    // ---- Reciprocal Estimates, Rounding & Conversions ----
    [[nodiscard]] FpuIeeeOpResult fres(PPCContext& ctx, double b, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeOpResult frsqrte(PPCContext& ctx, double b, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeOpResult frsp(PPCContext& ctx, double b, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeIntConvResult fctiwz(PPCContext& ctx, double b, bool rc = false) const noexcept;
    [[nodiscard]] FpuIeeeIntConvResult fctiw(PPCContext& ctx, double b, bool rc = false) const noexcept;

    // ---- Register-File Helper ----
    static void store_fpr(PPCContext& ctx, uint32_t frd, double val, bool single_prec) noexcept;

private:
    [[nodiscard]] FpuIeeeOpResult finalize_op(
        PPCContext& ctx,
        double val,
        bool single_prec,
        bool rc,
        bool raised
    ) const noexcept;
    [[nodiscard]] FpuIeeeOpResult execute_fma_core(
        PPCContext& ctx,
        double a,
        double c,
        double b,
        bool sub_b,
        bool negate_res,
        bool single_prec,
        bool rc
    ) const noexcept;
};

} // namespace vj::runtime
