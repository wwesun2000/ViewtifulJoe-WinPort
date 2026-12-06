#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <stop_token>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

constexpr uint32_t kGcRamBase  = 0x80000000u;
constexpr uint32_t kGcRamSize  = 0x01800000u; // 24 MB MEM1
constexpr uint32_t kGcAramBase = 0x90000000u;
constexpr uint32_t kGcAramSize = 0x01000000u; // 16 MB ARAM
constexpr uint32_t kGcLcBase   = 0xE0000000u;
constexpr uint32_t kGcLcSize   = 0x00004000u; // 16 KB Locked L1 Cache
constexpr uint32_t kGcMmioBase = 0xCC000000u;
constexpr uint32_t kGcMmioSize = 0x00010000u; // 64 KB Hardware MMIO
constexpr uint32_t kGcFifoAddr = 0xCC008000u; // Flipper GX Write-Gather Pipe

inline uint16_t bswap16(uint16_t v) noexcept {
    return static_cast<uint16_t>((v >> 8) | (v << 8));
}

inline uint32_t bswap32(uint32_t v) noexcept {
    return ((v & 0xFF000000u) >> 24) |
           ((v & 0x00FF0000u) >> 8)  |
           ((v & 0x0000FF00u) << 8)  |
           ((v & 0x000000FFu) << 24);
}

inline uint64_t bswap64(uint64_t v) noexcept {
    return ((v & 0xFF00000000000000ull) >> 56) |
           ((v & 0x00FF000000000000ull) >> 40) |
           ((v & 0x0000FF0000000000ull) >> 24) |
           ((v & 0x000000FF00000000ull) >> 8)  |
           ((v & 0x00000000FF000000ull) << 8)  |
           ((v & 0x0000000000FF0000ull) << 24) |
           ((v & 0x000000000000FF00ull) << 40) |
           ((v & 0x00000000000000FFull) << 56);
}

// Size of the MEM1 fast dispatch window shared with the hook table.
inline constexpr uint32_t kFastDispatchBytes = 0x00200000u;

class Memory {
public:
    using FifoCallback = std::function<void(const uint8_t* data, size_t size)>;

    Memory();

    void reset();
    void set_fifo_callback(FifoCallback cb) { fifo_cb_ = std::move(cb); }

    static bool is_fifo_addr(uint32_t vaddr) noexcept {
        return ((vaddr & 0xFFFF8000u) == 0xCC008000u) || ((vaddr & 0xFFFF8000u) == 0x0C008000u);
    }

    static bool is_mmio_addr(uint32_t vaddr) noexcept {
        return ((vaddr & 0xFFFF0000u) == 0xCC000000u) || ((vaddr & 0xFFFF0000u) == 0x0C000000u);
    }

    uint64_t hash_bytes(uint32_t vaddr, size_t byte_count, size_t stride = 1u) const noexcept;
    bool is_valid_range(uint32_t vaddr, size_t access_bytes = 1) const noexcept;

    uint8_t  read_u8(uint32_t vaddr) const noexcept;
    int8_t   read_s8(uint32_t vaddr) const noexcept { return static_cast<int8_t>(read_u8(vaddr)); }
    uint16_t read_u16(uint32_t vaddr) const noexcept;
    int16_t  read_s16(uint32_t vaddr) const noexcept { return static_cast<int16_t>(read_u16(vaddr)); }
    uint32_t read_u32(uint32_t vaddr) const noexcept;
    int32_t  read_s32(uint32_t vaddr) const noexcept { return static_cast<int32_t>(read_u32(vaddr)); }
    uint64_t read_u64(uint32_t vaddr) const noexcept;
    float    read_f32(uint32_t vaddr) const noexcept;
    double   read_f64(uint32_t vaddr) const noexcept;

    bool write_u8(uint32_t vaddr, uint8_t val);
    bool write_u16(uint32_t vaddr, uint16_t val);
    bool write_u32(uint32_t vaddr, uint32_t val);
    bool write_u64(uint32_t vaddr, uint64_t val);
    bool write_f32(uint32_t vaddr, float val);
    bool write_f64(uint32_t vaddr, double val);

