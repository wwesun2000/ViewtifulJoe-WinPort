#pragma once

#include "vj_ppc_runtime.hpp"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <vector>
#include <stop_token>

#ifdef _MSC_VER
#define VJ_AOT_INLINE __forceinline
#else
#define VJ_AOT_INLINE inline
#endif

namespace vj::runtime {

struct VjAotTelemetry {
    uint64_t registered_functions   = 0u;
    uint64_t aot_calls              = 0u;
    uint64_t hle_intercepts         = 0u;
    uint64_t interpreter_fallbacks  = 0u;
    uint64_t indirect_calls         = 0u;
    uint64_t zero_target_traps      = 0u;
    uint64_t max_call_depth_reached = 0u;
};

class VjAotDispatchRuntime {
public:
    static constexpr uint32_t kAotBase      = 0x80003100u;
    static constexpr uint32_t kAotEnd       = PpcInterpreter::kFastHookEnd;
    static constexpr size_t   kAotSlots     = static_cast<size_t>((kAotEnd - kAotBase) / 4u);
    static constexpr uint32_t kMaxCallDepth = 256u;

    using AotFnPtr            = bool (*)(PPCContext& ctx, Memory& mem, VjAotDispatchRuntime& rt);
    using HleHookResolver     = std::function<bool(uint32_t pc, PPCContext& ctx, Memory& mem)>;
    using InterpreterFallback = std::function<bool(PPCContext& ctx, Memory& mem, uint32_t stop_lr)>;

    VjAotDispatchRuntime();

    void set_hle_hook_resolver(HleHookResolver resolver) { hle_resolver_ = std::move(resolver); }
    void set_interpreter_fallback(InterpreterFallback fallback) { interp_fallback_ = std::move(fallback); }

    bool register_function(uint32_t entry_pc, AotFnPtr fn);
    void unregister_function(uint32_t entry_pc);
    void clear();

    [[nodiscard]] AotFnPtr lookup(uint32_t pc) const noexcept {
        if ((pc & 3u) != 0u || pc < kAotBase || pc >= kAotEnd) {
            return nullptr;
        }
        return table_[static_cast<size_t>((pc - kAotBase) >> 2u)];
    }

    struct Slice {
        uint32_t remaining;
        const uint16_t* hook_slots;
        const std::stop_token& stop;
        uint32_t last_pc = 0;
        uint32_t last_word = 0;
    };
    void run_slice(AotFnPtr fn, PPCContext& ctx, Memory& mem, Slice& slice);
    void invalidate_validation_cache() noexcept;

    VJ_AOT_INLINE bool enter_block(PPCContext& ctx, const Memory& mem, uint32_t pc,
                     const char* expected, uint32_t count) noexcept {
        if ((pc & 3u) || pc < kAotBase || pc >= kAotEnd || !count || count > (kAotEnd - pc) / 4u)
            return false;
        if (!slice_ || !validated_blocks_[(pc - kAotBase) / 4u]) [[unlikely]]
            return enter_uncached_block(ctx, mem, pc, expected, count);
        if (count > slice_->remaining || ctx.panic_halted) [[unlikely]] return false;
        slice_->remaining -= count;
        return true;
    }

    VJ_AOT_INLINE bool can_chain(uint32_t pc, AotFnPtr owner) const noexcept {
        // Direct callers outside run_slice retain single-block semantics. Hooks
        // and replacement entries must still regain control at their exact PC.
        return slice_ && slice_->remaining && !slice_->stop.stop_requested() &&
               lookup(pc) == owner &&
               !slice_->hook_slots[(pc - PpcInterpreter::kFastHookBase) / 4u];
    }

