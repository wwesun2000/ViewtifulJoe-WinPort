#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace vj::audit::ppc {

// PowerPC 750CL / Gekko GQR0..GQR7 bitfield layout (MSB = bit 0):
//   LD_SCALE: bits  2..7  -> (gqr >> 24) & 0x3F (6-bit signed exponent)
//   LD_TYPE : bits 13..15 -> (gqr >> 16) & 0x07
//   ST_SCALE: bits 18..23 -> (gqr >>  8) & 0x3F (6-bit signed exponent)
//   ST_TYPE : bits 29..31 ->  gqr        & 0x07
enum class QuantType : uint8_t {
    Float32 = 0,
    U8      = 4,
    U16     = 5,
    S8      = 6,
    S16     = 7
};

struct GqrDecoded {
    int8_t    ld_scale = 0;
    QuantType ld_type  = QuantType::Float32;
    int8_t    st_scale = 0;
    QuantType st_type  = QuantType::Float32;
};

constexpr int8_t sign_extend_6(uint32_t v) noexcept {
    const uint32_t m = v & 0x3Fu;
    return static_cast<int8_t>((m & 0x20u) ? (static_cast<int32_t>(m) - 64) : static_cast<int32_t>(m));
}

constexpr int32_t sign_extend_12(uint32_t insn) noexcept {
    uint32_t v = insn & 0xFFFu;
    if (v & 0x800u) {
        v |= 0xFFFFF000u;
    }
    return static_cast<int32_t>(v);
}

constexpr QuantType decode_qtype(uint32_t raw3) noexcept {
    switch (raw3 & 7u) {
        case 4u: return QuantType::U8;
        case 5u: return QuantType::U16;
        case 6u: return QuantType::S8;
        case 7u: return QuantType::S16;
        default: return QuantType::Float32;
    }
}

constexpr GqrDecoded decode_gqr(uint32_t gqr) noexcept {
    GqrDecoded d{};
    d.ld_scale = sign_extend_6(gqr >> 24);
    d.ld_type  = decode_qtype(gqr >> 16);
    d.st_scale = sign_extend_6(gqr >> 8);
    d.st_type  = decode_qtype(gqr);
    return d;
}

constexpr uint32_t encode_gqr(int8_t ld_scale, QuantType ld_type, int8_t st_scale, QuantType st_type) noexcept {
    const uint32_t lds = static_cast<uint32_t>(ld_scale) & 0x3Fu;
    const uint32_t ldt = static_cast<uint32_t>(ld_type) & 0x07u;
    const uint32_t sts = static_cast<uint32_t>(st_scale) & 0x3Fu;
    const uint32_t stt = static_cast<uint32_t>(st_type) & 0x07u;
    return (lds << 24) | (ldt << 16) | (sts << 8) | stt;
}

constexpr uint32_t qtype_byte_size(QuantType qt) noexcept {
    switch (qt) {
        case QuantType::U8:
        case QuantType::S8:  return 1u;
        case QuantType::U16:
        case QuantType::S16: return 2u;
        default:             return 4u;
    }
}

// Bit-exact Gekko dequantization: int_val * 2^(-ld_scale)
inline float dequantize_u8(uint8_t raw, int8_t ld_scale) noexcept {
    return static_cast<float>(static_cast<double>(raw) * std::ldexp(1.0, -static_cast<int>(ld_scale)));
}

inline float dequantize_s8(int8_t raw, int8_t ld_scale) noexcept {
    return static_cast<float>(static_cast<double>(raw) * std::ldexp(1.0, -static_cast<int>(ld_scale)));
}

inline float dequantize_u16(uint16_t raw, int8_t ld_scale) noexcept {
    return static_cast<float>(static_cast<double>(raw) * std::ldexp(1.0, -static_cast<int>(ld_scale)));
}

inline float dequantize_s16(int16_t raw, int8_t ld_scale) noexcept {
    return static_cast<float>(static_cast<double>(raw) * std::ldexp(1.0, -static_cast<int>(ld_scale)));
}

