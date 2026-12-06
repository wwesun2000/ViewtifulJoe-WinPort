#include "decompiled/vj_lift_sdk_ieee_math_libc.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace vj::decompiled {

namespace {

constexpr double kPiOver2 = 1.57079632679489661923;

inline bool validate_ctx(void* user_ctx, IeeeMathLibcLiftContext*& out_ctx) noexcept {
    if (!user_ctx) return false;
    auto* ctx = static_cast<IeeeMathLibcLiftContext*>(user_ctx);
    if (!ctx->cpu || !ctx->mem) return false;
    out_ctx = ctx;
    return true;
}

inline int32_t finish_call(IeeeMathLibcLiftContext* ctx, int32_t rc = 0) noexcept {
    if (ctx->stats) ++ctx->stats->total_calls;
    ctx->cpu->pc = ctx->cpu->lr & 0xFFFFFFFCu;
    return rc;
}

inline void set_f64_ret(vj::runtime::PPCContext& cpu, double v) noexcept {
    cpu.f[1] = v;
    cpu.ps0[1] = static_cast<float>(v);
}

inline void set_f32_ret(vj::runtime::PPCContext& cpu, float v) noexcept {
    cpu.f[1] = static_cast<double>(v);
    cpu.ps0[1] = v;
}

// ============================================================================
// Double-Precision IEEE-754 Math Handlers
// ============================================================================

int32_t h_pow(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::pow(c->cpu->f[1], c->cpu->f[2]));
    return finish_call(c);
}

int32_t h_sqrt(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::sqrt(c->cpu->f[1]));
    return finish_call(c);
}

int32_t h_cos(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::cos(c->cpu->f[1]));
    return finish_call(c);
}

int32_t h_fabs(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::fabs(c->cpu->f[1]));
    return finish_call(c);
}

int32_t h_sin(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::sin(c->cpu->f[1]));
    return finish_call(c);
}

int32_t h_scalbn(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::scalbn(c->cpu->f[1], static_cast<int>(static_cast<int32_t>(c->cpu->r[3]))));
    return finish_call(c);
}

int32_t h_kernel_cos(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::cos(c->cpu->f[1] + c->cpu->f[2]));
    return finish_call(c);
}

int32_t h_kernel_sin(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    const double y = (c->cpu->r[3] != 0u) ? c->cpu->f[2] : 0.0;
    set_f64_ret(*c->cpu, std::sin(c->cpu->f[1] + y));
    return finish_call(c);
}

int32_t h_ieee754_rem_pio2(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    const double x = c->cpu->f[1];
    const double q = std::nearbyint(x / kPiOver2);
    const double rem = x - q * kPiOver2;
    const uint32_t y_va = c->cpu->r[3];
    if (y_va != 0u && c->mem->is_valid_range(y_va, 16u)) {
        c->mem->write_f64(y_va + 0u, rem);
        c->mem->write_f64(y_va + 8u, 0.0);
    }
    c->cpu->r[3] = static_cast<uint32_t>(static_cast<int32_t>(q));
    return finish_call(c);
}

int32_t h_copysign(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::copysign(c->cpu->f[1], c->cpu->f[2]));
    return finish_call(c);
}

int32_t h_kernel_rem_pio2(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    const uint32_t y_va = c->cpu->r[4];
    if (y_va != 0u && c->mem->is_valid_range(y_va, 16u)) {
        c->mem->write_f64(y_va + 0u, 0.0);
        c->mem->write_f64(y_va + 8u, 0.0);
    }
    c->cpu->r[3] = 0u;
    return finish_call(c);
}

int32_t h_floor(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::floor(c->cpu->f[1]));
    return finish_call(c);
}

int32_t h_fmod(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::fmod(c->cpu->f[1], c->cpu->f[2]));
    return finish_call(c);
}

int32_t h_log10(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::log10(c->cpu->f[1]));
    return finish_call(c);
}

int32_t h_log(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f64_calls;
    set_f64_ret(*c->cpu, std::log(c->cpu->f[1]));
    return finish_call(c);
}

// ============================================================================
// Single-Precision IEEE-754 Math Handlers
// ============================================================================

int32_t h_acosf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::acos(static_cast<float>(c->cpu->f[1])));
    return finish_call(c);
}