    bool write_bytes(uint32_t vaddr, const void* src, size_t len);
    bool read_bytes(uint32_t vaddr, void* dst, size_t len) const;
    bool zero_range(uint32_t vaddr, size_t len);
    std::string read_cstring(uint32_t vaddr, size_t max_len = 256) const;

    uint64_t fifo_bytes_written() const noexcept { return fifo_bytes_; }
    uint64_t fifo_write_count() const noexcept { return fifo_writes_; }

    // Raw mutable access (e.g. restoring a snapshot) may replace any guest code.
    uint8_t*       raw_ram() noexcept { invalidate_code(); return ram_.data(); }
    uint8_t*       execution_ram() noexcept { return ram_.data(); }
    uint8_t* writable_ram(uint32_t off, size_t size) noexcept {
        if (off < kFastDispatchBytes) notify_low_ram_write(off, size);
        return ram_.data() + off;
    }
    uint64_t code_epoch() const noexcept { return code_epoch_; }
    void invalidate_code() noexcept;
    const uint8_t* raw_ram() const noexcept { return ram_.data(); }
    uint8_t*       raw_aram() noexcept { return aram_.data(); }
    const uint8_t* raw_aram() const noexcept { return aram_.data(); }
    size_t         aram_size() const noexcept { return aram_.size(); }

private:
    uint8_t*       resolve_ptr(uint32_t vaddr, size_t access_bytes) noexcept;
    const uint8_t* resolve_ptr(uint32_t vaddr, size_t access_bytes) const noexcept;

    void notify_low_ram_write(uint32_t off, size_t size) noexcept;
    uint64_t code_epoch_ = 0;
    std::vector<uint8_t> ram_;
    std::vector<uint8_t> aram_;
    std::vector<uint8_t> lc_;
    std::vector<uint8_t> mmio_;
    FifoCallback         fifo_cb_;
    uint64_t             fifo_bytes_  = 0;
    uint64_t             fifo_writes_ = 0;
    mutable uint32_t     mmio_poll_counter_ = 0;
};

struct PPCContext {
    uint32_t r[32]{};
    double   f[32]{};
    float    ps0[32]{};
    float    ps1[32]{};
    uint8_t  cr[8]{};
    uint32_t lr       = 0;
    uint32_t ctr      = 0;
    uint32_t xer      = 0;
    uint32_t gqr[8]{};
    uint32_t srr0     = 0;
    uint32_t srr1     = 0;
    uint32_t hid0     = 0;
    uint32_t hid1     = 0;
    uint32_t hid2     = 0;
    uint32_t l2cr     = 0;
    uint32_t wpar     = 0;
    uint32_t dma_u    = 0;
    uint32_t dma_l    = 0;
    uint32_t dec      = 0;
    uint32_t sdr1     = 0;
    uint32_t mmcr0    = 0;
    uint32_t mmcr1    = 0;
    uint32_t pmc[4]{};
    uint32_t sprg[4]{};
    uint32_t ibat[8]{};
    uint32_t dbat[8]{};
    uint32_t sr[16]{};
    uint32_t pc       = 0;
    uint32_t msr      = 0x00008000u;
    uint32_t fpscr    = 0;
    uint64_t tb_ticks = 0;
    uint64_t insn_count = 0;
    bool     frame_yield_requested  = false;
    bool     thread_yield_requested = false;
    bool     panic_halted           = false;

    void reset(uint32_t entry_pc, uint32_t initial_sp = 0x817FFF00u, uint32_t sda1 = 0, uint32_t sda2 = 0) noexcept;

    void set_ca(bool ca) noexcept {
        if (ca) xer |= 0x20000000u;
        else    xer &= ~0x20000000u;
    }

    bool get_ca() const noexcept {
        return (xer & 0x20000000u) != 0u;
    }

    bool get_so() const noexcept {
        return (xer & 0x80000000u) != 0u;
    }

    uint32_t pack_cr() const noexcept {
        uint32_t v = 0;
        for (int i = 0; i < 8; ++i) {
            v |= (static_cast<uint32_t>(cr[i] & 0xFu) << ((7 - i) * 4));
        }
        return v;
    }