// Fix for PPC-002: double-precision scaling, RTZ truncation, hardware NaN handling:
//   unsigned u8/u16: NaN -> 0
//   signed   s8/s16: NaN -> INT8_MIN (-128) / INT16_MIN (-32768)
inline uint8_t quantize_u8(float val, int8_t st_scale) noexcept {
    if (std::isnan(val)) return 0u;
    const double scaled = static_cast<double>(val) * std::ldexp(1.0, static_cast<int>(st_scale));
    if (scaled <= 0.0) return 0u;
    if (scaled >= 255.0) return 255u;
    return static_cast<uint8_t>(static_cast<int32_t>(scaled));
}

inline int8_t quantize_s8(float val, int8_t st_scale) noexcept {
    if (std::isnan(val)) return static_cast<int8_t>(-128);
    const double scaled = static_cast<double>(val) * std::ldexp(1.0, static_cast<int>(st_scale));
    if (scaled <= -128.0) return static_cast<int8_t>(-128);
    if (scaled >= 127.0) return static_cast<int8_t>(127);
    return static_cast<int8_t>(static_cast<int32_t>(scaled));
}

inline uint16_t quantize_u16(float val, int8_t st_scale) noexcept {
    if (std::isnan(val)) return 0u;
    const double scaled = static_cast<double>(val) * std::ldexp(1.0, static_cast<int>(st_scale));
    if (scaled <= 0.0) return 0u;
    if (scaled >= 65535.0) return 65535u;
    return static_cast<uint16_t>(static_cast<int32_t>(scaled));
}

inline int16_t quantize_s16(float val, int8_t st_scale) noexcept {
    if (std::isnan(val)) return static_cast<int16_t>(-32768);
    const double scaled = static_cast<double>(val) * std::ldexp(1.0, static_cast<int>(st_scale));
    if (scaled <= -32768.0) return static_cast<int16_t>(-32768);
    if (scaled >= 32767.0) return static_cast<int16_t>(32767);
    return static_cast<int16_t>(static_cast<int32_t>(scaled));
}

inline uint16_t load_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
}

inline uint32_t load_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8)  |
           static_cast<uint32_t>(p[3]);
}

inline void store_be16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[1] = static_cast<uint8_t>(v & 0xFFu);
}

inline void store_be32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

// Unified FPR pair adhering to Gekko 750CL coherency (Fix for PPC-001).
struct PairedSingleReg {
    double f   = 0.0;
    float  ps0 = 0.0f;
    float  ps1 = 0.0f;

    void write_double_sync_ps0(double v) noexcept {
        f   = v;
        ps0 = static_cast<float>(v);
    }

    void write_single_broadcast(float v) noexcept {
        f   = static_cast<double>(v);
        ps0 = v;
        ps1 = v;
    }

    void write_ps(float v0, float v1) noexcept {
        ps0 = v0;
        ps1 = v1;
        f   = static_cast<double>(v0);
    }
};

inline void psq_load_mem(const uint8_t* mem_ptr, uint32_t gqr, bool w_bit, PairedSingleReg& dst) noexcept {
    const GqrDecoded g = decode_gqr(gqr);
    auto read_one = [&](const uint8_t* p) -> float {
        switch (g.ld_type) {
            case QuantType::U8:  return dequantize_u8(p[0], g.ld_scale);
            case QuantType::S8:  return dequantize_s8(static_cast<int8_t>(p[0]), g.ld_scale);
            case QuantType::U16: return dequantize_u16(load_be16(p), g.ld_scale);
            case QuantType::S16: return dequantize_s16(static_cast<int16_t>(load_be16(p)), g.ld_scale);
            default: {
                const uint32_t bits = load_be32(p);
                return std::bit_cast<float>(bits);
            }
        }
    };
    const float v0 = read_one(mem_ptr);
    const float v1 = w_bit ? 1.0f : read_one(mem_ptr + qtype_byte_size(g.ld_type));
    dst.write_ps(v0, v1);
}