int32_t h_atan2f(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::atan2(static_cast<float>(c->cpu->f[1]), static_cast<float>(c->cpu->f[2])));
    return finish_call(c);
}

int32_t h_sqrtf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::sqrt(static_cast<float>(c->cpu->f[1])));
    return finish_call(c);
}

int32_t h_atanf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::atan(static_cast<float>(c->cpu->f[1])));
    return finish_call(c);
}

int32_t h_cosf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::cos(static_cast<float>(c->cpu->f[1])));
    return finish_call(c);
}

int32_t h_fabsf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::fabs(static_cast<float>(c->cpu->f[1])));
    return finish_call(c);
}

int32_t h_sinf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::sin(static_cast<float>(c->cpu->f[1])));
    return finish_call(c);
}

int32_t h_kernel_cosf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::cos(static_cast<float>(c->cpu->f[1] + c->cpu->f[2])));
    return finish_call(c);
}

int32_t h_kernel_sinf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    const float y = (c->cpu->r[3] != 0u) ? static_cast<float>(c->cpu->f[2]) : 0.0f;
    set_f32_ret(*c->cpu, std::sin(static_cast<float>(c->cpu->f[1]) + y));
    return finish_call(c);
}

int32_t h_ieee754_rem_pio2f(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    const double x = static_cast<float>(c->cpu->f[1]);
    const double q = std::nearbyint(x / kPiOver2);
    const float rem = static_cast<float>(x - q * kPiOver2);
    const uint32_t y_va = c->cpu->r[3];
    if (y_va != 0u && c->mem->is_valid_range(y_va, 8u)) {
        c->mem->write_f32(y_va + 0u, rem);
        c->mem->write_f32(y_va + 4u, 0.0f);
    }
    c->cpu->r[3] = static_cast<uint32_t>(static_cast<int32_t>(q));
    return finish_call(c);
}

int32_t h_kernel_rem_pio2f(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    const uint32_t y_va = c->cpu->r[4];
    if (y_va != 0u && c->mem->is_valid_range(y_va, 8u)) {
        c->mem->write_f32(y_va + 0u, 0.0f);
        c->mem->write_f32(y_va + 4u, 0.0f);
    }
    c->cpu->r[3] = 0u;
    return finish_call(c);
}

int32_t h_floorf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::floor(static_cast<float>(c->cpu->f[1])));
    return finish_call(c);
}

int32_t h_scalbnf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::scalbn(static_cast<float>(c->cpu->f[1]), static_cast<int>(static_cast<int32_t>(c->cpu->r[3]))));
    return finish_call(c);
}

int32_t h_copysignf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::copysign(static_cast<float>(c->cpu->f[1]), static_cast<float>(c->cpu->f[2])));
    return finish_call(c);
}

int32_t h_powf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::pow(static_cast<float>(c->cpu->f[1]), static_cast<float>(c->cpu->f[2])));
    return finish_call(c);
}

int32_t h_tanf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    set_f32_ret(*c->cpu, std::tan(static_cast<float>(c->cpu->f[1])));
    return finish_call(c);
}

int32_t h_kernel_tanf(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->ieee_f32_calls;
    const float t = std::tan(static_cast<float>(c->cpu->f[1] + c->cpu->f[2]));
    const int32_t iy = static_cast<int32_t>(c->cpu->r[3]);
    set_f32_ret(*c->cpu, (iy < 0 && std::fabs(t) > 1e-12f) ? (-1.0f / t) : t);
    return finish_call(c);
}

// ============================================================================
// EABI 64-bit Integer Division/Modulo & GPR Save/Restore Handlers
// ============================================================================

inline uint64_t pack_u64_be_regs(uint32_t hi, uint32_t lo) noexcept {
    return (static_cast<uint64_t>(hi) << 32u) | static_cast<uint64_t>(lo);
}

inline void write_u64_ret(vj::runtime::PPCContext& cpu, uint64_t val) noexcept {
    cpu.r[3] = static_cast<uint32_t>(val >> 32u);
    cpu.r[4] = static_cast<uint32_t>(val & 0xFFFFFFFFu);
}