    void unpack_cr(uint8_t crm, uint32_t val) noexcept {
        for (int i = 0; i < 8; ++i) {
            if ((crm >> (7 - i)) & 1u) {
                cr[i] = static_cast<uint8_t>((val >> ((7 - i) * 4)) & 0xFu);
            }
        }
    }

    bool get_cr_bit(uint32_t bit) const noexcept {
        const uint32_t field = (bit >> 2) & 7u;
        const uint32_t shift = 3u - (bit & 3u);
        return ((cr[field] >> shift) & 1u) != 0u;
    }

    void set_cr_bit(uint32_t bit, bool v) noexcept {
        const uint32_t field = (bit >> 2) & 7u;
        const uint32_t mask  = static_cast<uint32_t>(1u << (3u - (bit & 3u)));
        if (v) cr[field] = static_cast<uint8_t>(cr[field] | mask);
        else   cr[field] = static_cast<uint8_t>(cr[field] & ~mask);
    }

    void update_cr0(uint32_t val) noexcept {
        const int32_t sv = static_cast<int32_t>(val);
        uint8_t bits = 0;
        if (sv < 0)      bits = 0x8u;
        else if (sv > 0) bits = 0x4u;
        else             bits = 0x2u;
        if (get_so())    bits |= 0x1u;
        cr[0] = bits;
    }

    void update_cr1_from_fpscr() noexcept {
        cr[1] = static_cast<uint8_t>((fpscr >> 28) & 0xFu);
    }

    void cmp_signed(uint32_t crfd, int32_t a, int32_t b) noexcept {
        uint8_t bits = 0;
        if (a < b)      bits = 0x8u;
        else if (a > b) bits = 0x4u;
        else            bits = 0x2u;
        if (get_so())   bits |= 0x1u;
        cr[crfd & 7u] = bits;
    }

    void cmp_unsigned(uint32_t crfd, uint32_t a, uint32_t b) noexcept {
        uint8_t bits = 0;
        if (a < b)      bits = 0x8u;
        else if (a > b) bits = 0x4u;
        else            bits = 0x2u;
        if (get_so())   bits |= 0x1u;
        cr[crfd & 7u] = bits;
    }

    static float gqr_dequant_scale(uint32_t scale6) noexcept {
        int32_t s = static_cast<int32_t>(scale6 & 0x3Fu);
        if (s & 0x20) s -= 64;
        return std::bit_cast<float>(static_cast<uint32_t>(127 - s) << 23);
    }

    static float gqr_quant_scale(uint32_t scale6) noexcept {
        int32_t s = static_cast<int32_t>(scale6 & 0x3Fu);
        if (s & 0x20) s -= 64;
        return std::bit_cast<float>(static_cast<uint32_t>(127 + s) << 23);
    }

    [[nodiscard]] static constexpr uint32_t encode_gqr(
        int32_t ld_scale, uint32_t ld_type, int32_t st_scale, uint32_t st_type
    ) noexcept {
        return ((static_cast<uint32_t>(ld_scale) & 0x3Fu) << 24u) |
               ((ld_type & 7u) << 16u) |
               ((static_cast<uint32_t>(st_scale) & 0x3Fu) << 8u) |
               (st_type & 7u);
    }

    [[nodiscard]] static constexpr int32_t decode_gqr_scale6(uint32_t scale6) noexcept {
        int32_t s = static_cast<int32_t>(scale6 & 0x3Fu);
        if (s & 0x20) s -= 64;
        return s;
    }

    static uint32_t gqr_elem_size(uint32_t qtype) noexcept {
        switch (qtype & 7u) {
            case 4u:
            case 6u: return 1u;
            case 5u:
            case 7u: return 2u;
            default: return 4u;
        }
    }