inline size_t psq_store_mem(uint8_t* mem_ptr, uint32_t gqr, bool w_bit, const PairedSingleReg& src) noexcept {
    const GqrDecoded g = decode_gqr(gqr);
    auto write_one = [&](uint8_t* p, float val) {
        switch (g.st_type) {
            case QuantType::U8:  p[0] = quantize_u8(val, g.st_scale); break;
            case QuantType::S8:  p[0] = static_cast<uint8_t>(quantize_s8(val, g.st_scale)); break;
            case QuantType::U16: store_be16(p, quantize_u16(val, g.st_scale)); break;
            case QuantType::S16: store_be16(p, static_cast<uint16_t>(quantize_s16(val, g.st_scale))); break;
            default:             store_be32(p, std::bit_cast<uint32_t>(val)); break;
        }
    };
    const uint32_t stride = qtype_byte_size(g.st_type);
    write_one(mem_ptr, src.ps0);
    if (!w_bit) {
        write_one(mem_ptr + stride, src.ps1);
        return static_cast<size_t>(stride) * 2u;
    }
    return static_cast<size_t>(stride);
}

// Fix for PPC-003: Fused multiply-add in double precision before single rounding.
inline float fma_single(float a, float c, float b) noexcept {
    return static_cast<float>(std::fma(static_cast<double>(a), static_cast<double>(c), static_cast<double>(b)));
}

inline PairedSingleReg ps_madds0(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(fma_single(a.ps0, c.ps0, b.ps0), fma_single(a.ps1, c.ps0, b.ps1));
    return r;
}

inline PairedSingleReg ps_madds1(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(fma_single(a.ps0, c.ps1, b.ps0), fma_single(a.ps1, c.ps1, b.ps1));
    return r;
}

inline PairedSingleReg ps_madd(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(fma_single(a.ps0, c.ps0, b.ps0), fma_single(a.ps1, c.ps1, b.ps1));
    return r;
}

inline PairedSingleReg ps_msub(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(fma_single(a.ps0, c.ps0, -b.ps0), fma_single(a.ps1, c.ps1, -b.ps1));
    return r;
}

inline PairedSingleReg ps_nmadd(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(-fma_single(a.ps0, c.ps0, b.ps0), -fma_single(a.ps1, c.ps1, b.ps1));
    return r;
}

inline PairedSingleReg ps_nmsub(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(-fma_single(a.ps0, c.ps0, -b.ps0), -fma_single(a.ps1, c.ps1, -b.ps1));
    return r;
}

inline PairedSingleReg ps_merge00(const PairedSingleReg& a, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(a.ps0, b.ps0);
    return r;
}

inline PairedSingleReg ps_merge01(const PairedSingleReg& a, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(a.ps0, b.ps1);
    return r;
}

inline PairedSingleReg ps_merge10(const PairedSingleReg& a, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(a.ps1, b.ps0);
    return r;
}

inline PairedSingleReg ps_merge11(const PairedSingleReg& a, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(a.ps1, b.ps1);
    return r;
}

inline PairedSingleReg ps_sum0(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(static_cast<float>(static_cast<double>(a.ps0) + static_cast<double>(b.ps1)), c.ps1);
    return r;
}

inline PairedSingleReg ps_sum1(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_ps(c.ps0, static_cast<float>(static_cast<double>(a.ps0) + static_cast<double>(b.ps1)));
    return r;
}

inline PairedSingleReg ps_sel(const PairedSingleReg& a, const PairedSingleReg& c, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    const float r0 = (a.ps0 >= 0.0f) ? c.ps0 : b.ps0;
    const float r1 = (a.ps1 >= 0.0f) ? c.ps1 : b.ps1;
    r.write_ps(r0, r1);
    return r;
}

inline PairedSingleReg fsubs_broadcast(const PairedSingleReg& a, const PairedSingleReg& b) noexcept {
    PairedSingleReg r{};
    r.write_single_broadcast(static_cast<float>(a.f - b.f));
    return r;
}

inline void frsp_sync(const PairedSingleReg& src, PairedSingleReg& dst) noexcept {
    const float rounded = static_cast<float>(src.f);
    dst.write_double_sync_ps0(static_cast<double>(rounded));
}

// Fix for PPC-004, PPC-005, PPC-006: FPSCR summary bits, FPCC, mcrfs clearing, and fctiw rounding modes.
constexpr uint32_t kFpscrFxMask   = 0x80000000u; // bit 0
constexpr uint32_t kFpscrFexMask  = 0x40000000u; // bit 1 (read-only summary)
constexpr uint32_t kFpscrVxMask   = 0x20000000u; // bit 2 (read-only summary)
constexpr uint32_t kFpscrOxMask   = 0x10000000u; // bit 3
constexpr uint32_t kFpscrUxMask   = 0x08000000u; // bit 4
constexpr uint32_t kFpscrZxMask   = 0x04000000u; // bit 5
constexpr uint32_t kFpscrXxMask   = 0x02000000u; // bit 6
constexpr uint32_t kFpscrVxBits   = 0x01F80700u; // VXSNAN|VXISI|VXIDI|VXZDZ|VXIMZ|VXVC|VXSOFT|VXSQRT|VXCVI
constexpr uint32_t kFpscrFpccMask = 0x0000F000u; // bits 16..19