int32_t h_moddi3(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->eabi_calls;
    const int64_t a = static_cast<int64_t>(pack_u64_be_regs(c->cpu->r[3], c->cpu->r[4]));
    const int64_t b = static_cast<int64_t>(pack_u64_be_regs(c->cpu->r[5], c->cpu->r[6]));
    if (b == 0) {
        if (c->stats) ++c->stats->div_by_zero_hits;
        write_u64_ret(*c->cpu, 0u);
        return finish_call(c);
    }
    const int64_t rem = (a == (-9223372036854775807LL - 1LL) && b == -1LL) ? 0LL : (a % b);
    write_u64_ret(*c->cpu, static_cast<uint64_t>(rem));
    return finish_call(c);
}

int32_t h_udivdi3(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->eabi_calls;
    const uint64_t a = pack_u64_be_regs(c->cpu->r[3], c->cpu->r[4]);
    const uint64_t b = pack_u64_be_regs(c->cpu->r[5], c->cpu->r[6]);
    if (b == 0u) {
        if (c->stats) ++c->stats->div_by_zero_hits;
        write_u64_ret(*c->cpu, 0u);
        return finish_call(c);
    }
    write_u64_ret(*c->cpu, a / b);
    return finish_call(c);
}

int32_t h_umoddi3(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->eabi_calls;
    const uint64_t a = pack_u64_be_regs(c->cpu->r[3], c->cpu->r[4]);
    const uint64_t b = pack_u64_be_regs(c->cpu->r[5], c->cpu->r[6]);
    if (b == 0u) {
        if (c->stats) ++c->stats->div_by_zero_hits;
        write_u64_ret(*c->cpu, 0u);
        return finish_call(c);
    }
    write_u64_ret(*c->cpu, a % b);
    return finish_call(c);
}

// PowerPC EABI _savegpr_N: stores rN..r31 at [r11 - 4*(32-N)] .. [r11 - 4]
template <uint32_t StartReg>
int32_t h_savegpr(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->eabi_calls;
    const uint32_t base = c->cpu->r[11];
    for (uint32_t reg = StartReg; reg < 32u; ++reg) {
        const uint32_t off = (32u - reg) * 4u;
        if (!c->mem->write_u32(base - off, c->cpu->r[reg])) return finish_call(c, -2);
    }
    return finish_call(c);
}

template <uint32_t StartReg>
int32_t h_restgpr(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->eabi_calls;
    const uint32_t base = c->cpu->r[11];
    for (uint32_t reg = StartReg; reg < 32u; ++reg) {
        const uint32_t off = (32u - reg) * 4u;
        if (!c->mem->is_valid_range(base - off, 4u)) return finish_call(c, -2);
        c->cpu->r[reg] = c->mem->read_u32(base - off);
    }
    return finish_call(c);
}

// ============================================================================
// C Memory & String Runtime Handlers
// ============================================================================

int32_t h_memcpy(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_mem_calls;
    const uint32_t dst = c->cpu->r[3];
    const uint32_t src = c->cpu->r[4];
    const uint32_t len = c->cpu->r[5];
    if (len > 0u) {
        if (!c->mem->is_valid_range(dst, len) || !c->mem->is_valid_range(src, len)) {
            return finish_call(c, -2);
        }
        std::vector<uint8_t> tmp(len, uint8_t{0});
        c->mem->read_bytes(src, tmp.data(), len);
        c->mem->write_bytes(dst, tmp.data(), len);
    }
    c->cpu->r[3] = dst;
    return finish_call(c);
}

int32_t h_memmove(void* u, uint32_t, uint32_t) noexcept {
    return h_memcpy(u, 0u, 0u);
}

int32_t h_memset(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_mem_calls;
    const uint32_t dst = c->cpu->r[3];
    const uint8_t fill_byte = static_cast<uint8_t>(c->cpu->r[4] & 0xFFu);
    const uint32_t len = c->cpu->r[5];
    if (len > 0u) {
        if (!c->mem->is_valid_range(dst, len)) return finish_call(c, -2);
        std::vector<uint8_t> buf(len, fill_byte);
        c->mem->write_bytes(dst, buf.data(), len);
    }
    c->cpu->r[3] = dst;
    return finish_call(c);
}