    float read_quantized(const Memory& mem, uint32_t vaddr, uint32_t qtype, uint32_t scale6) const noexcept {
        switch (qtype & 7u) {
            case 4u: return static_cast<float>(mem.read_u8(vaddr)) * gqr_dequant_scale(scale6);
            case 5u: return static_cast<float>(mem.read_u16(vaddr)) * gqr_dequant_scale(scale6);
            case 6u: return static_cast<float>(mem.read_s8(vaddr)) * gqr_dequant_scale(scale6);
            case 7u: return static_cast<float>(mem.read_s16(vaddr)) * gqr_dequant_scale(scale6);
            default: return mem.read_f32(vaddr);
        }
    }

    void write_quantized(Memory& mem, uint32_t vaddr, float val, uint32_t qtype, uint32_t scale6) const {
        const uint32_t qt = qtype & 7u;
        if (qt < 4u) {
            mem.write_f32(vaddr, val);
            return;
        }
        if (std::isnan(val)) {
            if (qt == 4u) mem.write_u8(vaddr, 0u);
            else if (qt == 5u) mem.write_u16(vaddr, 0u);
            else if (qt == 6u) mem.write_u8(vaddr, 0x80u);
            else mem.write_u16(vaddr, 0x8000u);
            return;
        }
        const double v = static_cast<double>(val) * static_cast<double>(gqr_quant_scale(scale6));
        if (qt == 4u) {
            const double vc = (v < 0.0) ? 0.0 : ((v > 255.0) ? 255.0 : v);
            mem.write_u8(vaddr, static_cast<uint8_t>(static_cast<int32_t>(vc)));
        } else if (qt == 5u) {
            const double vc = (v < 0.0) ? 0.0 : ((v > 65535.0) ? 65535.0 : v);
            mem.write_u16(vaddr, static_cast<uint16_t>(static_cast<int32_t>(vc)));
        } else if (qt == 6u) {
            const double vc = (v < -128.0) ? -128.0 : ((v > 127.0) ? 127.0 : v);
            mem.write_u8(vaddr, static_cast<uint8_t>(static_cast<int8_t>(static_cast<int32_t>(vc))));
        } else {
            const double vc = (v < -32768.0) ? -32768.0 : ((v > 32767.0) ? 32767.0 : v);
            mem.write_u16(vaddr, static_cast<uint16_t>(static_cast<int16_t>(static_cast<int32_t>(vc))));
        }
    }

    void psq_load(const Memory& mem, uint32_t frd, uint32_t ea, bool w_bit, uint32_t gqr_idx) noexcept {
        const uint32_t g = gqr[gqr_idx & 7u];
        if (g == 0u) {
            ps0[frd] = mem.read_f32(ea);
            ps1[frd] = w_bit ? 1.0f : mem.read_f32(ea + 4u);
        } else {
            const uint32_t qtype = (g >> 16) & 7u;
            const uint32_t scale = (g >> 24) & 0x3Fu;
            ps0[frd] = read_quantized(mem, ea, qtype, scale);
            ps1[frd] = w_bit ? 1.0f : read_quantized(mem, ea + gqr_elem_size(qtype), qtype, scale);
        }
        f[frd] = static_cast<double>(ps0[frd]);
    }

    void psq_store(Memory& mem, uint32_t frs, uint32_t ea, bool w_bit, uint32_t gqr_idx) const {
        const uint32_t g = gqr[gqr_idx & 7u];
        if (g == 0u) {
            mem.write_f32(ea, ps0[frs]);
            if (!w_bit) mem.write_f32(ea + 4u, ps1[frs]);
        } else {
            const uint32_t qtype = g & 7u;
            const uint32_t scale = (g >> 8) & 0x3Fu;
            write_quantized(mem, ea, ps0[frs], qtype, scale);
            if (!w_bit) write_quantized(mem, ea + gqr_elem_size(qtype), ps1[frs], qtype, scale);
        }
    }
};

enum class StepStatus : int {
    Ok = 0,
    HaltedReturnToZero,
    UnsupportedOpcode,
    InvalidPc,
    HookHandled,
    FrameYield,
    ThreadYield,
    PanicHalted,
    Stopped
};

static constexpr size_t kMaxBacktraceDepth = 8u;

struct BacktraceFrame {
    uint32_t sp = 0u;
    uint32_t lr = 0u;
};