constexpr uint32_t fpscr_recompute_summary(uint32_t fpscr) noexcept {
    uint32_t out = fpscr & ~(kFpscrFexMask | kFpscrVxMask);
    const bool vx = (out & kFpscrVxBits) != 0u;
    if (vx) out |= kFpscrVxMask;
    const bool fex =
        (vx && ((out & 0x00000080u) != 0u)) ||                     // VX & VE (bit 24)
        (((out & kFpscrOxMask) != 0u) && ((out & 0x00000040u) != 0u)) || // OX & OE (bit 25)
        (((out & kFpscrUxMask) != 0u) && ((out & 0x00000020u) != 0u)) || // UX & UE (bit 26)
        (((out & kFpscrZxMask) != 0u) && ((out & 0x00000010u) != 0u)) || // ZX & ZE (bit 27)
        (((out & kFpscrXxMask) != 0u) && ((out & 0x00000008u) != 0u));   // XX & XE (bit 28)
    if (fex) out |= kFpscrFexMask;
    return out;
}

constexpr uint32_t fpscr_mtfsf(uint32_t current_fpscr, uint8_t fm, uint32_t src_low32) noexcept {
    uint32_t mask = 0u;
    for (int i = 0; i < 8; ++i) {
        if ((fm >> (7 - i)) & 1u) {
            mask |= (0xFu << ((7 - i) * 4));
        }
    }
    mask &= ~(kFpscrFexMask | kFpscrVxMask);
    const uint32_t merged = (current_fpscr & ~mask) | (src_low32 & mask);
    return fpscr_recompute_summary(merged);
}

constexpr uint8_t fpscr_mcrfs(uint32_t& fpscr, uint32_t crfs) noexcept {
    const uint32_t field = crfs & 7u;
    const uint8_t val = static_cast<uint8_t>((fpscr >> ((7u - field) * 4u)) & 0xFu);
    switch (field) {
        case 0u: fpscr &= ~0x80000000u; break; // FX
        case 1u: fpscr &= ~0x0F000000u; break; // OX, UX, ZX, XX
        case 2u: fpscr &= ~0x00F00000u; break; // VXSNAN, VXISI, VXIDI, VXZDZ
        case 3u: fpscr &= ~0x000C0000u; break; // VXIMZ, VXVC
        case 5u: fpscr &= ~0x00000700u; break; // VXSOFT, VXSQRT, VXCVI
        default: break;
    }
    fpscr = fpscr_recompute_summary(fpscr);
    return val;
}

inline uint8_t fp_compare_and_update_fpscr(double a, double b, uint32_t& fpscr) noexcept {
    uint8_t bits = 0x2u;
    if (std::isnan(a) || std::isnan(b)) bits = 0x1u;
    else if (a < b) bits = 0x8u;
    else if (a > b) bits = 0x4u;
    fpscr = (fpscr & ~kFpscrFpccMask) | (static_cast<uint32_t>(bits) << 12);
    return bits;
}

inline int32_t fctiw_with_rn(double src, uint32_t fpscr) noexcept {
    if (std::isnan(src) || src <= -2147483648.0) {
        return (std::numeric_limits<int32_t>::min)();
    }
    if (src >= 2147483647.0) {
        return (std::numeric_limits<int32_t>::max)();
    }
    double rounded = src;
    switch (fpscr & 3u) {
        case 0u: rounded = std::rint(src);  break; // nearest-even (default IEEE)
        case 1u: rounded = std::trunc(src); break; // toward zero
        case 2u: rounded = std::ceil(src);  break; // toward +inf
        case 3u: rounded = std::floor(src); break; // toward -inf
        default: break;
    }
    if (rounded <= -2147483648.0) return (std::numeric_limits<int32_t>::min)();
    if (rounded >= 2147483647.0)  return (std::numeric_limits<int32_t>::max)();
    return static_cast<int32_t>(rounded);
}