int32_t h_memcmp(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_mem_calls;
    const uint32_t a = c->cpu->r[3];
    const uint32_t b = c->cpu->r[4];
    const uint32_t len = c->cpu->r[5];
    if (len > 0u && (!c->mem->is_valid_range(a, len) || !c->mem->is_valid_range(b, len))) {
        return finish_call(c, -2);
    }
    int32_t diff = 0;
    for (uint32_t i = 0u; i < len; ++i) {
        const uint8_t ba = c->mem->read_u8(a + i);
        const uint8_t bb = c->mem->read_u8(b + i);
        if (ba != bb) {
            diff = static_cast<int32_t>(ba) - static_cast<int32_t>(bb);
            break;
        }
    }
    c->cpu->r[3] = static_cast<uint32_t>(diff);
    return finish_call(c);
}

int32_t h_strlen(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_str_calls;
    const uint32_t s = c->cpu->r[3];
    uint32_t n = 0u;
    constexpr uint32_t kMaxScan = 65536u;
    while (n < kMaxScan && c->mem->is_valid_range(s + n, 1u) && c->mem->read_u8(s + n) != 0u) {
        ++n;
    }
    c->cpu->r[3] = n;
    return finish_call(c);
}

int32_t h_strcmp(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_str_calls;
    const uint32_t a = c->cpu->r[3];
    const uint32_t b = c->cpu->r[4];
    int32_t diff = 0;
    for (uint32_t i = 0u; i < 65536u; ++i) {
        const uint8_t ca = c->mem->read_u8(a + i);
        const uint8_t cb = c->mem->read_u8(b + i);
        if (ca != cb || ca == 0u) {
            diff = static_cast<int32_t>(ca) - static_cast<int32_t>(cb);
            break;
        }
    }
    c->cpu->r[3] = static_cast<uint32_t>(diff);
    return finish_call(c);
}

int32_t h_strncmp(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_str_calls;
    const uint32_t a = c->cpu->r[3];
    const uint32_t b = c->cpu->r[4];
    const uint32_t limit = c->cpu->r[5];
    int32_t diff = 0;
    for (uint32_t i = 0u; i < limit; ++i) {
        const uint8_t ca = c->mem->read_u8(a + i);
        const uint8_t cb = c->mem->read_u8(b + i);
        if (ca != cb || ca == 0u) {
            diff = static_cast<int32_t>(ca) - static_cast<int32_t>(cb);
            break;
        }
    }
    c->cpu->r[3] = static_cast<uint32_t>(diff);
    return finish_call(c);
}

int32_t h_str_copy(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_str_calls;
    const uint32_t dst = c->cpu->r[3];
    const uint32_t src = c->cpu->r[4];
    for (uint32_t i = 0u; i < 65536u; ++i) {
        if (!c->mem->is_valid_range(src + i, 1u) || !c->mem->is_valid_range(dst + i, 1u)) {
            return finish_call(c, -2);
        }
        const uint8_t ch = c->mem->read_u8(src + i);
        c->mem->write_u8(dst + i, ch);
        if (ch == 0u) break;
    }
    c->cpu->r[3] = dst;
    return finish_call(c);
}

int32_t h_strncpy(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_str_calls;
    const uint32_t dst = c->cpu->r[3];
    const uint32_t src = c->cpu->r[4];
    const uint32_t limit = c->cpu->r[5];
    bool ended = false;
    for (uint32_t i = 0u; i < limit; ++i) {
        if (!c->mem->is_valid_range(dst + i, 1u)) return finish_call(c, -2);
        if (!ended) {
            const uint8_t ch = c->mem->read_u8(src + i);
            c->mem->write_u8(dst + i, ch);
            if (ch == 0u) ended = true;
        } else {
            c->mem->write_u8(dst + i, 0u);
        }
    }
    c->cpu->r[3] = dst;
    return finish_call(c);
}