    // Plain data RAM cannot run a FIFO callback or overwrite a compiled instruction.
    static VJ_AOT_INLINE bool inline_store_allowed(uint32_t ea, uint32_t width) noexcept {
        return ea - kAotEnd <= kGcRamBase + kGcRamSize - kAotEnd - width;
    }
    bool resume_at_store(PPCContext& ctx, uint32_t pc, uint32_t prefix,
                         uint32_t refund, uint32_t previous_word) noexcept;
    VJ_AOT_INLINE void record_last(uint32_t pc, uint32_t word) noexcept {
        // Generated constants preserve the StepResult ABI without fetching guest RAM.
        if (slice_) {
            slice_->last_pc = pc;
            slice_->last_word = word;
        }
    }

    bool try_dispatch_entry(uint32_t pc, PPCContext& ctx, Memory& mem);
    bool call_direct(uint32_t target_pc, PPCContext& ctx, Memory& mem);
    bool call_indirect(uint32_t target_pc, PPCContext& ctx, Memory& mem);
    bool fallback_step_one(PPCContext& ctx, Memory& mem);

    [[nodiscard]] const VjAotTelemetry& telemetry() const noexcept { return telemetry_; }
    void reset_telemetry() noexcept;

private:
    bool dispatch_internal(uint32_t target_pc, PPCContext& ctx, Memory& mem, bool is_indirect);