// Fix for PPC-007 & verified integer carry/shift/rotate helpers.
struct IntOpResult {
    uint32_t value = 0u;
    bool     ca    = false;
    uint8_t  cr0   = 0u;
};

constexpr uint8_t compute_cr0(uint32_t val, bool so) noexcept {
    const int32_t sv = static_cast<int32_t>(val);
    uint8_t bits = (sv < 0) ? 0x8u : ((sv > 0) ? 0x4u : 0x2u);
    if (so) bits |= 0x1u;
    return bits;
}

constexpr IntOpResult ppc_srawi(uint32_t rs, uint32_t sh, bool so) noexcept {
    const uint32_t s = sh & 31u;
    const int32_t sv = static_cast<int32_t>(rs);
    IntOpResult out{};
    if (s == 0u) {
        out.value = rs;
        out.ca    = false;
    } else {
        out.value = static_cast<uint32_t>(sv >> s);
        out.ca    = (sv < 0) && ((rs & ((1u << s) - 1u)) != 0u);
    }
    out.cr0 = compute_cr0(out.value, so);
    return out;
}

constexpr IntOpResult ppc_adde(uint32_t ra, uint32_t rb, bool ca_in, bool so) noexcept {
    const uint64_t sum = static_cast<uint64_t>(ra) + static_cast<uint64_t>(rb) + (ca_in ? 1ull : 0ull);
    IntOpResult out{};
    out.value = static_cast<uint32_t>(sum);
    out.ca    = (sum > 0xFFFFFFFFull);
    out.cr0   = compute_cr0(out.value, so);
    return out;
}

constexpr IntOpResult ppc_subfe(uint32_t ra, uint32_t rb, bool ca_in, bool so) noexcept {
    const uint64_t sum = (static_cast<uint64_t>(ra) ^ 0xFFFFFFFFull) + static_cast<uint64_t>(rb) + (ca_in ? 1ull : 0ull);
    IntOpResult out{};
    out.value = static_cast<uint32_t>(sum);
    out.ca    = (sum > 0xFFFFFFFFull);
    out.cr0   = compute_cr0(out.value, so);
    return out;
}

constexpr uint32_t ppc_rotl32(uint32_t x, uint32_t n) noexcept {
    n &= 31u;
    return (n == 0u) ? x : ((x << n) | (x >> (32u - n)));
}

constexpr uint32_t ppc_mask(uint32_t mb, uint32_t me) noexcept {
    const uint32_t m_start = 0xFFFFFFFFu >> (mb & 31u);
    const uint32_t m_end   = 0xFFFFFFFFu << (31u - (me & 31u));
    return (mb <= me) ? (m_start & m_end) : (m_start | m_end);
}

constexpr uint32_t ppc_rlwimi(uint32_t rs, uint32_t ra_in, uint32_t sh, uint32_t mb, uint32_t me) noexcept {
    const uint32_t m = ppc_mask(mb, me);
    return (ppc_rotl32(rs, sh) & m) | (ra_in & ~m);
}

constexpr uint32_t ppc_mullw_safe(uint32_t ra, uint32_t rb) noexcept {
    return static_cast<uint32_t>(static_cast<uint64_t>(ra) * static_cast<uint64_t>(rb));
}

// Fix for HLE-001: Complete volatile register + 16-byte EABI stack frame snapshot for guest callbacks.
struct HleCallbackContextSnapshot {
    uint32_t              r0 = 0u;
    uint32_t              r1 = 0u;
    std::array<uint32_t, 10> r3_to_r12{};
    std::array<double, 14>   f0_to_f13{};
    std::array<float, 14>    ps0_0_to_13{};
    std::array<float, 14>    ps1_0_to_13{};
    uint32_t              fpscr = 0u;
    uint32_t              lr    = 0u;
    uint32_t              ctr   = 0u;
    uint32_t              xer   = 0u;
    uint32_t              cr    = 0u;
    uint32_t              pc    = 0u;

    static constexpr uint32_t compute_aligned_callback_sp(uint32_t current_sp) noexcept {
        return (current_sp - 16u) & ~0xFu;
    }
};

} // namespace vj::audit::ppc