// Safe guest-memory formatter supporting %d, %i, %u, %x, %X, %s, %c, %%
int32_t h_fmt_buffer(void* u, uint32_t, uint32_t) noexcept {
    IeeeMathLibcLiftContext* c = nullptr;
    if (!validate_ctx(u, c)) return -1;
    if (c->stats) ++c->stats->libc_str_calls;
    const uint32_t dst_va = c->cpu->r[3];
    const uint32_t fmt_va = c->cpu->r[4];
    if (!c->mem->is_valid_range(dst_va, 1u) || !c->mem->is_valid_range(fmt_va, 1u)) {
        return finish_call(c, -2);
    }
    const std::string fmt = c->mem->read_cstring(fmt_va, 512u);
    std::string out;
    out.reserve(fmt.size() + 32u);
    uint32_t gpr_idx = 5u;
    auto next_gpr = [&]() -> uint32_t {
        if (gpr_idx <= 10u) return c->cpu->r[gpr_idx++];
        return 0u;
    };
    for (size_t i = 0u; i < fmt.size(); ++i) {
        if (fmt[i] != '%' || i + 1u >= fmt.size()) {
            out.push_back(fmt[i]);
            continue;
        }
        ++i;
        // Skip optional width/zero-pad digits
        char pad_char = ' ';
        int width = 0;
        if (fmt[i] == '0') {
            pad_char = '0';
            ++i;
        }
        while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9') {
            width = width * 10 + (fmt[i] - '0');
            ++i;
        }
        if (i >= fmt.size()) break;
        const char spec = fmt[i];
        char tmp[64]{};
        std::string piece;
        if (spec == '%') {
            piece = "%";
        } else if (spec == 'd' || spec == 'i') {
            std::snprintf(tmp, sizeof(tmp), "%d", static_cast<int>(static_cast<int32_t>(next_gpr())));
            piece = tmp;
        } else if (spec == 'u') {
            std::snprintf(tmp, sizeof(tmp), "%u", static_cast<unsigned int>(next_gpr()));
            piece = tmp;
        } else if (spec == 'x') {
            std::snprintf(tmp, sizeof(tmp), "%x", static_cast<unsigned int>(next_gpr()));
            piece = tmp;
        } else if (spec == 'X') {
            std::snprintf(tmp, sizeof(tmp), "%X", static_cast<unsigned int>(next_gpr()));
            piece = tmp;
        } else if (spec == 'c') {
            piece.push_back(static_cast<char>(next_gpr() & 0xFFu));
        } else if (spec == 's') {
            const uint32_t str_va = next_gpr();
            piece = (str_va != 0u) ? c->mem->read_cstring(str_va, 256u) : "(null)";
        } else {
            piece.push_back('%');
            piece.push_back(spec);
        }
        if (width > 0 && static_cast<int>(piece.size()) < width) {
            out.append(static_cast<size_t>(width - static_cast<int>(piece.size())), pad_char);
        }
        out.append(piece);
    }
    if (!c->mem->is_valid_range(dst_va, out.size() + 1u)) return finish_call(c, -2);
    if (!out.empty()) c->mem->write_bytes(dst_va, out.data(), out.size());
    c->mem->write_u8(dst_va + static_cast<uint32_t>(out.size()), 0u);
    c->cpu->r[3] = static_cast<uint32_t>(out.size());
    return finish_call(c);
}

struct HookBinding {
    uint32_t         ppc_va;
    const char*      unit_name;
    const char*      symbol_name;
    LiftedDispatchFn fn;
};