    bool enter_uncached_block(const PPCContext& ctx, const Memory& mem, uint32_t pc,
                              const char* expected, uint32_t count) noexcept;
    std::vector<uint8_t> validated_blocks_;
    uint64_t validated_epoch_ = 0;
    const uint16_t* validated_hooks_ = nullptr;
    Slice* slice_ = nullptr;
    std::vector<AotFnPtr> table_;
    HleHookResolver       hle_resolver_;
    InterpreterFallback   interp_fallback_;
    VjAotTelemetry        telemetry_{};
    uint32_t              call_depth_ = 0u;
};


namespace aot {

// Pure generated blocks can retire together until the guest regains control.
// A store with observable effects commits its prefix before leaving the slice.
class BlockRetirement {
public:
    BlockRetirement(PPCContext& ctx, VjAotDispatchRuntime& rt) noexcept : ctx_(ctx), rt_(rt) {}
    VJ_AOT_INLINE ~BlockRetirement() { commit(); }
    VJ_AOT_INLINE void add(uint32_t count, uint32_t pc, uint32_t word) noexcept {
        count_ += count;
        pc_ = pc;
        word_ = word;
    }
    VJ_AOT_INLINE bool resume_store(uint32_t pc, uint32_t prefix, uint32_t refund, uint32_t previous) noexcept {
        commit();
        return rt_.resume_at_store(ctx_, pc, prefix, refund, previous);
    }
private:
    VJ_AOT_INLINE void commit() noexcept {
        if (!count_) return;
        ctx_.insn_count += count_;
        ctx_.tb_ticks += 4ull * count_;
        rt_.record_last(pc_, word_);
        count_ = 0u;
    }
    PPCContext& ctx_;
    VjAotDispatchRuntime& rt_;
    uint32_t count_ = 0u, pc_ = 0u, word_ = 0u;
};

// A binary32 product needs at most 48 significant bits and fits the binary64
// exponent range. Its double product is exact before the final addition.
inline double paired_madd(float a, float b, float c) noexcept {
    if (std::isfinite(a) && std::isfinite(b) && std::isfinite(c))
        return static_cast<double>(a) * static_cast<double>(b) + static_cast<double>(c);
    return std::fma(static_cast<double>(a), static_cast<double>(b), static_cast<double>(c));
}

// OE updates OV on every operation and latches SO before the Rc write.
inline void set_overflow(PPCContext& ctx, uint32_t xo, uint32_t ra, uint32_t rb) noexcept {
    const int64_t a = static_cast<int32_t>(ra);
    const int64_t b = static_cast<int32_t>(rb);
    const int64_t carry = ctx.get_ca() ? 1 : 0;
    int64_t result = 0;
    switch (xo) {
        case 8: case 40: result = b - a; break;
        case 10: case 266: result = a + b; break;
        case 104: result = -a; break;
        case 136: result = b - a - 1 + carry; break;
        case 138: result = a + b + carry; break;
        case 200: result = -a - 1 + carry; break;
        case 202: result = a + carry; break;
        case 232: result = -a - 2 + carry; break;
        case 234: result = a - 1 + carry; break;
        case 235: result = a * b; break;
        case 459: result = rb ? 0 : INT64_MAX; break;
        case 491: result = b ? a / b : INT64_MAX; break;
        default: return;
    }
    if (result < INT32_MIN || result > INT32_MAX) ctx.xer |= 0xC0000000u;
    else ctx.xer &= ~0x40000000u;
}

VJ_AOT_INLINE uint8_t lbz(const Memory& mem, const uint8_t* ram, uint32_t ea) noexcept {
    const uint32_t off = ea - kGcRamBase;
    if (ram != nullptr && off < kGcRamSize) {
        return ram[off];
    }
    return mem.read_u8(ea);
}

VJ_AOT_INLINE void stb(Memory& mem, uint8_t* ram, uint32_t ea, uint8_t val) {
    const uint32_t off = ea - kGcRamBase;
    if (ram != nullptr && off < kGcRamSize) {
        ram[off] = val;
        return;
    }
    mem.write_u8(ea, val);
}

VJ_AOT_INLINE uint16_t lhz(const Memory& mem, const uint8_t* ram, uint32_t ea) noexcept {
    const uint32_t off = ea - kGcRamBase;
    if (ram != nullptr && off <= kGcRamSize - 2u) {
        uint16_t raw = 0u;
        std::memcpy(&raw, ram + off, sizeof(raw));
        return bswap16(raw);
    }
    return mem.read_u16(ea);
}

VJ_AOT_INLINE int32_t lha(const Memory& mem, const uint8_t* ram, uint32_t ea) noexcept {
    return static_cast<int32_t>(static_cast<int16_t>(lhz(mem, ram, ea)));
}

VJ_AOT_INLINE void sth(Memory& mem, uint8_t* ram, uint32_t ea, uint16_t val) {
    const uint32_t off = ea - kGcRamBase;
    if (ram != nullptr && off <= kGcRamSize - 2u) {
        const uint16_t be = bswap16(val);
        std::memcpy(ram + off, &be, sizeof(be));
        return;
    }
    mem.write_u16(ea, val);
}

VJ_AOT_INLINE uint32_t lwz(const Memory& mem, const uint8_t* ram, uint32_t ea) noexcept {
    const uint32_t off = ea - kGcRamBase;
    if (ram != nullptr && off <= kGcRamSize - 4u) {
        uint32_t raw = 0u;
        std::memcpy(&raw, ram + off, sizeof(raw));
        return bswap32(raw);
    }
    return mem.read_u32(ea);
}

VJ_AOT_INLINE void stw(Memory& mem, uint8_t* ram, uint32_t ea, uint32_t val) {
    const uint32_t off = ea - kGcRamBase;
    if (ram != nullptr && off <= kGcRamSize - 4u) {
        const uint32_t be = bswap32(val);
        std::memcpy(ram + off, &be, sizeof(be));
        return;
    }
    mem.write_u32(ea, val);
}

VJ_AOT_INLINE float lfs(const Memory& mem, const uint8_t* ram, uint32_t ea) noexcept {
    const uint32_t bits = lwz(mem, ram, ea);
    return std::bit_cast<float>(bits);
}

VJ_AOT_INLINE void stfs(Memory& mem, uint8_t* ram, uint32_t ea, float val) {
    stw(mem, ram, ea, std::bit_cast<uint32_t>(val));
}

VJ_AOT_INLINE double lfd(const Memory& mem, const uint8_t* ram, uint32_t ea) noexcept {
    const uint32_t off = ea - kGcRamBase;
    if (ram != nullptr && off <= kGcRamSize - 8u) {
        uint64_t raw = 0u;
        std::memcpy(&raw, ram + off, sizeof(raw));
        return std::bit_cast<double>(bswap64(raw));
    }
    return mem.read_f64(ea);
}

VJ_AOT_INLINE void stfd(Memory& mem, uint8_t* ram, uint32_t ea, double val) {
    const uint32_t off = ea - kGcRamBase;
    if (ram != nullptr && off <= kGcRamSize - 8u) {
        const uint64_t be = bswap64(std::bit_cast<uint64_t>(val));
        std::memcpy(ram + off, &be, sizeof(be));
        return;
    }
    mem.write_f64(ea, val);
}

inline uint32_t rotl32(uint32_t v, uint32_t n) noexcept {
    const uint32_t shift = n & 31u;
    if (shift == 0u) {
        return v;
    }
    return (v << shift) | (v >> (32u - shift));
}

inline uint32_t ppc_mask(uint32_t mb, uint32_t me) noexcept {
    const uint32_t m_start = 0xFFFFFFFFu >> (mb & 31u);
    const uint32_t m_end   = 0xFFFFFFFFu << (31u - (me & 31u));
    return ((mb & 31u) <= (me & 31u)) ? (m_start & m_end) : (m_start | m_end);
}

inline void set_cr_signed(PPCContext& ctx, uint32_t field, int32_t a, int32_t b) noexcept {
    ctx.cmp_signed(field, a, b);
}

inline void set_cr_unsigned(PPCContext& ctx, uint32_t field, uint32_t a, uint32_t b) noexcept {
    ctx.cmp_unsigned(field, a, b);
}

inline void set_cr0(PPCContext& ctx, uint32_t val) noexcept {
    ctx.update_cr0(val);
}

inline bool cr_bit(const PPCContext& ctx, uint32_t bi) noexcept {
    return ctx.get_cr_bit(bi);
}

inline bool test_bo(PPCContext& ctx, uint32_t bo, uint32_t bi) noexcept {
    const bool ctr_ok = ((bo & 0x04u) != 0u)
        ? true
        : ((--ctx.ctr == 0u) == ((bo & 0x02u) != 0u));
    const bool cond_ok = ((bo & 0x10u) != 0u)
        ? true
        : (ctx.get_cr_bit(bi) == ((bo & 0x08u) != 0u));
    return ctr_ok && cond_ok;
}

VJ_AOT_INLINE float read_quantized_fast(
    const Memory& mem,
    const uint8_t* ram,
    uint32_t ea,
    uint32_t qtype,
    uint32_t scale6
) noexcept {
    switch (qtype & 7u) {
        case 4u: return static_cast<float>(lbz(mem, ram, ea)) * PPCContext::gqr_dequant_scale(scale6);
        case 5u: return static_cast<float>(lhz(mem, ram, ea)) * PPCContext::gqr_dequant_scale(scale6);
        case 6u: return static_cast<float>(static_cast<int8_t>(lbz(mem, ram, ea))) * PPCContext::gqr_dequant_scale(scale6);
        case 7u: return static_cast<float>(static_cast<int16_t>(lhz(mem, ram, ea))) * PPCContext::gqr_dequant_scale(scale6);
        default: return lfs(mem, ram, ea);
    }
}

VJ_AOT_INLINE void write_quantized_fast(
    Memory& mem,
    uint8_t* ram,
    uint32_t ea,
    float val,
    uint32_t qtype,
    uint32_t scale6
) {
    const uint32_t qt = qtype & 7u;
    if (qt < 4u) {
        stfs(mem, ram, ea, val);
        return;
    }
    if (std::isnan(val)) {
        if (qt == 4u) {
            stb(mem, ram, ea, 0u);
        } else if (qt == 5u) {
            sth(mem, ram, ea, 0u);
        } else if (qt == 6u) {
            stb(mem, ram, ea, 0x80u);
        } else {
            sth(mem, ram, ea, 0x8000u);
        }
        return;
    }
    const double v = static_cast<double>(val) * static_cast<double>(PPCContext::gqr_quant_scale(scale6));
    if (qt == 4u) {
        const double vc = (v < 0.0) ? 0.0 : ((v > 255.0) ? 255.0 : v);
        stb(mem, ram, ea, static_cast<uint8_t>(static_cast<int32_t>(vc)));
    } else if (qt == 5u) {
        const double vc = (v < 0.0) ? 0.0 : ((v > 65535.0) ? 65535.0 : v);
        sth(mem, ram, ea, static_cast<uint16_t>(static_cast<int32_t>(vc)));
    } else if (qt == 6u) {
        const double vc = (v < -128.0) ? -128.0 : ((v > 127.0) ? 127.0 : v);
        stb(mem, ram, ea, static_cast<uint8_t>(static_cast<int8_t>(static_cast<int32_t>(vc))));
    } else {
        const double vc = (v < -32768.0) ? -32768.0 : ((v > 32767.0) ? 32767.0 : v);
        sth(mem, ram, ea, static_cast<uint16_t>(static_cast<int16_t>(static_cast<int32_t>(vc))));
    }
}

VJ_AOT_INLINE void load_mem1_float_pair(PPCContext& ctx, const uint8_t* data, bool single, uint32_t fd) noexcept {
    uint32_t bits;
    std::memcpy(&bits, data, sizeof(bits));
    ctx.ps0[fd] = std::bit_cast<float>(bswap32(bits));
    if (single) ctx.ps1[fd] = 1.f;
    else {
        std::memcpy(&bits, data + 4, sizeof(bits));
        ctx.ps1[fd] = std::bit_cast<float>(bswap32(bits));
    }
    ctx.f[fd] = static_cast<double>(ctx.ps0[fd]);
}

VJ_AOT_INLINE void psq_load(
    PPCContext& ctx,
    const Memory& mem,
    const uint8_t* ram,
    uint32_t ea,
    uint32_t w,
    uint32_t i,
    uint32_t fd
) noexcept {
    const uint32_t reg = fd & 31u;
    const uint32_t g = ctx.gqr[i & 7u];
    if (g == 0u) {
        ctx.ps0[reg] = lfs(mem, ram, ea);
        ctx.ps1[reg] = (w != 0u) ? 1.0f : lfs(mem, ram, ea + 4u);
    } else {
        const uint32_t qtype = (g >> 16u) & 7u;
        const uint32_t scale = (g >> 24u) & 0x3Fu;
        ctx.ps0[reg] = read_quantized_fast(mem, ram, ea, qtype, scale);
        ctx.ps1[reg] = (w != 0u) ? 1.0f : read_quantized_fast(mem, ram, ea + PPCContext::gqr_elem_size(qtype), qtype, scale);
    }
    ctx.f[reg] = static_cast<double>(ctx.ps0[reg]);
}

VJ_AOT_INLINE void psq_store(
    const PPCContext& ctx,
    Memory& mem,
    uint8_t* ram,
    uint32_t ea,
    uint32_t w,
    uint32_t i,
    uint32_t fs
) {
    const uint32_t reg = fs & 31u;
    const uint32_t g = ctx.gqr[i & 7u];
    if (g == 0u) {
        stfs(mem, ram, ea, ctx.ps0[reg]);
        if (w == 0u) {
            stfs(mem, ram, ea + 4u, ctx.ps1[reg]);
        }
    } else {
        const uint32_t qtype = g & 7u;
        const uint32_t scale = (g >> 8u) & 0x3Fu;
        write_quantized_fast(mem, ram, ea, ctx.ps0[reg], qtype, scale);
        if (w == 0u) {
            write_quantized_fast(mem, ram, ea + PPCContext::gqr_elem_size(qtype), ctx.ps1[reg], qtype, scale);
        }
    }
}

} // namespace aot
} // namespace vj::runtime

#undef VJ_AOT_INLINE