struct StepResult {
    StepStatus status          = StepStatus::Ok;
    uint32_t   last_pc         = 0u;
    uint32_t   last_insn       = 0u;
    uint32_t   executed        = 0u;
    uint32_t   fault_pc        = 0u;
    uint32_t   lr              = 0u;
    uint32_t   ctr             = 0u;
    uint32_t   sp              = 0u;
    uint32_t   backtrace_depth = 0u;
    std::array<BacktraceFrame, kMaxBacktraceDepth> backtrace{};
};

class VjAotDispatchRuntime;

class PpcInterpreter {
public:
    using FunctionHook    = std::function<bool(PPCContext&, Memory&)>;
    using HaltLogCallback = std::function<void(const StepResult&, const std::string&)>;

    static constexpr uint32_t kFastHookBase = 0x80000000u;
    static constexpr uint32_t kFastHookEnd  = kFastHookBase + kFastDispatchBytes; // covers 2MB fast-hook window
    static constexpr size_t   kFastHookSlots = (kFastHookEnd - kFastHookBase) / 4u;

    PpcInterpreter();
    explicit PpcInterpreter(bool allow_local_aot);
    ~PpcInterpreter();
    uint64_t aot_calls() const noexcept;

    void clear_hooks() {
        invalidate_aot_validation();
        hooks_.clear();
        fast_hook_fns_.clear();
        std::fill(fast_hook_idx_.begin(), fast_hook_idx_.end(), static_cast<uint16_t>(0u));
    }
    void register_hook(uint32_t entry_vaddr, FunctionHook fn) {
        if (entry_vaddr == 0u) return;
        invalidate_aot_validation();
        hooks_[entry_vaddr] = fn;
        if ((entry_vaddr & 3u) == 0u && entry_vaddr >= kFastHookBase && entry_vaddr < kFastHookEnd) {
            const size_t slot = (entry_vaddr - kFastHookBase) >> 2;
            uint16_t idx = fast_hook_idx_[slot];
            if (idx == 0u) {
                fast_hook_fns_.push_back(std::move(fn));
                idx = static_cast<uint16_t>(fast_hook_fns_.size()); // 1-based
                fast_hook_idx_[slot] = idx;
            } else {
                fast_hook_fns_[idx - 1u] = std::move(fn);
            }
        }
    }
    size_t hook_count() const noexcept { return hooks_.size(); }
    void set_halt_log_callback(HaltLogCallback cb) { halt_log_cb_ = std::move(cb); }

    static void capture_stack_backtrace(const PPCContext& ctx, const Memory& mem, StepResult& out) noexcept;
    static std::string format_halt_backtrace(const StepResult& res);

    StepStatus step_one(PPCContext& ctx, Memory& mem, uint32_t& out_insn) const;
    StepResult run_budget(PPCContext& ctx, Memory& mem, uint32_t max_insns,
                          const std::stop_token& stop = {}) const;

private:
    void invalidate_aot_validation() noexcept;
    enum class FastOp : uint8_t;

    struct DecodedInstruction {
        uint32_t raw_be = 0u;
        FastOp op{};
        uint8_t rd = 0u;
        uint8_t ra = 0u;
        uint8_t rb = 0u;
        uint32_t operand = 0u; // Precomputed immediate, displacement, mask or fourth register.
    };
    static_assert(sizeof(DecodedInstruction) == 12u);

    static void decode_entry(DecodedInstruction& entry, uint32_t raw_be, uint32_t pc) noexcept;
    StepStatus prepare_slow_step(PPCContext& ctx, Memory& mem, uint32_t& insn) const;
    StepResult run_loop(PPCContext& ctx, Memory& mem, uint32_t max_insns, uint32_t* step_insn,
                        const std::stop_token& stop = {}) const;

    std::unique_ptr<VjAotDispatchRuntime> aot_;
    std::unordered_map<uint32_t, FunctionHook> hooks_;
    std::vector<uint16_t>                      fast_hook_idx_;
    std::vector<FunctionHook>                  fast_hook_fns_;
    HaltLogCallback                            halt_log_cb_;
    mutable std::vector<DecodedInstruction>   decode_cache_;
};

} // namespace vj::runtime