constexpr HookBinding kBindings[] = {
    // Double-precision IEEE-754
    { ieee_math_libc_addrs::kPow,             "e_powIEEE.o",       "pow",                &h_pow },
    { ieee_math_libc_addrs::kSqrt,            "e_sqrtIEEE.o",      "sqrt",               &h_sqrt },
    { ieee_math_libc_addrs::kCos,             "s_cosIEEE.o",       "cos",                &h_cos },
    { ieee_math_libc_addrs::kFabs,            "s_fabsIEEE.o",      "fabs",               &h_fabs },
    { ieee_math_libc_addrs::kSin,             "s_sinIEEE.o",       "sin",                &h_sin },
    { ieee_math_libc_addrs::kScalbn,          "s_scalbnIEEE.o",    "scalbn",             &h_scalbn },
    { ieee_math_libc_addrs::kKernelCos,       "k_cosIEEE.o",       "__kernel_cos",       &h_kernel_cos },
    { ieee_math_libc_addrs::kKernelSin,       "k_sinIEEE.o",       "__kernel_sin",       &h_kernel_sin },
    { ieee_math_libc_addrs::kIeee754RemPio2,  "e_rem_pio2IEEE.o",  "__ieee754_rem_pio2", &h_ieee754_rem_pio2 },
    { ieee_math_libc_addrs::kCopysign,        "s_copysignIEEE.o",  "copysign",           &h_copysign },
    { ieee_math_libc_addrs::kKernelRemPio2,   "k_rem_pio2IEEE.o",  "__kernel_rem_pio2",  &h_kernel_rem_pio2 },
    { ieee_math_libc_addrs::kFloor,           "s_floorIEEE.o",     "floor",              &h_floor },
    { ieee_math_libc_addrs::kFmod,            "e_fmodIEEE.o",      "fmod",               &h_fmod },
    { ieee_math_libc_addrs::kLog10,           "e_log10IEEE.o",     "log10",              &h_log10 },
    { ieee_math_libc_addrs::kLog,             "e_logIEEE.o",       "log",                &h_log },
    // Single-precision IEEE-754
    { ieee_math_libc_addrs::kAcosf,           "ef_acosIEEE.o",     "acosf",              &h_acosf },
    { ieee_math_libc_addrs::kAtan2f,          "ef_atan2IEEE.o",    "atan2f",             &h_atan2f },
    { ieee_math_libc_addrs::kSqrtf,           "ef_sqrtIEEE.o",     "sqrtf",              &h_sqrtf },
    { ieee_math_libc_addrs::kAtanf,           "sf_atanIEEE.o",     "atanf",              &h_atanf },
    { ieee_math_libc_addrs::kCosf,            "sf_cosIEEE.o",      "cosf",               &h_cosf },
    { ieee_math_libc_addrs::kFabsf,           "sf_fabsIEEE.o",     "fabsf",              &h_fabsf },
    { ieee_math_libc_addrs::kSinf,            "sf_sinIEEE.o",      "sinf",               &h_sinf },
    { ieee_math_libc_addrs::kKernelCosf,      "kf_cosIEEE.o",      "__kernel_cosf",      &h_kernel_cosf },
    { ieee_math_libc_addrs::kKernelSinf,      "kf_sinIEEE.o",      "__kernel_sinf",      &h_kernel_sinf },
    { ieee_math_libc_addrs::kIeee754RemPio2f, "ef_rem_pio2IEEE.o", "__ieee754_rem_pio2f",&h_ieee754_rem_pio2f },
    { ieee_math_libc_addrs::kKernelRemPio2f,  "kf_rem_pio2IEEE.o", "__kernel_rem_pio2f", &h_kernel_rem_pio2f },
    { ieee_math_libc_addrs::kFloorf,          "sf_floorIEEE.o",    "floorf",             &h_floorf },
    { ieee_math_libc_addrs::kScalbnf,         "sf_scalbnIEEE.o",   "scalbnf",            &h_scalbnf },
    { ieee_math_libc_addrs::kCopysignf,       "sf_copysignIEEE.o", "copysignf",          &h_copysignf },
    { ieee_math_libc_addrs::kPowf,            "ef_powIEEE.o",      "powf",               &h_powf },
    { ieee_math_libc_addrs::kTanf,            "sf_tanIEEE.o",      "tanf",               &h_tanf },
    { ieee_math_libc_addrs::kKernelTanf,      "kf_tanIEEE.o",      "__kernel_tanf",      &h_kernel_tanf },
    // EABI 64-bit div/mod & GPR save/restore
    { ieee_math_libc_addrs::kModdi3,          "_moddi3.o",         "__moddi3",           &h_moddi3 },
    { ieee_math_libc_addrs::kUdivdi3,         "_udivdi3.o",        "__udivdi3",          &h_udivdi3 },
    { ieee_math_libc_addrs::kUmoddi3,         "_umoddi3.o",        "__umoddi3",          &h_umoddi3 },
    { ieee_math_libc_addrs::kSaveGpr19,       "eabi.o",            "_savegpr_19",        &h_savegpr<19u> },
    { ieee_math_libc_addrs::kSaveGpr21,       "eabi.o",            "_savegpr_21",        &h_savegpr<21u> },
    { ieee_math_libc_addrs::kSaveGpr26,       "eabi.o",            "_savegpr_26",        &h_savegpr<26u> },
    { ieee_math_libc_addrs::kRestGpr19,       "eabi.o",            "_restgpr_19",        &h_restgpr<19u> },
    { ieee_math_libc_addrs::kRestGpr21,       "eabi.o",            "_restgpr_21",        &h_restgpr<21u> },
    { ieee_math_libc_addrs::kRestGpr26,       "eabi.o",            "_restgpr_26",        &h_restgpr<26u> },
    // C memory & string runtime
    { ieee_math_libc_addrs::kFmtSprintf,      "sprintf.obj",       "libc_fmt_buf",       &h_fmt_buffer },
    { ieee_math_libc_addrs::kMemcpy,          "memcpy.obj",        "memcpy",             &h_memcpy },
    { ieee_math_libc_addrs::kMemset,          "memset.obj",        "memset",             &h_memset },
    { ieee_math_libc_addrs::kStrcmp,          "strcmp.obj",        "strcmp",             &h_strcmp },
    { ieee_math_libc_addrs::kStrCopy,         "strcpy.obj",        "libc_str_copy",      &h_str_copy },
    { ieee_math_libc_addrs::kStrlen,          "strlen.obj",        "strlen",             &h_strlen },
    { ieee_math_libc_addrs::kMemcmp,          "memcmp.obj",        "memcmp",             &h_memcmp },
    { ieee_math_libc_addrs::kMemmove,         "memmove.obj",       "memmove",            &h_memmove },
    { ieee_math_libc_addrs::kStrncmp,         "strncmp.obj",       "strncmp",            &h_strncmp },
    { ieee_math_libc_addrs::kStrncpy,         "strncpy.obj",       "strncpy",            &h_strncpy },
};

constexpr IeeeMathLibcVerifiedSymbolEntry kVerifiedTable[] = {
    { ieee_math_libc_addrs::kPow,             "e_powIEEE.o",       "pow" },
    { ieee_math_libc_addrs::kSqrt,            "e_sqrtIEEE.o",      "sqrt" },
    { ieee_math_libc_addrs::kCos,             "s_cosIEEE.o",       "cos" },
    { ieee_math_libc_addrs::kFabs,            "s_fabsIEEE.o",      "fabs" },
    { ieee_math_libc_addrs::kSin,             "s_sinIEEE.o",       "sin" },
    { ieee_math_libc_addrs::kScalbn,          "s_scalbnIEEE.o",    "scalbn" },
    { ieee_math_libc_addrs::kKernelCos,       "k_cosIEEE.o",       "__kernel_cos" },
    { ieee_math_libc_addrs::kKernelSin,       "k_sinIEEE.o",       "__kernel_sin" },
    { ieee_math_libc_addrs::kIeee754RemPio2,  "e_rem_pio2IEEE.o",  "__ieee754_rem_pio2" },
    { ieee_math_libc_addrs::kCopysign,        "s_copysignIEEE.o",  "copysign" },
    { ieee_math_libc_addrs::kKernelRemPio2,   "k_rem_pio2IEEE.o",  "__kernel_rem_pio2" },
    { ieee_math_libc_addrs::kFloor,           "s_floorIEEE.o",     "floor" },
    { ieee_math_libc_addrs::kFmod,            "e_fmodIEEE.o",      "fmod" },
    { ieee_math_libc_addrs::kLog10,           "e_log10IEEE.o",     "log10" },
    { ieee_math_libc_addrs::kLog,             "e_logIEEE.o",       "log" },
    { ieee_math_libc_addrs::kAcosf,           "ef_acosIEEE.o",     "acosf" },
    { ieee_math_libc_addrs::kAtan2f,          "ef_atan2IEEE.o",    "atan2f" },
    { ieee_math_libc_addrs::kSqrtf,           "ef_sqrtIEEE.o",     "sqrtf" },
    { ieee_math_libc_addrs::kAtanf,           "sf_atanIEEE.o",     "atanf" },
    { ieee_math_libc_addrs::kCosf,            "sf_cosIEEE.o",      "cosf" },
    { ieee_math_libc_addrs::kFabsf,           "sf_fabsIEEE.o",     "fabsf" },
    { ieee_math_libc_addrs::kSinf,            "sf_sinIEEE.o",      "sinf" },
    { ieee_math_libc_addrs::kKernelCosf,      "kf_cosIEEE.o",      "__kernel_cosf" },
    { ieee_math_libc_addrs::kKernelSinf,      "kf_sinIEEE.o",      "__kernel_sinf" },
    { ieee_math_libc_addrs::kIeee754RemPio2f, "ef_rem_pio2IEEE.o", "__ieee754_rem_pio2f" },
    { ieee_math_libc_addrs::kKernelRemPio2f,  "kf_rem_pio2IEEE.o", "__kernel_rem_pio2f" },
    { ieee_math_libc_addrs::kFloorf,          "sf_floorIEEE.o",    "floorf" },
    { ieee_math_libc_addrs::kScalbnf,         "sf_scalbnIEEE.o",   "scalbnf" },
    { ieee_math_libc_addrs::kCopysignf,       "sf_copysignIEEE.o", "copysignf" },
    { ieee_math_libc_addrs::kPowf,            "ef_powIEEE.o",      "powf" },
    { ieee_math_libc_addrs::kTanf,            "sf_tanIEEE.o",      "tanf" },
    { ieee_math_libc_addrs::kKernelTanf,      "kf_tanIEEE.o",      "__kernel_tanf" },
    { ieee_math_libc_addrs::kModdi3,          "_moddi3.o",         "__moddi3" },
    { ieee_math_libc_addrs::kUdivdi3,         "_udivdi3.o",        "__udivdi3" },
    { ieee_math_libc_addrs::kUmoddi3,         "_umoddi3.o",        "__umoddi3" },
    { ieee_math_libc_addrs::kSaveGpr19,       "eabi.o",            "_savegpr_19" },
    { ieee_math_libc_addrs::kSaveGpr21,       "eabi.o",            "_savegpr_21" },
    { ieee_math_libc_addrs::kSaveGpr26,       "eabi.o",            "_savegpr_26" },
    { ieee_math_libc_addrs::kRestGpr19,       "eabi.o",            "_restgpr_19" },
    { ieee_math_libc_addrs::kRestGpr21,       "eabi.o",            "_restgpr_21" },
    { ieee_math_libc_addrs::kRestGpr26,       "eabi.o",            "_restgpr_26" },
    { ieee_math_libc_addrs::kFmtSprintf,      "sprintf.obj",       "libc_fmt_buf" },
    { ieee_math_libc_addrs::kMemcpy,          "memcpy.obj",        "memcpy" },
    { ieee_math_libc_addrs::kMemset,          "memset.obj",        "memset" },
    { ieee_math_libc_addrs::kStrcmp,          "strcmp.obj",        "strcmp" },
    { ieee_math_libc_addrs::kStrCopy,         "strcpy.obj",        "libc_str_copy" },
    { ieee_math_libc_addrs::kStrlen,          "strlen.obj",        "strlen" },
    { ieee_math_libc_addrs::kMemcmp,          "memcmp.obj",        "memcmp" },
    { ieee_math_libc_addrs::kMemmove,         "memmove.obj",       "memmove" },
    { ieee_math_libc_addrs::kStrncmp,         "strncmp.obj",       "strncmp" },
    { ieee_math_libc_addrs::kStrncpy,         "strncpy.obj",       "strncpy" },
};

} // namespace

IeeeMathLibcRegistrationResult register_ieee_math_libc_hooks(
    DecompDispatchRegistry& reg,
    bool allow_override) {
    IeeeMathLibcRegistrationResult res{};
    for (const auto& b : kBindings) {
        ++res.total_attempted;
        const DispatchRegisterStatus st = reg.register_handler(b.ppc_va, b.symbol_name, b.fn, allow_override);
        if (st == DispatchRegisterStatus::Ok) {
            ++res.registered_count;
        } else {
            ++res.failed_count;
        }
    }
    return res;
}

const IeeeMathLibcVerifiedSymbolEntry* ieee_math_libc_verified_symbols(size_t& out_count) noexcept {
    out_count = sizeof(kVerifiedTable) / sizeof(kVerifiedTable[0]);
    return kVerifiedTable;
}

} // namespace vj::decompiled
