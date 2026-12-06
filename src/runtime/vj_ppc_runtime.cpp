#include "vj_v15_pc_hotspot_profiler.hpp"
#include "vj_ppc_runtime.hpp"
#include "vj_v15_aot_dispatch_runtime.hpp"
#include <cstdlib>
#include <atomic>

#ifdef VJ_HAS_LOCAL_AOT
void vj_register_generated_aot_functions_v3(vj::runtime::VjAotDispatchRuntime&);
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#ifdef _MSC_VER
#include <intrin.h>
#if defined(_M_X64)
#include <immintrin.h>
#endif
#endif

namespace vj::runtime {

namespace {

constexpr uint32_t kGekkoPvr = 0x00083214u; // Nintendo GameCube Gekko rev 2.1

inline uint32_t rotl32(uint32_t x, uint32_t n) noexcept {
    n &= 31u;
    if (n == 0u) return x;
    return (x << n) | (x >> (32u - n));
}

inline uint32_t ppc_mask(uint32_t mb, uint32_t me) noexcept {
    const uint32_t m_start = 0xFFFFFFFFu >> (mb & 31u);
    const uint32_t m_end   = 0xFFFFFFFFu << (31u - (me & 31u));
    if (mb <= me) {
        return m_start & m_end;
    }
    return m_start | m_end;
}

inline int32_t sign_ext12(uint32_t v) noexcept {
    uint32_t masked = v & 0xFFFu;
    if (masked & 0x800u) masked |= 0xFFFFF000u;
    return static_cast<int32_t>(masked);
}

inline int32_t sign_ext16(uint32_t v) noexcept {
    return static_cast<int32_t>(static_cast<int16_t>(v & 0xFFFFu));
}

inline int32_t sign_ext26(uint32_t v) noexcept {
    uint32_t masked = v & 0x03FFFFFCu;
    if (masked & 0x02000000u) {
        masked |= 0xFC000000u;
    }
    return static_cast<int32_t>(masked);
}

inline bool eval_bo_bi(PPCContext& ctx, uint32_t bo, uint32_t bi) noexcept {
    const bool dec_ctr = ((bo & 0x04u) == 0u);
    if (dec_ctr) {
        ctx.ctr -= 1u;
    }
    const bool ctr_ok = !dec_ctr || (((bo & 0x02u) != 0u) ? (ctx.ctr == 0u) : (ctx.ctr != 0u));
    const bool cond_ok = ((bo & 0x10u) != 0u) ||
                         (ctx.get_cr_bit(bi) == (((bo & 0x08u) != 0u)));
    return ctr_ok && cond_ok;
}

// Baseline MSVC x64 targets also run on CPUs without AVX/FMA. Keep std::fma
// for those hosts and for special operands whose NaN payload selection can differ.
inline double fused_multiply_add(double a, double b, double c) noexcept {
#if defined(_MSC_VER) && defined(_M_X64)
    static const bool available = [] {
        int regs[4]{};
        __cpuid(regs, 1);
        constexpr int features = (1 << 12) | (1 << 27) | (1 << 28);
        return (regs[2] & features) == features && (_xgetbv(0) & 6u) == 6u;
    }();
    if (available && std::isfinite(a) && std::isfinite(b) && std::isfinite(c)) {
        return _mm_cvtsd_f64(_mm_fmadd_sd(_mm_set_sd(a), _mm_set_sd(b), _mm_set_sd(c)));
    }
#endif
    return std::fma(a, b, c);
}

inline uint8_t fp_compare_bits(double a, double b) noexcept {
    if (std::isnan(a) || std::isnan(b)) return 0x1u;
    if (a < b) return 0x8u;
    if (a > b) return 0x4u;
    return 0x2u;
}

template<typename T>
inline T swap_guest_bytes(T value) noexcept {
    if constexpr (sizeof(T) == 1u) return value;
#ifdef _MSC_VER
    if constexpr (sizeof(T) == 2u) return _byteswap_ushort(value);
    if constexpr (sizeof(T) == 4u) return _byteswap_ulong(value);
    if constexpr (sizeof(T) == 8u) return _byteswap_uint64(value);
#else
    if constexpr (sizeof(T) == 2u) return bswap16(value);
    if constexpr (sizeof(T) == 4u) return bswap32(value);
    if constexpr (sizeof(T) == 8u) return bswap64(value);
#endif
}

template<typename T>
inline T load_guest_word(const uint8_t* bytes) noexcept {
    T raw;
    std::memcpy(&raw, bytes, sizeof(raw));
    return swap_guest_bytes(raw);
}

#ifdef _MSC_VER
#define VJ_MEM1_INLINE __forceinline
#else
#define VJ_MEM1_INLINE inline
#endif

template<auto Read>
VJ_MEM1_INLINE auto read_mem1(const Memory& mem, uint32_t addr) noexcept {
    using T = decltype((mem.*Read)(addr));
    const uint32_t off = addr - kGcRamBase;
    if (off <= kGcRamSize - sizeof(T)) {
        return load_guest_word<T>(mem.raw_ram() + off);
    }
    return (mem.*Read)(addr);
}

template<auto Write, typename T>
VJ_MEM1_INLINE void write_mem1(Memory& mem, uint32_t addr, T value) {
    const uint32_t off = addr - kGcRamBase;
    if (off <= kGcRamSize - sizeof(T)) {
        const T raw = swap_guest_bytes(value);
        std::memcpy(mem.writable_ram(off, sizeof(raw)), &raw, sizeof(raw));
    } else {
        (mem.*Write)(addr, value);
    }
}

#undef VJ_MEM1_INLINE

} // namespace

Memory::Memory()
    : ram_(kGcRamSize, 0),
      aram_(kGcAramSize, 0),
      lc_(kGcLcSize, 0),
      mmio_(kGcMmioSize, 0) { invalidate_code(); }

void Memory::notify_low_ram_write(uint32_t off, size_t size) noexcept {
    constexpr auto begin = VjAotDispatchRuntime::kAotBase - kGcRamBase;
    constexpr auto end = VjAotDispatchRuntime::kAotEnd - kGcRamBase;
    if (off < end && (off >= begin || size > begin - off)) invalidate_code();
}

void Memory::invalidate_code() noexcept {
    // Unique across reset, copies that diverge, and reuse of a Memory address.
    static std::atomic<uint64_t> next_epoch{1};
    code_epoch_ = next_epoch.fetch_add(1, std::memory_order_relaxed);
}

void Memory::reset() {
    invalidate_code();
    std::fill(ram_.begin(), ram_.end(), static_cast<uint8_t>(0));
    std::fill(aram_.begin(), aram_.end(), static_cast<uint8_t>(0));
    std::fill(lc_.begin(), lc_.end(), static_cast<uint8_t>(0));
    std::fill(mmio_.begin(), mmio_.end(), static_cast<uint8_t>(0));
    fifo_bytes_  = 0;
    fifo_writes_ = 0;
}

uint8_t* Memory::resolve_ptr(uint32_t vaddr, size_t access_bytes) noexcept {
    if ((vaddr & 0xBE000000u) == 0x80000000u) {
        const uint32_t phys = vaddr & 0x01FFFFFFu;
        if (phys <= ram_.size() && access_bytes <= (ram_.size() - phys)) {
            return writable_ram(phys, access_bytes);
        }
        return nullptr;
    }
    if (is_mmio_addr(vaddr)) {
        const uint32_t off = vaddr & 0xFFFFu;
        if (off <= mmio_.size() && access_bytes <= (mmio_.size() - off)) {
            return mmio_.data() + off;
        }
        return nullptr;
    }
    if (vaddr >= kGcAramBase && vaddr < kGcAramBase + kGcAramSize) {
        const uint32_t off = vaddr - kGcAramBase;
        if (access_bytes <= (aram_.size() - off)) {
            return aram_.data() + off;
        }
        return nullptr;
    }
    if (vaddr >= kGcLcBase && vaddr < kGcLcBase + kGcLcSize) {
        const uint32_t off = vaddr - kGcLcBase;
        if (access_bytes <= (lc_.size() - off)) {
            return lc_.data() + off;
        }
        return nullptr;
    }
    return nullptr;
}

const uint8_t* Memory::resolve_ptr(uint32_t vaddr, size_t access_bytes) const noexcept {
    if ((vaddr & 0xBE000000u) == 0x80000000u) {
        const uint32_t phys = vaddr & 0x01FFFFFFu;
        if (phys <= ram_.size() && access_bytes <= (ram_.size() - phys)) {
            return ram_.data() + phys;
        }
        return nullptr;
    }
    if (is_mmio_addr(vaddr)) {
        const uint32_t off = vaddr & 0xFFFFu;
        if (off <= mmio_.size() && access_bytes <= (mmio_.size() - off)) {
            return mmio_.data() + off;
        }
        return nullptr;
    }
    if (vaddr >= kGcAramBase && vaddr < kGcAramBase + kGcAramSize) {
        const uint32_t off = vaddr - kGcAramBase;
        if (access_bytes <= (aram_.size() - off)) {
            return aram_.data() + off;
        }
        return nullptr;
    }
    if (vaddr >= kGcLcBase && vaddr < kGcLcBase + kGcLcSize) {
        const uint32_t off = vaddr - kGcLcBase;
        if (access_bytes <= (lc_.size() - off)) {
            return lc_.data() + off;
        }
        return nullptr;
    }
    return nullptr;
}

uint64_t Memory::hash_bytes(uint32_t vaddr, size_t byte_count, size_t stride) const noexcept {
    if (byte_count == 0u || stride == 0u) return 0u;
    const auto* bytes = resolve_ptr(vaddr, byte_count);
    if (!bytes) return 0u;
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0u; i < byte_count; i += stride) {
        hash ^= bytes[i];
        hash *= 1099511628211ull;
        if (stride >= byte_count - i) break;
    }
    return hash;
}

bool Memory::is_valid_range(uint32_t vaddr, size_t access_bytes) const noexcept {
    return resolve_ptr(vaddr, access_bytes) != nullptr;
}

uint8_t Memory::read_u8(uint32_t vaddr) const noexcept {
    const uint32_t off = vaddr - kGcRamBase;
    if (off < kGcRamSize) return ram_[off];
    const uint8_t* p = resolve_ptr(vaddr, 1);
    return p ? *p : 0u;
}

uint16_t Memory::read_u16(uint32_t vaddr) const noexcept {
    const uint32_t ram_off = vaddr - kGcRamBase;
    if (ram_off <= kGcRamSize - 2u) {
        uint16_t raw = 0;
        std::memcpy(&raw, ram_.data() + ram_off, sizeof(uint16_t));
        return bswap16(raw);
    }
    if (is_mmio_addr(vaddr)) {
        const uint32_t off = vaddr & 0xFFFFu;
        if (off == 0x0000u) return 0x000Cu; // CP_SR: GP idle + command idle
        if (off == 0x202Cu) return static_cast<uint16_t>((++mmio_poll_counter_) & 0x01FFu); // VI_DPV current half-line
        if (off == 0x5000u) return 0x0000u; // DSP CPU->DSP mail hi: ready
        if (off == 0x5004u) return 0x8000u; // DSP DSP->CPU mail hi: mail available
        if (off == 0x500Au) return 0x0000u; // DSP_CSR: DMA/AR idle
    }
    const uint8_t* p = resolve_ptr(vaddr, 2);
    if (!p) return 0u;
    uint16_t raw = 0;
    std::memcpy(&raw, p, sizeof(uint16_t));
    return bswap16(raw);
}

uint32_t Memory::read_u32(uint32_t vaddr) const noexcept {
    const uint32_t ram_off = vaddr - kGcRamBase;
    if (ram_off <= kGcRamSize - 4u) {
        uint32_t raw = 0;
        std::memcpy(&raw, ram_.data() + ram_off, sizeof(uint32_t));
        return bswap32(raw);
    }
    if (is_mmio_addr(vaddr)) {
        const uint32_t off = vaddr & 0xFFFFu;
        if (off == 0x3000u) return 0x00000000u; // PI_INTSR: no pending fault
        if (off == 0x6000u) return 0x00000010u; // DI_SR: TCINT transfer complete
        if (off == 0x601Cu) return 0x00000000u; // DI_CR: TSTART cleared (done)
        if (off == 0x680Cu || off == 0x6820u || off == 0x6834u) {
            return 0x00000000u; // EXI0/1/2 CR: TSTART cleared (transfer complete)
        }
    }
    const uint8_t* p = resolve_ptr(vaddr, 4);
    if (!p) return 0u;
    uint32_t raw = 0;
    std::memcpy(&raw, p, sizeof(uint32_t));
    return bswap32(raw);
}

uint64_t Memory::read_u64(uint32_t vaddr) const noexcept {
    const uint32_t ram_off = vaddr - kGcRamBase;
    if (ram_off <= kGcRamSize - 8u) {
        uint64_t raw = 0;
        std::memcpy(&raw, ram_.data() + ram_off, sizeof(uint64_t));
        return bswap64(raw);
    }
    const uint8_t* p = resolve_ptr(vaddr, 8);
    if (!p) return 0ull;
    uint64_t raw = 0;
    std::memcpy(&raw, p, sizeof(uint64_t));
    return bswap64(raw);
}

float Memory::read_f32(uint32_t vaddr) const noexcept {
    const uint32_t bits = read_u32(vaddr);
    float val = 0.0f;
    std::memcpy(&val, &bits, sizeof(float));
    return val;
}

double Memory::read_f64(uint32_t vaddr) const noexcept {
    const uint64_t bits = read_u64(vaddr);
    double val = 0.0;
    std::memcpy(&val, &bits, sizeof(double));
    return val;
}

bool Memory::write_u8(uint32_t vaddr, uint8_t val) {
    const uint32_t ram_off = vaddr - kGcRamBase;
    if (ram_off < kGcRamSize) {
        *writable_ram(ram_off, 1) = val;
        return true;
    }
    if (is_fifo_addr(vaddr)) {
        fifo_bytes_ += 1;
        fifo_writes_ += 1;
        if (fifo_cb_) fifo_cb_(&val, 1);
        return true;
    }
    uint8_t* p = resolve_ptr(vaddr, 1);
    if (!p) return false;
    *p = val;
    return true;
}

bool Memory::write_u16(uint32_t vaddr, uint16_t val) {
    const uint16_t be = bswap16(val);
    const uint32_t ram_off = vaddr - kGcRamBase;
    if (ram_off <= kGcRamSize - 2u) {
        std::memcpy(writable_ram(ram_off, sizeof(be)), &be, sizeof(uint16_t));
        return true;
    }
    if (is_fifo_addr(vaddr)) {
        fifo_bytes_ += 2;
        fifo_writes_ += 1;
        if (fifo_cb_) fifo_cb_(reinterpret_cast<const uint8_t*>(&be), 2);
        return true;
    }
    uint8_t* p = resolve_ptr(vaddr, 2);
    if (!p) return false;
    std::memcpy(p, &be, sizeof(uint16_t));
    return true;
}

bool Memory::write_u32(uint32_t vaddr, uint32_t val) {
    const uint32_t be = bswap32(val);
    const uint32_t ram_off = vaddr - kGcRamBase;
    if (ram_off <= kGcRamSize - 4u) {
        std::memcpy(writable_ram(ram_off, sizeof(be)), &be, sizeof(uint32_t));
        return true;
    }
    if (is_fifo_addr(vaddr)) {
        fifo_bytes_ += 4;
        fifo_writes_ += 1;
        if (fifo_cb_) fifo_cb_(reinterpret_cast<const uint8_t*>(&be), 4);
        return true;
    }
    uint8_t* p = resolve_ptr(vaddr, 4);
    if (!p) return false;
    std::memcpy(p, &be, sizeof(uint32_t));
    return true;
}

bool Memory::write_u64(uint32_t vaddr, uint64_t val) {
    const uint64_t be = bswap64(val);
    if (is_fifo_addr(vaddr)) {
        fifo_bytes_ += 8;
        fifo_writes_ += 1;
        if (fifo_cb_) fifo_cb_(reinterpret_cast<const uint8_t*>(&be), 8);
        return true;
    }
    uint8_t* p = resolve_ptr(vaddr, 8);
    if (!p) return false;
    std::memcpy(p, &be, sizeof(uint64_t));
    return true;
}

bool Memory::write_f32(uint32_t vaddr, float val) {
    uint32_t bits = 0;
    std::memcpy(&bits, &val, sizeof(uint32_t));
    return write_u32(vaddr, bits);
}

bool Memory::write_f64(uint32_t vaddr, double val) {
    uint64_t bits = 0;
    std::memcpy(&bits, &val, sizeof(uint64_t));
    return write_u64(vaddr, bits);
}

bool Memory::write_bytes(uint32_t vaddr, const void* src, size_t len) {
    if (len == 0) return true;
    if (!src) return false;
    uint8_t* p = resolve_ptr(vaddr, len);
    if (!p) return false;
    std::memcpy(p, src, len);
    return true;
}

bool Memory::read_bytes(uint32_t vaddr, void* dst, size_t len) const {
    if (len == 0) return true;
    if (!dst) return false;
    const uint8_t* p = resolve_ptr(vaddr, len);
    if (!p) return false;
    std::memcpy(dst, p, len);
    return true;
}

bool Memory::zero_range(uint32_t vaddr, size_t len) {
    if (len == 0) return true;
    uint8_t* p = resolve_ptr(vaddr, len);
    if (!p) return false;
    std::memset(p, 0, len);
    return true;
}

std::string Memory::read_cstring(uint32_t vaddr, size_t max_len) const {
    std::string out;
    out.reserve(64);
    for (size_t i = 0; i < max_len; ++i) {
        if (!is_valid_range(vaddr + static_cast<uint32_t>(i), 1)) break;
        const char ch = static_cast<char>(read_u8(vaddr + static_cast<uint32_t>(i)));
        if (ch == '\0') break;
        out.push_back(ch);
    }
    return out;
}

void PPCContext::reset(uint32_t entry_pc, uint32_t initial_sp, uint32_t sda1, uint32_t sda2) noexcept {
    std::memset(r, 0, sizeof(r));
    std::memset(f, 0, sizeof(f));
    std::memset(ps0, 0, sizeof(ps0));
    std::memset(ps1, 0, sizeof(ps1));
    std::memset(cr, 0, sizeof(cr));
    std::memset(gqr, 0, sizeof(gqr));
    std::memset(pmc, 0, sizeof(pmc));
    std::memset(sprg, 0, sizeof(sprg));
    std::memset(ibat, 0, sizeof(ibat));
    std::memset(dbat, 0, sizeof(dbat));
    std::memset(sr, 0, sizeof(sr));
    r[1]  = initial_sp;
    r[2]  = sda2;
    r[13] = sda1;
    lr    = 0;
    ctr   = 0;
    xer   = 0;
    srr0  = 0;
    srr1  = 0;
    hid0  = 0;
    hid1  = 0;
    hid2  = 0xE0000000u; // Paired-singles enabled on Gekko
    l2cr  = 0;
    wpar  = 0x0C008000u;
    dma_u = 0;
    dma_l = 0;
    dec   = 0;
    sdr1  = 0;
    mmcr0 = 0;
    mmcr1 = 0;
    pc    = entry_pc;
    msr   = 0x0000A000u; // EE + FP enabled
    fpscr = 0;
    tb_ticks = 0;
    insn_count = 0;
    frame_yield_requested  = false;
    thread_yield_requested = false;
    panic_halted           = false;
}

PpcInterpreter::PpcInterpreter() : PpcInterpreter(true) {}

PpcInterpreter::PpcInterpreter([[maybe_unused]] bool allow_local_aot)
    : fast_hook_idx_(kFastHookSlots, 0u) {
#ifdef VJ_HAS_LOCAL_AOT
    if (!allow_local_aot) return;
#ifdef _MSC_VER
    char* setting = nullptr;
    size_t length = 0;
    _dupenv_s(&setting, &length, "VJ_DISABLE_AOT");
    const bool disabled = setting && std::strcmp(setting, "1") == 0;
    std::free(setting);
#else
    const char* setting = std::getenv("VJ_DISABLE_AOT");
    const bool disabled = setting && std::strcmp(setting, "1") == 0;
#endif
    if (!disabled) {
        aot_ = std::make_unique<VjAotDispatchRuntime>();
        vj_register_generated_aot_functions_v3(*aot_);
    }
#endif
}

void PpcInterpreter::invalidate_aot_validation() noexcept {
#ifdef VJ_HAS_LOCAL_AOT
    if (aot_) aot_->invalidate_validation_cache();
#endif
}

PpcInterpreter::~PpcInterpreter() = default;

uint64_t PpcInterpreter::aot_calls() const noexcept {
    return aot_ ? aot_->telemetry().aot_calls : 0;
}

StepStatus PpcInterpreter::prepare_slow_step(PPCContext& ctx, Memory& mem, uint32_t& insn) const {
    if (ctx.panic_halted) {
        return StepStatus::PanicHalted;
    }
    if (ctx.pc == 0u) {
        return StepStatus::HaltedReturnToZero;
    }

    const FunctionHook* matched_hook = nullptr;
    if ((ctx.pc & 3u) == 0u && ctx.pc >= kFastHookBase && ctx.pc < kFastHookEnd) {
        const uint16_t hidx = fast_hook_idx_[(ctx.pc - kFastHookBase) >> 2];
        if (hidx != 0u) {
            matched_hook = &fast_hook_fns_[hidx - 1u];
        }
    } else if (!hooks_.empty()) {
        auto hit = hooks_.find(ctx.pc);
        if (hit != hooks_.end()) {
            matched_hook = &hit->second;
        }
    }

    if (matched_hook != nullptr) {
        ctx.frame_yield_requested  = false;
        ctx.thread_yield_requested = false;
        const bool handled = (*matched_hook)(ctx, mem);
        if (handled) {
            ctx.insn_count += 1;
            ctx.tb_ticks += 4;
            if (ctx.panic_halted) return StepStatus::PanicHalted;
            if (ctx.thread_yield_requested) {
                ctx.thread_yield_requested = false;
                return StepStatus::ThreadYield;
            }
            if (ctx.frame_yield_requested) {
                ctx.frame_yield_requested = false;
                return StepStatus::FrameYield;
            }
            return StepStatus::HookHandled;
        }
    }

    const uint32_t pc = ctx.pc;
    if ((pc & 3u) != 0u) return StepStatus::InvalidPc;
    const uint32_t off = pc - kGcRamBase;
    const uint32_t alias_off = pc - 0xC0000000u;
    if (off < kGcRamSize || alias_off < kGcRamSize) {
        insn = load_guest_word<uint32_t>(mem.execution_ram() + (pc & 0x01FFFFFFu));
    } else {
        if (!mem.is_valid_range(pc, 4u)) return StepStatus::InvalidPc;
        insn = mem.read_u32(pc);
    }
    return StepStatus::Ok;
}

enum class PpcInterpreter::FastOp : uint8_t {
    Generic, Addi, Addis, Ori, Oris, Andi, Rlwinm,
    Lwz, Lwzu, Lwzx, Stw, Stwu, Lbz, Stb, Lhz, Lha, Sth, Lfs, Stfs, Lfd, Stfd,
    Cmpwi, Cmplwi, Cmpw, Cmplw, Bc, BcTrue, BcFalse, B, Bl, Bclr, Bcctr,
    Mflr, Mtlr, Mfctr, Mtctr, Or, Add, Subf, Mullw, Fadds, Fsubs, Fmuls, Fmadds, Fmr,
    Subfic, Mulli, Cror, Lfsu, Lhax, PsMadds0, PsMadds1, Addic, AddicRecord, Rlwimi, Lmw, Stmw, PsqL, PsqLu, PsqSt, PsqStu,
    Stwx, Lbzx, Stbx, Lhzx, Sthx, Lfsx, Stfsx, Srawi, Slw, Srw, Extsh, Extsb, Cntlzw, Mfcr, Mtcrf, And, Xor,
    PsMr, PsMerge00, PsMerge01, PsMerge10, PsMerge11,
    PsMul, PsAdd, PsMsub, PsMadd,
    Fcmp, Fctiwz, Frsp, Fneg, Fabs,
    Fdiv, Fmadd,
    Fdivs, Fnmsubs,
};

void PpcInterpreter::decode_entry(DecodedInstruction& entry, uint32_t raw_be, uint32_t pc) noexcept {
    const uint32_t insn = swap_guest_bytes(raw_be);
    const uint32_t primary = insn >> 26;
    const uint32_t xo = (insn >> 1) & 0x3FFu;
    const uint32_t uimm = insn & 0xFFFFu;
    entry.raw_be = raw_be;
    entry.op = FastOp::Generic;
    entry.rd = static_cast<uint8_t>((insn >> 21) & 31u);
    entry.ra = static_cast<uint8_t>((insn >> 16) & 31u);
    entry.rb = static_cast<uint8_t>((insn >> 11) & 31u);
    entry.operand = static_cast<uint32_t>(sign_ext16(insn));

    switch (primary) {
        case 7u: entry.op = FastOp::Mulli; break;
        case 8u: entry.op = FastOp::Subfic; break;
        case 12u: entry.op = FastOp::Addic; break;
        case 13u: entry.op = FastOp::AddicRecord; break;
        case 46u: entry.op = FastOp::Lmw; break;
        case 47u: entry.op = FastOp::Stmw; break;
        case 56u: case 57u: case 60u: case 61u:
            entry.op = primary == 56u ? FastOp::PsqL : primary == 57u ? FastOp::PsqLu
                     : primary == 60u ? FastOp::PsqSt : FastOp::PsqStu;
            entry.operand = static_cast<uint32_t>(sign_ext12(insn));
            entry.rb = static_cast<uint8_t>((insn >> 12) & 15u); // W and GQR
            break;
        case 4u:
            entry.operand = (insn >> 6) & 31u;
            switch (xo) {
                case 72u: entry.op = FastOp::PsMr; break;
                case 528u: entry.op = FastOp::PsMerge00; break;
                case 560u: entry.op = FastOp::PsMerge01; break;
                case 592u: entry.op = FastOp::PsMerge10; break;
                case 624u: entry.op = FastOp::PsMerge11; break;
                default:
                    switch (xo & 31u) {
                        case 14u: entry.op = FastOp::PsMadds0; break;
                        case 15u: entry.op = FastOp::PsMadds1; break;
                        case 25u: entry.op = FastOp::PsMul; break;
                        case 21u: entry.op = FastOp::PsAdd; break;
                        case 28u: entry.op = FastOp::PsMsub; break;
                        case 29u: entry.op = FastOp::PsMadd; break;
                        default: break;
                    }
                    break;
            }
            break;
        case 10u: entry.op = FastOp::Cmplwi; entry.operand = uimm; break;
        case 11u: entry.op = FastOp::Cmpwi; break;
        case 14u: entry.op = FastOp::Addi; break;
        case 15u: entry.op = FastOp::Addis; entry.operand = uimm << 16; break;
        case 16u:
            entry.op = FastOp::Bc;
            if ((insn & 1u) == 0u) {
                if ((entry.rd & 30u) == 12u) entry.op = FastOp::BcTrue;
                if ((entry.rd & 30u) == 4u) entry.op = FastOp::BcFalse;
            }
            entry.operand = static_cast<uint32_t>(sign_ext16(insn & 0xFFFCu)) + ((insn & 2u) ? 0u : pc);
            break;
        case 18u:
            entry.op = (insn & 1u) != 0u ? FastOp::Bl : FastOp::B;
            entry.operand = static_cast<uint32_t>(sign_ext26(insn)) + ((insn & 2u) ? 0u : pc);
            break;
        case 19u:
            if (xo == 449u) entry.op = FastOp::Cror;
            if (xo == 16u) entry.op = FastOp::Bclr;
            if (xo == 528u) entry.op = FastOp::Bcctr;
            break;
        case 20u: case 21u:
            entry.op = primary == 20u ? FastOp::Rlwimi : FastOp::Rlwinm;
            entry.operand = ppc_mask((insn >> 6) & 31u, (insn >> 1) & 31u);
            break;
        case 24u: entry.op = FastOp::Ori; entry.operand = uimm; break;
        case 25u: entry.op = FastOp::Oris; entry.operand = uimm << 16; break;
        case 28u: entry.op = FastOp::Andi; entry.operand = uimm; break;
        case 31u: {
            const uint32_t spr = (static_cast<uint32_t>(entry.rb) << 5) | entry.ra;
            switch (xo) {
                case 0u:   entry.op = FastOp::Cmpw; break;
                case 343u: entry.op = FastOp::Lhax; break;
                case 151u: entry.op = FastOp::Stwx; break;
                case 87u: entry.op = FastOp::Lbzx; break;
                case 215u: entry.op = FastOp::Stbx; break;
                case 279u: entry.op = FastOp::Lhzx; break;
                case 407u: entry.op = FastOp::Sthx; break;
                case 535u: entry.op = FastOp::Lfsx; break;
                case 663u: entry.op = FastOp::Stfsx; break;
                case 824u: entry.op = FastOp::Srawi; break;
                case 24u: entry.op = FastOp::Slw; break;
                case 536u: entry.op = FastOp::Srw; break;
                case 922u: entry.op = FastOp::Extsh; break;
                case 954u: entry.op = FastOp::Extsb; break;
                case 26u: entry.op = FastOp::Cntlzw; break;
                case 19u: entry.op = FastOp::Mfcr; break;
                case 144u: entry.op = FastOp::Mtcrf; entry.operand = (insn >> 12) & 255u; break;
                case 28u: entry.op = FastOp::And; break;
                case 316u: entry.op = FastOp::Xor; break;
                case 23u:  entry.op = FastOp::Lwzx; break;
                case 32u:  entry.op = FastOp::Cmplw; break;
                case 40u:  entry.op = FastOp::Subf; break;
                case 235u: entry.op = FastOp::Mullw; break;
                case 266u: entry.op = FastOp::Add; break;
                case 339u:
                    if (spr == 8u) entry.op = FastOp::Mflr;
                    if (spr == 9u) entry.op = FastOp::Mfctr;
                    break;
                case 444u: entry.op = FastOp::Or; break;
                case 467u:
                    if (spr == 8u) entry.op = FastOp::Mtlr;
                    if (spr == 9u) entry.op = FastOp::Mtctr;
                    break;
                default: break;
            }
            break;
        }
        case 32u: entry.op = FastOp::Lwz; break;
        case 33u: entry.op = FastOp::Lwzu; break;
        case 34u: entry.op = FastOp::Lbz; break;
        case 36u: entry.op = FastOp::Stw; break;
        case 37u: entry.op = FastOp::Stwu; break;
        case 38u: entry.op = FastOp::Stb; break;
        case 40u: entry.op = FastOp::Lhz; break;
        case 42u: entry.op = FastOp::Lha; break;
        case 44u: entry.op = FastOp::Sth; break;
        case 48u: entry.op = FastOp::Lfs; break;
        case 49u: entry.op = FastOp::Lfsu; break;
        case 50u: entry.op = FastOp::Lfd; break;
        case 52u: entry.op = FastOp::Stfs; break;
        case 54u: entry.op = FastOp::Stfd; break;
        case 59u:
            entry.operand = (insn >> 6) & 31u;
            switch (xo & 31u) {
                case 18u: entry.op = FastOp::Fdivs; break;
                case 30u: entry.op = FastOp::Fnmsubs; break;
                case 20u: entry.op = FastOp::Fsubs; break;
                case 21u: entry.op = FastOp::Fadds; break;
                case 25u: entry.op = FastOp::Fmuls; break;
                case 29u: entry.op = FastOp::Fmadds; break;
                default: break;
            }
            break;
        case 63u:
            entry.operand = (insn >> 6) & 31u;
            switch (xo) {
                case 72u: entry.op = FastOp::Fmr; break;
                case 0u: entry.op = FastOp::Fcmp; break;
                case 32u: entry.op = FastOp::Fcmp; break;
                case 15u: entry.op = FastOp::Fctiwz; break;
                case 12u: entry.op = FastOp::Frsp; break;
                case 40u: entry.op = FastOp::Fneg; break;
                case 264u: entry.op = FastOp::Fabs; break;
                default:
                    switch (xo & 31u) {
                        case 18u: entry.op = FastOp::Fdiv; break;
                        case 29u: entry.op = FastOp::Fmadd; break;
                        default: break;
                    }
                    break;
            }
            break;
        default: break;
    }
}

namespace {

void write_single_result(PPCContext& ctx, uint32_t reg, float value, bool record) noexcept {
    ctx.f[reg] = static_cast<double>(value);
    ctx.ps0[reg] = value;
    ctx.ps1[reg] = value;
    if (record) ctx.update_cr1_from_fpscr();
}

bool execute_generic(PPCContext& ctx, Memory& mem, uint32_t insn,
                     uint32_t next_pc, uint32_t& target_pc) {
    const uint32_t op   = (insn >> 26) & 0x3Fu;
    const uint32_t rd   = (insn >> 21) & 0x1Fu;
    const uint32_t ra   = (insn >> 16) & 0x1Fu;
    const uint32_t rb   = (insn >> 11) & 0x1Fu;
    const uint32_t rc   = insn & 1u;
    const uint32_t uimm = insn & 0xFFFFu;
    const int32_t  simm = sign_ext16(insn);

    auto ea_d = [&]() -> uint32_t {
        return (ra == 0u ? 0u : ctx.r[ra]) + static_cast<uint32_t>(simm);
    };

    const auto read_s16 = [&](uint32_t addr) {
        return static_cast<int16_t>(read_mem1<&Memory::read_u16>(mem, addr));
    };
    const auto read_f32 = [&](uint32_t addr) {
        return std::bit_cast<float>(read_mem1<&Memory::read_u32>(mem, addr));
    };
    const auto read_f64 = [&](uint32_t addr) {
        return std::bit_cast<double>(read_mem1<&Memory::read_u64>(mem, addr));
    };
    const auto write_f32 = [&](uint32_t addr, float value) {
        write_mem1<&Memory::write_u32>(mem, addr, std::bit_cast<uint32_t>(value));
    };
    const auto write_f64 = [&](uint32_t addr, double value) {
        write_mem1<&Memory::write_u64>(mem, addr, std::bit_cast<uint64_t>(value));
    };

    switch (op) {
        case 4u: { // Gekko Paired-Singles (ps_*) & Locked Cache dcbz_l
            const uint32_t xo10 = (insn >> 1) & 0x3FFu;
            const uint32_t xo6  = (insn >> 1) & 0x3Fu;
            const uint32_t xo5  = (insn >> 1) & 0x1Fu;
            const uint32_t frc  = (insn >> 6) & 0x1Fu;
            auto sync_f = [&](uint32_t reg) { ctx.f[reg] = static_cast<double>(ctx.ps0[reg]); };

            if (xo10 == 1014u) { // dcbz_l (Locked L1 Cache zero 32-byte block)
                const uint32_t ea = ((ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb]) & ~31u;
                mem.zero_range(ea, 32u);
            } else if (xo6 == 6u || xo6 == 38u) { // psq_lx / psq_lux
                const uint32_t ea = (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb];
                const bool w_bit = ((insn >> 10) & 1u) != 0u;
                const uint32_t gqr_i = (insn >> 7) & 7u;
                ctx.psq_load(mem, rd, ea, w_bit, gqr_i);
                if (xo6 == 38u && ra != 0u) ctx.r[ra] = ea;
            } else if (xo6 == 7u || xo6 == 39u) { // psq_stx / psq_stux
                const uint32_t ea = (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb];
                const bool w_bit = ((insn >> 10) & 1u) != 0u;
                const uint32_t gqr_i = (insn >> 7) & 7u;
                ctx.psq_store(mem, rd, ea, w_bit, gqr_i);
                if (xo6 == 39u && ra != 0u) ctx.r[ra] = ea;
            } else if (xo10 == 0u || xo10 == 32u) { // ps_cmpu0 / ps_cmpo0
                const uint8_t bits = fp_compare_bits(ctx.ps0[ra], ctx.ps0[rb]);
                ctx.cr[(insn >> 23) & 7u] = bits;
                ctx.fpscr = (ctx.fpscr & ~0x0000F000u) | (static_cast<uint32_t>(bits) << 12);
            } else if (xo10 == 64u || xo10 == 96u) { // ps_cmpu1 / ps_cmpo1
                const uint8_t bits = fp_compare_bits(ctx.ps1[ra], ctx.ps1[rb]);
                ctx.cr[(insn >> 23) & 7u] = bits;
                ctx.fpscr = (ctx.fpscr & ~0x0000F000u) | (static_cast<uint32_t>(bits) << 12);
            } else if (xo10 == 40u) { // ps_neg
                ctx.ps0[rd] = -ctx.ps0[rb]; ctx.ps1[rd] = -ctx.ps1[rb]; sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 72u) { // ps_mr
                ctx.ps0[rd] = ctx.ps0[rb]; ctx.ps1[rd] = ctx.ps1[rb]; sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 136u) { // ps_nabs
                ctx.ps0[rd] = -std::fabs(ctx.ps0[rb]); ctx.ps1[rd] = -std::fabs(ctx.ps1[rb]); sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 264u) { // ps_abs
                ctx.ps0[rd] = std::fabs(ctx.ps0[rb]); ctx.ps1[rd] = std::fabs(ctx.ps1[rb]); sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 528u) { // ps_merge00
                const float a = ctx.ps0[ra]; const float b = ctx.ps0[rb];
                ctx.ps0[rd] = a; ctx.ps1[rd] = b; sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 560u) { // ps_merge01
                const float a = ctx.ps0[ra]; const float b = ctx.ps1[rb];
                ctx.ps0[rd] = a; ctx.ps1[rd] = b; sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 592u) { // ps_merge10
                const float a = ctx.ps1[ra]; const float b = ctx.ps0[rb];
                ctx.ps0[rd] = a; ctx.ps1[rd] = b; sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 624u) { // ps_merge11
                const float a = ctx.ps1[ra]; const float b = ctx.ps1[rb];
                ctx.ps0[rd] = a; ctx.ps1[rd] = b; sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            } else {
                float r0 = 0.0f;
                float r1 = 0.0f;
                switch (xo5) {
                    case 10u: r0 = ctx.ps0[ra] + ctx.ps1[rb]; r1 = ctx.ps1[frc]; break; // ps_sum0
                    case 11u: r0 = ctx.ps0[frc]; r1 = ctx.ps0[ra] + ctx.ps1[rb]; break; // ps_sum1
                    case 12u: r0 = ctx.ps0[ra] * ctx.ps0[frc]; r1 = ctx.ps1[ra] * ctx.ps0[frc]; break; // ps_muls0
                    case 13u: r0 = ctx.ps0[ra] * ctx.ps1[frc]; r1 = ctx.ps1[ra] * ctx.ps1[frc]; break; // ps_muls1
                    case 14u: // ps_madds0
                        r0 = static_cast<float>(std::fma(static_cast<double>(ctx.ps0[ra]), static_cast<double>(ctx.ps0[frc]), static_cast<double>(ctx.ps0[rb])));
                        r1 = static_cast<float>(std::fma(static_cast<double>(ctx.ps1[ra]), static_cast<double>(ctx.ps0[frc]), static_cast<double>(ctx.ps1[rb])));
                        break;
                    case 15u: // ps_madds1
                        r0 = static_cast<float>(std::fma(static_cast<double>(ctx.ps0[ra]), static_cast<double>(ctx.ps1[frc]), static_cast<double>(ctx.ps0[rb])));
                        r1 = static_cast<float>(std::fma(static_cast<double>(ctx.ps1[ra]), static_cast<double>(ctx.ps1[frc]), static_cast<double>(ctx.ps1[rb])));
                        break;
                    case 18u: r0 = ctx.ps0[ra] / ctx.ps0[rb]; r1 = ctx.ps1[ra] / ctx.ps1[rb]; break; // ps_div
                    case 20u: r0 = ctx.ps0[ra] - ctx.ps0[rb]; r1 = ctx.ps1[ra] - ctx.ps1[rb]; break; // ps_sub
                    case 21u: r0 = ctx.ps0[ra] + ctx.ps0[rb]; r1 = ctx.ps1[ra] + ctx.ps1[rb]; break; // ps_add
                    case 23u: r0 = (ctx.ps0[ra] >= 0.0f) ? ctx.ps0[frc] : ctx.ps0[rb]; r1 = (ctx.ps1[ra] >= 0.0f) ? ctx.ps1[frc] : ctx.ps1[rb]; break; // ps_sel
                    case 24u: r0 = 1.0f / ctx.ps0[rb]; r1 = 1.0f / ctx.ps1[rb]; break; // ps_res
                    case 25u: r0 = ctx.ps0[ra] * ctx.ps0[frc]; r1 = ctx.ps1[ra] * ctx.ps1[frc]; break; // ps_mul
                    case 26u: r0 = 1.0f / std::sqrt(ctx.ps0[rb]); r1 = 1.0f / std::sqrt(ctx.ps1[rb]); break; // ps_rsqrte
                    case 28u: // ps_msub
                        r0 = static_cast<float>(std::fma(static_cast<double>(ctx.ps0[ra]), static_cast<double>(ctx.ps0[frc]), -static_cast<double>(ctx.ps0[rb])));
                        r1 = static_cast<float>(std::fma(static_cast<double>(ctx.ps1[ra]), static_cast<double>(ctx.ps1[frc]), -static_cast<double>(ctx.ps1[rb])));
                        break;
                    case 29u: // ps_madd
                        r0 = static_cast<float>(std::fma(static_cast<double>(ctx.ps0[ra]), static_cast<double>(ctx.ps0[frc]), static_cast<double>(ctx.ps0[rb])));
                        r1 = static_cast<float>(std::fma(static_cast<double>(ctx.ps1[ra]), static_cast<double>(ctx.ps1[frc]), static_cast<double>(ctx.ps1[rb])));
                        break;
                    case 30u: // ps_nmsub
                        r0 = -static_cast<float>(std::fma(static_cast<double>(ctx.ps0[ra]), static_cast<double>(ctx.ps0[frc]), -static_cast<double>(ctx.ps0[rb])));
                        r1 = -static_cast<float>(std::fma(static_cast<double>(ctx.ps1[ra]), static_cast<double>(ctx.ps1[frc]), -static_cast<double>(ctx.ps1[rb])));
                        break;
                    case 31u: // ps_nmadd
                        r0 = -static_cast<float>(std::fma(static_cast<double>(ctx.ps0[ra]), static_cast<double>(ctx.ps0[frc]), static_cast<double>(ctx.ps0[rb])));
                        r1 = -static_cast<float>(std::fma(static_cast<double>(ctx.ps1[ra]), static_cast<double>(ctx.ps1[frc]), static_cast<double>(ctx.ps1[rb])));
                        break;
                    default:
                        return false;
                }
                ctx.ps0[rd] = r0;
                ctx.ps1[rd] = r1;
                sync_f(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            }
            break;
        }
        case 7u: { // mulli (unsigned low-32 multiply avoids signed overflow UB)
            const uint32_t mulli_imm = static_cast<uint32_t>(static_cast<int32_t>(simm));
            ctx.r[rd] = ctx.r[ra] * mulli_imm;
            break;
        }
        case 8u: { // subfic
            const uint32_t a = ctx.r[ra] ^ 0xFFFFFFFFu;
            const uint32_t b = static_cast<uint32_t>(simm);
            const uint64_t sum = static_cast<uint64_t>(a) + static_cast<uint64_t>(b) + 1ull;
            ctx.r[rd] = static_cast<uint32_t>(sum);
            ctx.set_ca(sum > 0xFFFFFFFFull);
            break;
        }
        case 12u:   // addic
        case 13u: { // addic.
            const uint64_t sum = static_cast<uint64_t>(ctx.r[ra]) + static_cast<uint64_t>(static_cast<uint32_t>(simm));
            ctx.r[rd] = static_cast<uint32_t>(sum);
            ctx.set_ca(sum > 0xFFFFFFFFull);
            if (op == 13u) ctx.update_cr0(ctx.r[rd]);
            break;
        }
        case 17u: { // sc (System Call - on GameCube used by OSInit / cache/sync helpers)
            ctx.srr0 = next_pc;
            ctx.srr1 = ctx.msr;
            break;
        }
        case 19u: { // XL-form branches & CR logical ops
            const uint32_t xo = (insn >> 1) & 0x3FFu;
            if (xo == 50u) { // rfi
                ctx.msr = ctx.srr1;
                target_pc = ctx.srr0 & 0xFFFFFFFCu;
            } else if (xo == 150u) { // isync
                // Serializing instruction barrier
            } else if (xo == 0u) { // mcrf
                ctx.cr[(rd >> 2) & 7u] = ctx.cr[(ra >> 2) & 7u];
            } else if (xo == 257u || xo == 449u || xo == 193u || xo == 225u ||
                       xo == 33u  || xo == 289u || xo == 129u || xo == 417u) {
                const bool a = ctx.get_cr_bit(ra);
                const bool b = ctx.get_cr_bit(rb);
                bool res = false;
                switch (xo) {
                    case 257u: res = (a && b); break;       // crand
                    case 449u: res = (a || b); break;       // cror
                    case 193u: res = (a != b); break;       // crxor
                    case 225u: res = !(a && b); break;      // crnand
                    case 33u:  res = !(a || b); break;      // crnor
                    case 289u: res = (a == b); break;       // creqv
                    case 129u: res = (a && !b); break;      // crandc
                    case 417u: res = (a || !b); break;      // crorc
                    default: break;
                }
                ctx.set_cr_bit(rd, res);
            } else {
                return false;
            }
            break;
        }
        case 20u: { // rlwimi
            const uint32_t sh = rb;
            const uint32_t mb = (insn >> 6) & 0x1Fu;
            const uint32_t me = (insn >> 1) & 0x1Fu;
            const uint32_t m  = ppc_mask(mb, me);
            const uint32_t r  = rotl32(ctx.r[rd], sh);
            ctx.r[ra] = (r & m) | (ctx.r[ra] & ~m);
            if (rc) ctx.update_cr0(ctx.r[ra]);
            break;
        }
        case 23u: { // rlwnm
            const uint32_t sh = ctx.r[rb] & 31u;
            const uint32_t mb = (insn >> 6) & 0x1Fu;
            const uint32_t me = (insn >> 1) & 0x1Fu;
            ctx.r[ra] = rotl32(ctx.r[rd], sh) & ppc_mask(mb, me);
            if (rc) ctx.update_cr0(ctx.r[ra]);
            break;
        }
        case 26u: ctx.r[ra] = ctx.r[rd] ^ uimm; break;          // xori
        case 27u: ctx.r[ra] = ctx.r[rd] ^ (uimm << 16); break;  // xoris
        case 29u: ctx.r[ra] = ctx.r[rd] & (uimm << 16); ctx.update_cr0(ctx.r[ra]); break; // andis.
        case 31u: { // X / XO extended integer, SPR, cache & indexed load/store
            uint32_t xo = (insn >> 1) & 0x3FFu;
            switch (xo) {
                case 520: case 522: case 552: case 616: case 648: case 650:
                case 712: case 714: case 744: case 746: case 747: case 778:
                case 971: case 1003:
                    xo -= 512;
                    aot::set_overflow(ctx, xo, ctx.r[ra], ctx.r[rb]);
                    break;
                default: break;
            }
            switch (xo) {
                case 40: case 235: case 266:
                    if (xo == 40) ctx.r[rd] = ctx.r[rb] - ctx.r[ra];
                    else if (xo == 235) ctx.r[rd] = ctx.r[ra] * ctx.r[rb];
                    else ctx.r[rd] = ctx.r[ra] + ctx.r[rb];
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                case 10u: { // addc
                    const uint64_t s = static_cast<uint64_t>(ctx.r[ra]) + static_cast<uint64_t>(ctx.r[rb]);
                    ctx.r[rd] = static_cast<uint32_t>(s);
                    ctx.set_ca(s > 0xFFFFFFFFull);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 138u: { // adde
                    const uint64_t s = static_cast<uint64_t>(ctx.r[ra]) + static_cast<uint64_t>(ctx.r[rb]) + (ctx.get_ca() ? 1ull : 0ull);
                    ctx.r[rd] = static_cast<uint32_t>(s);
                    ctx.set_ca(s > 0xFFFFFFFFull);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 202u: { // addze
                    const uint64_t s = static_cast<uint64_t>(ctx.r[ra]) + (ctx.get_ca() ? 1ull : 0ull);
                    ctx.r[rd] = static_cast<uint32_t>(s);
                    ctx.set_ca(s > 0xFFFFFFFFull);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 234u: { // addme
                    const uint64_t s = static_cast<uint64_t>(ctx.r[ra]) + 0xFFFFFFFFull + (ctx.get_ca() ? 1ull : 0ull);
                    ctx.r[rd] = static_cast<uint32_t>(s);
                    ctx.set_ca(s > 0xFFFFFFFFull);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 8u: { // subfc
                    const uint64_t s = static_cast<uint64_t>(ctx.r[ra] ^ 0xFFFFFFFFu) + static_cast<uint64_t>(ctx.r[rb]) + 1ull;
                    ctx.r[rd] = static_cast<uint32_t>(s);
                    ctx.set_ca(s > 0xFFFFFFFFull);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 136u: { // subfe
                    const uint64_t s = static_cast<uint64_t>(ctx.r[ra] ^ 0xFFFFFFFFu) + static_cast<uint64_t>(ctx.r[rb]) + (ctx.get_ca() ? 1ull : 0ull);
                    ctx.r[rd] = static_cast<uint32_t>(s);
                    ctx.set_ca(s > 0xFFFFFFFFull);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 200u: { // subfze
                    const uint64_t s = static_cast<uint64_t>(ctx.r[ra] ^ 0xFFFFFFFFu) + (ctx.get_ca() ? 1ull : 0ull);
                    ctx.r[rd] = static_cast<uint32_t>(s);
                    ctx.set_ca(s > 0xFFFFFFFFull);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 232u: { // subfme
                    const uint64_t s = static_cast<uint64_t>(ctx.r[ra] ^ 0xFFFFFFFFu) + 0xFFFFFFFFull + (ctx.get_ca() ? 1ull : 0ull);
                    ctx.r[rd] = static_cast<uint32_t>(s);
                    ctx.set_ca(s > 0xFFFFFFFFull);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 104u: // neg
                    ctx.r[rd] = 0u - ctx.r[ra];
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                case 75u: { // mulhw
                    const int64_t p = static_cast<int64_t>(static_cast<int32_t>(ctx.r[ra])) * static_cast<int64_t>(static_cast<int32_t>(ctx.r[rb]));
                    ctx.r[rd] = static_cast<uint32_t>(static_cast<uint64_t>(p) >> 32);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 11u: { // mulhwu
                    const uint64_t p = static_cast<uint64_t>(ctx.r[ra]) * static_cast<uint64_t>(ctx.r[rb]);
                    ctx.r[rd] = static_cast<uint32_t>(p >> 32);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 491u: { // divw
                    const int32_t a = static_cast<int32_t>(ctx.r[ra]);
                    const int32_t b = static_cast<int32_t>(ctx.r[rb]);
                    ctx.r[rd] = (b == 0 || (a == (std::numeric_limits<int32_t>::min)() && b == -1)) ? 0u : static_cast<uint32_t>(a / b);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 459u: { // divwu
                    ctx.r[rd] = (ctx.r[rb] == 0u) ? 0u : (ctx.r[ra] / ctx.r[rb]);
                    if (rc) ctx.update_cr0(ctx.r[rd]);
                    break;
                }
                case 28u:  ctx.r[ra] = ctx.r[rd] & ctx.r[rb];  if (rc) ctx.update_cr0(ctx.r[ra]); break; // and
                case 60u:  ctx.r[ra] = ctx.r[rd] & ~ctx.r[rb]; if (rc) ctx.update_cr0(ctx.r[ra]); break; // andc
                case 412u: ctx.r[ra] = ctx.r[rd] | ~ctx.r[rb]; if (rc) ctx.update_cr0(ctx.r[ra]); break; // orc
                case 316u: ctx.r[ra] = ctx.r[rd] ^ ctx.r[rb];  if (rc) ctx.update_cr0(ctx.r[ra]); break; // xor
                case 476u: ctx.r[ra] = ~(ctx.r[rd] & ctx.r[rb]); if (rc) ctx.update_cr0(ctx.r[ra]); break; // nand
                case 124u: ctx.r[ra] = ~(ctx.r[rd] | ctx.r[rb]); if (rc) ctx.update_cr0(ctx.r[ra]); break; // nor
                case 284u: ctx.r[ra] = ~(ctx.r[rd] ^ ctx.r[rb]); if (rc) ctx.update_cr0(ctx.r[ra]); break; // eqv
                case 954u: ctx.r[ra] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(ctx.r[rd] & 0xFFu))); if (rc) ctx.update_cr0(ctx.r[ra]); break; // extsb
                case 922u: ctx.r[ra] = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(ctx.r[rd] & 0xFFFFu))); if (rc) ctx.update_cr0(ctx.r[ra]); break; // extsh
                case 26u:  ctx.r[ra] = static_cast<uint32_t>(std::countl_zero(ctx.r[rd])); if (rc) ctx.update_cr0(ctx.r[ra]); break; // cntlzw
                case 24u: { // slw
                    const uint32_t s = ctx.r[rb] & 0x3Fu;
                    ctx.r[ra] = (s < 32u) ? (ctx.r[rd] << s) : 0u;
                    if (rc) ctx.update_cr0(ctx.r[ra]);
                    break;
                }
                case 536u: { // srw
                    const uint32_t s = ctx.r[rb] & 0x3Fu;
                    ctx.r[ra] = (s < 32u) ? (ctx.r[rd] >> s) : 0u;
                    if (rc) ctx.update_cr0(ctx.r[ra]);
                    break;
                }
                case 792u: { // sraw
                    const uint32_t s = ctx.r[rb] & 0x3Fu;
                    const int32_t sv = static_cast<int32_t>(ctx.r[rd]);
                    if (s == 0u) {
                        ctx.r[ra] = ctx.r[rd];
                        ctx.set_ca(false);
                    } else if (s < 32u) {
                        ctx.r[ra] = static_cast<uint32_t>(sv >> s);
                        ctx.set_ca(sv < 0 && ((static_cast<uint32_t>(sv) & ((1u << s) - 1u)) != 0u));
                    } else {
                        ctx.r[ra] = (sv < 0) ? 0xFFFFFFFFu : 0u;
                        ctx.set_ca(sv < 0);
                    }
                    if (rc) ctx.update_cr0(ctx.r[ra]);
                    break;
                }
                case 824u: { // srawi
                    const uint32_t s = rb;
                    const int32_t sv = static_cast<int32_t>(ctx.r[rd]);
                    if (s == 0u) {
                        ctx.r[ra] = ctx.r[rd];
                        ctx.set_ca(false);
                    } else {
                        ctx.r[ra] = static_cast<uint32_t>(sv >> s);
                        ctx.set_ca(sv < 0 && ((static_cast<uint32_t>(sv) & ((1u << s) - 1u)) != 0u));
                    }
                    if (rc) ctx.update_cr0(ctx.r[ra]);
                    break;
                }
                case 339u: { // mfspr
                    const uint32_t spr = ((rb << 5) | ra);
                    if (spr == 1u)       ctx.r[rd] = ctx.xer;
                    else if (spr == 22u) ctx.r[rd] = ctx.dec;
                    else if (spr == 25u) ctx.r[rd] = ctx.sdr1;
                    else if (spr == 26u) ctx.r[rd] = ctx.srr0;
                    else if (spr == 27u) ctx.r[rd] = ctx.srr1;
                    else if (spr == 268u) ctx.r[rd] = static_cast<uint32_t>(ctx.tb_ticks & 0xFFFFFFFFu);
                    else if (spr == 269u) ctx.r[rd] = static_cast<uint32_t>(ctx.tb_ticks >> 32);
                    else if (spr >= 272u && spr <= 275u) ctx.r[rd] = ctx.sprg[spr - 272u];
                    else if (spr == 287u) ctx.r[rd] = kGekkoPvr;
                    else if (spr >= 528u && spr <= 535u) ctx.r[rd] = ctx.ibat[spr - 528u];
                    else if (spr >= 536u && spr <= 543u) ctx.r[rd] = ctx.dbat[spr - 536u];
                    else if (spr >= 912u && spr <= 919u) ctx.r[rd] = ctx.gqr[spr - 912u];
                    else if (spr == 920u) ctx.r[rd] = ctx.hid2;
                    else if (spr == 921u) ctx.r[rd] = ctx.wpar;
                    else if (spr == 922u) ctx.r[rd] = ctx.dma_u;
                    else if (spr == 923u) ctx.r[rd] = ctx.dma_l & ~2u; // DMA_T=0 (transfer complete)
                    else if (spr == 952u) ctx.r[rd] = ctx.mmcr0;
                    else if (spr == 953u) ctx.r[rd] = ctx.pmc[0];
                    else if (spr == 954u) ctx.r[rd] = ctx.pmc[1];
                    else if (spr == 956u) ctx.r[rd] = ctx.mmcr1;
                    else if (spr == 957u) ctx.r[rd] = ctx.pmc[2];
                    else if (spr == 958u) ctx.r[rd] = ctx.pmc[3];
                    else if (spr == 1008u) ctx.r[rd] = ctx.hid0;
                    else if (spr == 1009u) ctx.r[rd] = ctx.hid1;
                    else if (spr == 1017u) ctx.r[rd] = ctx.l2cr;
                    else ctx.r[rd] = 0u;
                    break;
                }
                case 467u: { // mtspr
                    const uint32_t spr = ((rb << 5) | ra);
                    if (spr == 1u)       ctx.xer  = ctx.r[rd];
                    else if (spr == 22u) ctx.dec  = ctx.r[rd];
                    else if (spr == 25u) ctx.sdr1 = ctx.r[rd];
                    else if (spr == 26u) ctx.srr0 = ctx.r[rd];
                    else if (spr == 27u) ctx.srr1 = ctx.r[rd];
                    else if (spr == 284u) ctx.tb_ticks = (ctx.tb_ticks & 0xFFFFFFFF00000000ull) | ctx.r[rd];
                    else if (spr == 285u) ctx.tb_ticks = (ctx.tb_ticks & 0x00000000FFFFFFFFull) | (static_cast<uint64_t>(ctx.r[rd]) << 32);
                    else if (spr >= 272u && spr <= 275u) ctx.sprg[spr - 272u] = ctx.r[rd];
                    else if (spr >= 528u && spr <= 535u) ctx.ibat[spr - 528u] = ctx.r[rd];
                    else if (spr >= 536u && spr <= 543u) ctx.dbat[spr - 536u] = ctx.r[rd];
                    else if (spr >= 912u && spr <= 919u) ctx.gqr[spr - 912u] = ctx.r[rd];
                    else if (spr == 920u) ctx.hid2  = ctx.r[rd];
                    else if (spr == 921u) ctx.wpar  = ctx.r[rd];
                    else if (spr == 922u) ctx.dma_u = ctx.r[rd];
                    else if (spr == 923u) {
                        ctx.dma_l = ctx.r[rd];
                        if ((ctx.dma_l & 2u) != 0u) { // DMA_T trigger bit
                            const uint32_t mem_phys = ctx.dma_u & ~31u;
                            const uint32_t mem_va   = kGcRamBase | (mem_phys & 0x01FFFFFFu);
                            const uint32_t lc_va    = ctx.dma_l & ~31u;
                            uint32_t blocks         = ((ctx.dma_u & 0x1Fu) << 2) | ((ctx.dma_l >> 2) & 0x3u);
                            if (blocks == 0u) blocks = 128u;
                            const size_t nbytes     = static_cast<size_t>(blocks) * 32u;
                            const bool is_load_lc   = ((ctx.dma_l >> 4) & 1u) != 0u;
                            std::vector<uint8_t> tmp(nbytes, 0u);
                            if (is_load_lc) {
                                if (mem.read_bytes(mem_va, tmp.data(), nbytes)) {
                                    mem.write_bytes(lc_va, tmp.data(), nbytes);
                                }
                            } else {
                                if (mem.read_bytes(lc_va, tmp.data(), nbytes)) {
                                    mem.write_bytes(mem_va, tmp.data(), nbytes);
                                }
                            }
                            ctx.dma_l &= ~2u; // Complete immediately
                        }
                    }
                    else if (spr == 952u) ctx.mmcr0 = ctx.r[rd];
                    else if (spr == 953u) ctx.pmc[0] = ctx.r[rd];
                    else if (spr == 954u) ctx.pmc[1] = ctx.r[rd];
                    else if (spr == 956u) ctx.mmcr1 = ctx.r[rd];
                    else if (spr == 957u) ctx.pmc[2] = ctx.r[rd];
                    else if (spr == 958u) ctx.pmc[3] = ctx.r[rd];
                    else if (spr == 1008u) ctx.hid0 = ctx.r[rd];
                    else if (spr == 1009u) ctx.hid1 = ctx.r[rd];
                    else if (spr == 1017u) ctx.l2cr = ctx.r[rd];
                    break;
                }
                case 371u: { // mftb
                    const uint32_t tbr = ((rb << 5) | ra);
                    ctx.r[rd] = (tbr == 269u) ? static_cast<uint32_t>(ctx.tb_ticks >> 32)
                                              : static_cast<uint32_t>(ctx.tb_ticks & 0xFFFFFFFFu);
                    break;
                }
                case 19u:  ctx.r[rd] = ctx.pack_cr(); break;                                // mfcr
                case 144u: ctx.unpack_cr(static_cast<uint8_t>((insn >> 12) & 0xFFu), ctx.r[rd]); break; // mtcrf
                case 512u: ctx.cr[(rd >> 2) & 7u] = static_cast<uint8_t>((ctx.xer >> 28) & 0xFu); ctx.xer &= 0x0FFFFFFFu; break; // mcrxr
                case 83u:  ctx.r[rd] = ctx.msr; break;                                      // mfmsr
                case 146u: ctx.msr = ctx.r[rd]; break;                                      // mtmsr
                case 210u: ctx.sr[ra & 15u] = ctx.r[rd]; break;                             // mtsr
                case 595u: ctx.r[rd] = ctx.sr[ra & 15u]; break;                             // mfsr
                case 1014u: { // dcbz
                    const uint32_t ea = ((ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb]) & ~31u;
                    mem.zero_range(ea, 32u);
                    break;
                }
                case 54u:  // dcbst
                case 86u:  // dcbf
                case 246u: // dcbtst
                case 278u: // dcbt
                case 306u: // tlbie
                case 470u: // dcbi
                case 566u: // tlbsync
                case 598u: // sync
                case 854u: // eieio
                    break;
                case 982u: // icbi
                    mem.invalidate_code();
                    break;
                case 20u:  ctx.r[rd] = read_mem1<&Memory::read_u32>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb]); break; // lwarx
                case 150u: write_mem1<&Memory::write_u32>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], ctx.r[rd]); ctx.cr[0] = static_cast<uint8_t>(0x2u | (ctx.get_so() ? 1u : 0u)); break; // stwcx.
                case 55u:  { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; ctx.r[rd] = read_mem1<&Memory::read_u32>(mem, ea); ctx.r[ra] = ea; break; } // lwzux
                case 87u:  ctx.r[rd] = read_mem1<&Memory::read_u8>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb]); break; // lbzx
                case 119u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; ctx.r[rd] = read_mem1<&Memory::read_u8>(mem, ea); ctx.r[ra] = ea; break; } // lbzux
                case 279u: ctx.r[rd] = read_mem1<&Memory::read_u16>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb]); break; // lhzx
                case 311u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; ctx.r[rd] = read_mem1<&Memory::read_u16>(mem, ea); ctx.r[ra] = ea; break; } // lhzux
                case 343u: ctx.r[rd] = static_cast<uint32_t>(static_cast<int32_t>(read_s16((ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb]))); break; // lhax
                case 375u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; ctx.r[rd] = static_cast<uint32_t>(static_cast<int32_t>(read_s16(ea))); ctx.r[ra] = ea; break; } // lhaux
                case 534u: ctx.r[rd] = bswap32(read_mem1<&Memory::read_u32>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb])); break; // lwbrx
                case 790u: ctx.r[rd] = bswap16(read_mem1<&Memory::read_u16>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb])); break; // lhbrx
                case 151u: write_mem1<&Memory::write_u32>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], ctx.r[rd]); break; // stwx
                case 183u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; write_mem1<&Memory::write_u32>(mem, ea, ctx.r[rd]); ctx.r[ra] = ea; break; } // stwux
                case 215u: write_mem1<&Memory::write_u8>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], static_cast<uint8_t>(ctx.r[rd] & 0xFFu)); break; // stbx
                case 247u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; write_mem1<&Memory::write_u8>(mem, ea, static_cast<uint8_t>(ctx.r[rd] & 0xFFu)); ctx.r[ra] = ea; break; } // stbux
                case 407u: write_mem1<&Memory::write_u16>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], static_cast<uint16_t>(ctx.r[rd] & 0xFFFFu)); break; // sthx
                case 439u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; write_mem1<&Memory::write_u16>(mem, ea, static_cast<uint16_t>(ctx.r[rd] & 0xFFFFu)); ctx.r[ra] = ea; break; } // sthux
                case 662u: write_mem1<&Memory::write_u32>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], bswap32(ctx.r[rd])); break; // stwbrx
                case 918u: write_mem1<&Memory::write_u16>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], bswap16(static_cast<uint16_t>(ctx.r[rd] & 0xFFFFu))); break; // sthbrx
                case 535u: { const float v = read_f32((ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb]); ctx.f[rd] = static_cast<double>(v); ctx.ps0[rd] = v; ctx.ps1[rd] = v; break; } // lfsx
                case 567u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; const float v = read_f32(ea); ctx.f[rd] = static_cast<double>(v); ctx.ps0[rd] = v; ctx.ps1[rd] = v; ctx.r[ra] = ea; break; } // lfsux
                case 599u: ctx.f[rd] = read_f64((ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb]); ctx.ps0[rd] = static_cast<float>(ctx.f[rd]); break; // lfdx
                case 631u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; ctx.f[rd] = read_f64(ea); ctx.ps0[rd] = static_cast<float>(ctx.f[rd]); ctx.r[ra] = ea; break; } // lfdux
                case 663u: write_f32((ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], static_cast<float>(ctx.f[rd])); break; // stfsx
                case 695u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; write_f32(ea, static_cast<float>(ctx.f[rd])); ctx.r[ra] = ea; break; } // stfsux
                case 727u: write_f64((ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], ctx.f[rd]); break; // stfdx
                case 759u: { const uint32_t ea = ctx.r[ra] + ctx.r[rb]; write_f64(ea, ctx.f[rd]); ctx.r[ra] = ea; break; } // stfdux
                case 983u: { // stfiwx
                    uint64_t raw = 0;
                    std::memcpy(&raw, &ctx.f[rd], sizeof(uint64_t));
                    write_mem1<&Memory::write_u32>(mem, (ra == 0u ? 0u : ctx.r[ra]) + ctx.r[rb], static_cast<uint32_t>(raw & 0xFFFFFFFFu));
                    break;
                }
                default:
                    return false;
            }
            break;
        }
        case 35u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); ctx.r[rd] = read_mem1<&Memory::read_u8>(mem, ea); if (ra != 0u && ra != rd) ctx.r[ra] = ea; break; } // lbzu
        case 39u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); write_mem1<&Memory::write_u8>(mem, ea, static_cast<uint8_t>(ctx.r[rd] & 0xFFu)); if (ra != 0u) ctx.r[ra] = ea; break; } // stbu
        case 41u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); ctx.r[rd] = read_mem1<&Memory::read_u16>(mem, ea); if (ra != 0u && ra != rd) ctx.r[ra] = ea; break; } // lhzu
        case 43u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); ctx.r[rd] = static_cast<uint32_t>(static_cast<int32_t>(read_s16(ea))); if (ra != 0u && ra != rd) ctx.r[ra] = ea; break; } // lhau
        case 45u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); write_mem1<&Memory::write_u16>(mem, ea, static_cast<uint16_t>(ctx.r[rd] & 0xFFFFu)); if (ra != 0u) ctx.r[ra] = ea; break; } // sthu
        case 46u: { // lmw
            uint32_t ea = ea_d();
            for (uint32_t reg = rd; reg < 32u; ++reg, ea += 4u) ctx.r[reg] = read_mem1<&Memory::read_u32>(mem, ea);
            break;
        }
        case 47u: { // stmw
            uint32_t ea = ea_d();
            for (uint32_t reg = rd; reg < 32u; ++reg, ea += 4u) write_mem1<&Memory::write_u32>(mem, ea, ctx.r[reg]);
            break;
        }
        case 49u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); const float v = read_f32(ea); ctx.f[rd] = static_cast<double>(v); ctx.ps0[rd] = v; ctx.ps1[rd] = v; if (ra != 0u) ctx.r[ra] = ea; break; } // lfsu
        case 51u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); ctx.f[rd] = read_f64(ea); ctx.ps0[rd] = static_cast<float>(ctx.f[rd]); if (ra != 0u) ctx.r[ra] = ea; break; } // lfdu
        case 53u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); write_f32(ea, static_cast<float>(ctx.f[rd])); if (ra != 0u) ctx.r[ra] = ea; break; } // stfsu
        case 55u: { const uint32_t ea = ctx.r[ra] + static_cast<uint32_t>(simm); write_f64(ea, ctx.f[rd]); if (ra != 0u) ctx.r[ra] = ea; break; } // stfdu
        case 56u:   // psq_l
        case 57u: { // psq_lu
            const int32_t  d12   = sign_ext12(insn);
            const bool     w_bit = ((insn >> 15) & 1u) != 0u;
            const uint32_t gqr_i = (insn >> 12) & 7u;
            const uint32_t ea    = (ra == 0u ? 0u : ctx.r[ra]) + static_cast<uint32_t>(d12);
            ctx.psq_load(mem, rd, ea, w_bit, gqr_i);
            if (op == 57u && ra != 0u) ctx.r[ra] = ea;
            break;
        }
        case 60u:   // psq_st
        case 61u: { // psq_stu
            const int32_t  d12   = sign_ext12(insn);
            const bool     w_bit = ((insn >> 15) & 1u) != 0u;
            const uint32_t gqr_i = (insn >> 12) & 7u;
            const uint32_t ea    = (ra == 0u ? 0u : ctx.r[ra]) + static_cast<uint32_t>(d12);
            ctx.psq_store(mem, rd, ea, w_bit, gqr_i);
            if (op == 61u && ra != 0u) ctx.r[ra] = ea;
            break;
        }
        case 59u: { // Single-precision FP
            const uint32_t xo5 = (insn >> 1) & 0x1Fu;
            const uint32_t frc = (insn >> 6) & 0x1Fu;
            float res = 0.0f;
            if (xo5 == 18u) res = static_cast<float>(ctx.f[ra] / ctx.f[rb]); // fdivs
            else if (xo5 == 24u) { // fres
                const double denom = ctx.f[rb];
                if (denom == 0.0) {
                    ctx.fpscr |= 0x84000000u; // FX | ZX
                }
                res = static_cast<float>(1.0 / denom);
            }
            else if (xo5 == 28u) res = static_cast<float>(std::fma(ctx.f[ra], ctx.f[frc], -ctx.f[rb])); // fmsubs
            else if (xo5 == 31u) res = -static_cast<float>(std::fma(ctx.f[ra], ctx.f[frc], ctx.f[rb])); // fnmadds
            else if (xo5 == 30u) res = -static_cast<float>(std::fma(ctx.f[ra], ctx.f[frc], -ctx.f[rb]));// fnmsubs
            else return false;
            write_single_result(ctx, rd, res, rc != 0u);
            break;
        }
        case 63u: { // Double-precision FP & FPSCR
            const uint32_t xo10 = (insn >> 1) & 0x3FFu;
            const uint32_t xo5  = (insn >> 1) & 0x1Fu;
            const uint32_t frc  = (insn >> 6) & 0x1Fu;
            auto recalc_fpscr_summary = [&]() noexcept {
                // FEX (bit 1 = 0x40000000) and VX (bit 2 = 0x20000000) are read-only summary bits
                constexpr uint32_t kVxMask = 0x01F80700u;
                const bool vx = (ctx.fpscr & kVxMask) != 0u;
                const bool fex =
                    (vx && ((ctx.fpscr & 0x00000080u) != 0u)) ||
                    (((ctx.fpscr >> 24) & 0x1Eu & ((ctx.fpscr >> 3) & 0x0Fu)) != 0u);
                ctx.fpscr = (ctx.fpscr & ~0x60000000u)
                          | (fex ? 0x40000000u : 0u)
                          | (vx  ? 0x20000000u : 0u);
            };
            auto sync_ps0 = [&](uint32_t reg) noexcept {
                ctx.ps0[reg] = static_cast<float>(ctx.f[reg]);
            };
            if (xo10 == 711u) { // mtfsf FM, frB (e.g. 0xFDFE058E in __OSFPRInit)
                const uint32_t fm = (insn >> 17) & 0xFFu;
                uint64_t raw = 0;
                std::memcpy(&raw, &ctx.f[rb], sizeof(uint64_t));
                const uint32_t src = static_cast<uint32_t>(raw & 0xFFFFFFFFu);
                uint32_t mask = 0u;
                for (int i = 0; i < 8; ++i) {
                    if ((fm >> (7 - i)) & 1u) {
                        mask |= (0xFu << ((7 - i) * 4));
                    }
                }
                mask &= ~0x60000000u; // protect FEX / VX read-only summary bits
                ctx.fpscr = (ctx.fpscr & ~mask) | (src & mask);
                recalc_fpscr_summary();
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 583u) { // mffs frD
                const uint64_t raw = 0xFFF8000000000000ull | static_cast<uint64_t>(ctx.fpscr);
                std::memcpy(&ctx.f[rd], &raw, sizeof(double));
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 64u) { // mcrfs crfD, crfS
                const uint32_t crfd = (rd >> 2) & 7u;
                const uint32_t crfs = (ra >> 2) & 7u;
                ctx.cr[crfd] = static_cast<uint8_t>((ctx.fpscr >> ((7u - crfs) * 4u)) & 0xFu);
                static constexpr uint32_t kMcrfsClear[8] = {
                    0x80000000u, 0x1E000000u, 0x01F00000u, 0x00080000u,
                    0x00000000u, 0x00000700u, 0x00000000u, 0x00000000u
                };
                ctx.fpscr &= ~kMcrfsClear[crfs];
                recalc_fpscr_summary();
            } else if (xo10 == 134u) { // mtfsfi crfD, IMM
                const uint32_t crfd  = (rd >> 2) & 7u;
                const uint32_t imm4  = (insn >> 12) & 0xFu;
                const uint32_t shift = (7u - crfd) * 4u;
                const uint32_t mask  = (0xFu << shift) & ~0x60000000u;
                ctx.fpscr = (ctx.fpscr & ~mask) | ((imm4 << shift) & mask);
                recalc_fpscr_summary();
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 70u) { // mtfsb0 crbD
                const uint32_t bit = 1u << (31u - rd);
                if ((bit & 0x60000000u) == 0u) {
                    ctx.fpscr &= ~bit;
                    recalc_fpscr_summary();
                }
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 38u) { // mtfsb1 crbD
                const uint32_t bit = 1u << (31u - rd);
                if ((bit & 0x60000000u) == 0u) {
                    ctx.fpscr |= bit;
                    recalc_fpscr_summary();
                }
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo10 == 40u)    { ctx.f[rd] = -ctx.f[rb];            sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fneg
            else if (xo10 == 264u)   { ctx.f[rd] = std::fabs(ctx.f[rb]);  sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fabs
            else if (xo10 == 136u)   { ctx.f[rd] = -std::fabs(ctx.f[rb]); sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fnabs
            else if (xo10 == 12u)    { ctx.f[rd] = static_cast<double>(static_cast<float>(ctx.f[rb])); sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // frsp
            else if (xo10 == 0u || xo10 == 32u) { // fcmpu / fcmpo
                const uint8_t bits = fp_compare_bits(ctx.f[ra], ctx.f[rb]);
                ctx.cr[(insn >> 23) & 7u] = bits;
                ctx.fpscr = (ctx.fpscr & ~0x0000F000u) | (static_cast<uint32_t>(bits) << 12);
            } else if (xo10 == 14u || xo10 == 15u) { // fctiw / fctiwz
                const double src = ctx.f[rb];
                int32_t iv = 0;
                if (std::isnan(src) || src <= -2147483648.0) iv = (std::numeric_limits<int32_t>::min)();
                else if (src >= 2147483647.0) iv = (std::numeric_limits<int32_t>::max)();
                else if (xo10 == 15u) iv = static_cast<int32_t>(std::trunc(src));
                else {
                    switch (ctx.fpscr & 3u) {
                        case 1u: iv = static_cast<int32_t>(std::trunc(src)); break;
                        case 2u: iv = static_cast<int32_t>(std::ceil(src)); break;
                        case 3u: iv = static_cast<int32_t>(std::floor(src)); break;
                        default: iv = static_cast<int32_t>(std::rint(src)); break;
                    }
                }
                const uint64_t raw = 0xFFF8000000000000ull | static_cast<uint64_t>(static_cast<uint32_t>(iv));
                std::memcpy(&ctx.f[rd], &raw, sizeof(double));
                if (rc) ctx.update_cr1_from_fpscr();
            } else if (xo5 == 21u) { ctx.f[rd] = ctx.f[ra] + ctx.f[rb]; sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fadd
            else if (xo5 == 20u)   { ctx.f[rd] = ctx.f[ra] - ctx.f[rb]; sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fsub
            else if (xo5 == 22u)   { ctx.f[rd] = std::sqrt(ctx.f[rb]);  sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fsqrt
            else if (xo5 == 23u)   { ctx.f[rd] = (ctx.f[ra] >= 0.0) ? ctx.f[frc] : ctx.f[rb]; sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fsel
            else if (xo5 == 25u)   { ctx.f[rd] = ctx.f[ra] * ctx.f[frc]; sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fmul
            else if (xo5 == 26u) { // frsqrte
                const double src = ctx.f[rb];
                if (src == 0.0) {
                    ctx.fpscr |= 0x84000000u; // FX | ZX
                    recalc_fpscr_summary();
                    ctx.f[rd] = std::copysign(std::numeric_limits<double>::infinity(), src);
                } else if (src < 0.0) {
                    ctx.fpscr |= 0x80000200u; // FX | VXSQRT
                    recalc_fpscr_summary();
                    ctx.f[rd] = std::numeric_limits<double>::quiet_NaN();
                } else {
                    ctx.f[rd] = 1.0 / std::sqrt(src);
                }
                sync_ps0(rd);
                if (rc) ctx.update_cr1_from_fpscr();
            }
            else if (xo5 == 18u)   { ctx.f[rd] = ctx.f[ra] / ctx.f[rb]; sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fdiv
            else if (xo5 == 29u)   { ctx.f[rd] = std::fma(ctx.f[ra], ctx.f[frc], ctx.f[rb]);  sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fmadd
            else if (xo5 == 28u)   { ctx.f[rd] = std::fma(ctx.f[ra], ctx.f[frc], -ctx.f[rb]); sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fmsub
            else if (xo5 == 31u)   { ctx.f[rd] = -std::fma(ctx.f[ra], ctx.f[frc], ctx.f[rb]); sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fnmadd
            else if (xo5 == 30u)   { ctx.f[rd] = -std::fma(ctx.f[ra], ctx.f[frc], -ctx.f[rb]); sync_ps0(rd); if (rc) ctx.update_cr1_from_fpscr(); } // fnmsub
            else return false;
            break;
        }
        default:
            return false;
    }
    return true;
}

} // namespace

StepResult PpcInterpreter::run_loop(PPCContext& ctx, Memory& mem, uint32_t max_insns, uint32_t* step_insn, const std::stop_token& stop) const {
    if (max_insns == 0u) return {};
    const bool single_step = step_insn != nullptr;
    if (decode_cache_.empty()) decode_cache_.resize(kFastHookSlots);
    auto* const decode_cache = decode_cache_.data();

    StepStatus status = StepStatus::Ok;
    uint32_t executed = 0u;
    uint32_t last_pc = ctx.pc;
    uint32_t last_raw_be = 0u;
    uint32_t cur_pc = ctx.pc;
    uint32_t raw_be = 0u;
    DecodedInstruction uncached;
    for (; executed < max_insns; ++executed) {
        if (stop.stop_requested()) {
            status = StepStatus::Stopped;
            break;
        }
        uint32_t instruction_pc = cur_pc;
        const uint32_t hook_off = cur_pc - kFastHookBase;
        constexpr uint32_t hook_window_mask = (kFastHookEnd - kFastHookBase) - 4u;
        // The mask checks both the hook window and instruction alignment.
        const size_t slot = hook_off >> 2u;
        const DecodedInstruction* decoded;
        if ((hook_off & ~hook_window_mask) == 0u && !ctx.panic_halted && fast_hook_idx_[slot] == 0u) {
#ifdef VJ_HAS_LOCAL_AOT
            if (!single_step && aot_) {
                if (auto fn = aot_->lookup(cur_pc)) {
                    const auto remaining = max_insns - executed;
                    VjAotDispatchRuntime::Slice slice{remaining, fast_hook_idx_.data(), stop};
                    aot_->run_slice(fn, ctx, mem, slice);
                    if (slice.remaining != remaining) {
                        last_pc = slice.last_pc;
                        last_raw_be = swap_guest_bytes(slice.last_word);
                        cur_pc = ctx.pc;
                        executed += remaining - slice.remaining;
                        status = StepStatus::Ok;
                        if (!cur_pc) {
                            status = StepStatus::HaltedReturnToZero;
                            break;
                        }
                        --executed; // The loop increment accounts for the last instruction.
                        continue;
                    }
                    if (stop.stop_requested()) {
                        status = StepStatus::Stopped;
                        break;
                    }
                }
            }
#endif
            auto& entry = decode_cache[slot];
            // A fixed-size copy compiles to a word load and preserves byte-buffer aliasing.
            std::memcpy(&raw_be, mem.execution_ram() + (cur_pc - kGcRamBase), sizeof(raw_be));
            if (entry.raw_be != raw_be) decode_entry(entry, raw_be, cur_pc);
            decoded = &entry;
        } else {
            uint32_t insn = 0u;
            status = prepare_slow_step(ctx, mem, insn);
            if (status != StepStatus::Ok) {
                if (status == StepStatus::HaltedReturnToZero || status == StepStatus::InvalidPc) break;

                last_pc = cur_pc;
                last_raw_be = 0u;
                if (status == StepStatus::HookHandled) {
                    if (ctx.pc == 0u && !single_step) {
                        ++executed;
                        status = StepStatus::HaltedReturnToZero;
                        break;
                    }
                    cur_pc = ctx.pc;
                    continue;
                }
                if (status == StepStatus::ThreadYield || status == StepStatus::FrameYield) ++executed;
                break;
            }
            instruction_pc = ctx.pc;
            raw_be = swap_guest_bytes(insn);
            decode_entry(uncached, raw_be, instruction_pc);
            // Keep the uncached interpreter as the reference for extended operations.
            if (uncached.op >= FastOp::Subfic) uncached.op = FastOp::Generic;
            decoded = &uncached;
        }

        if (auto* profile = VjV15PcHotspotProfiler::active) profile->record_interpreted(instruction_pc);
        if (step_insn) {
            *step_insn = swap_guest_bytes(raw_be);
            instruction_pc = ctx.pc;
        }
        const uint32_t next_pc = instruction_pc + 4u;
        uint32_t target_pc = next_pc;

        const uint32_t rd = decoded->rd;
        const uint32_t ra = decoded->ra;
        const uint32_t rb = decoded->rb;
        const uint32_t operand = decoded->operand;
        // Rc/LK and AA are the two low PPC bits, still in guest byte order.
        const bool record = (raw_be & 0x01000000u) != 0u;
        const auto base = [&] { return ra == 0u ? 0u : ctx.r[ra]; };
        const auto addr = [&] { return base() + operand; };

        const auto write_pair = [&](float lo, float hi) {
            ctx.ps0[rd] = lo;
            ctx.ps1[rd] = hi;
            ctx.f[rd] = static_cast<double>(lo);
            if (record) ctx.update_cr1_from_fpscr();
        };
        switch (decoded->op) {
            case FastOp::Addi:
            case FastOp::Addis: ctx.r[rd] = base() + operand; break;
            case FastOp::Ori:
            case FastOp::Oris: ctx.r[ra] = ctx.r[rd] | operand; break;
            case FastOp::Andi:
                ctx.r[ra] = ctx.r[rd] & operand;
                ctx.update_cr0(ctx.r[ra]);
                break;
            case FastOp::Rlwinm:
                ctx.r[ra] = rotl32(ctx.r[rd], rb) & operand;
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            case FastOp::Lwz: ctx.r[rd] = read_mem1<&Memory::read_u32>(mem, addr()); break;
            case FastOp::Lwzu: {
                const uint32_t ea = ctx.r[ra] + operand;
                ctx.r[rd] = read_mem1<&Memory::read_u32>(mem, ea);
                if (ra != 0u && ra != rd) ctx.r[ra] = ea;
                break;
            }
            case FastOp::Lwzx: ctx.r[rd] = read_mem1<&Memory::read_u32>(mem, base() + ctx.r[rb]); break;
            case FastOp::Stw: write_mem1<&Memory::write_u32>(mem, addr(), ctx.r[rd]); break;
            case FastOp::Stwu: {
                const uint32_t ea = ctx.r[ra] + operand;
                write_mem1<&Memory::write_u32>(mem, ea, ctx.r[rd]);
                if (ra != 0u) ctx.r[ra] = ea;
                break;
            }
            case FastOp::Lbz: ctx.r[rd] = read_mem1<&Memory::read_u8>(mem, addr()); break;
            case FastOp::Stb: write_mem1<&Memory::write_u8>(mem, addr(), static_cast<uint8_t>(ctx.r[rd])); break;
            case FastOp::Lhz: ctx.r[rd] = read_mem1<&Memory::read_u16>(mem, addr()); break;
            case FastOp::Lha:
                ctx.r[rd] = static_cast<uint32_t>(static_cast<int16_t>(read_mem1<&Memory::read_u16>(mem, addr())));
                break;
            case FastOp::Sth: write_mem1<&Memory::write_u16>(mem, addr(), static_cast<uint16_t>(ctx.r[rd])); break;
            case FastOp::Lfs: {
                const float value = std::bit_cast<float>(read_mem1<&Memory::read_u32>(mem, addr()));
                write_single_result(ctx, rd, value, false);
                break;
            }
            case FastOp::Stfs:
                write_mem1<&Memory::write_u32>(mem, addr(), std::bit_cast<uint32_t>(static_cast<float>(ctx.f[rd])));
                break;
            case FastOp::Lfd:
                ctx.f[rd] = std::bit_cast<double>(read_mem1<&Memory::read_u64>(mem, addr()));
                ctx.ps0[rd] = static_cast<float>(ctx.f[rd]);
                break;
            case FastOp::Stfd:
                write_mem1<&Memory::write_u64>(mem, addr(), std::bit_cast<uint64_t>(ctx.f[rd]));
                break;
            case FastOp::Cmpwi:
                ctx.cmp_signed(rd >> 2u, static_cast<int32_t>(ctx.r[ra]), static_cast<int32_t>(operand));
                break;
            case FastOp::Cmplwi: ctx.cmp_unsigned(rd >> 2u, ctx.r[ra], operand); break;
            case FastOp::Cmpw:
                ctx.cmp_signed(rd >> 2u, static_cast<int32_t>(ctx.r[ra]), static_cast<int32_t>(ctx.r[rb]));
                break;
            case FastOp::Cmplw: ctx.cmp_unsigned(rd >> 2u, ctx.r[ra], ctx.r[rb]); break;
            case FastOp::BcTrue:
                if (ctx.get_cr_bit(ra)) target_pc = operand;
                break;
            case FastOp::BcFalse:
                if (!ctx.get_cr_bit(ra)) target_pc = operand;
                break;
            case FastOp::Bc:
                if (eval_bo_bi(ctx, rd, ra)) {
                    target_pc = operand;
                }
                if (record) ctx.lr = next_pc;
                break;
            case FastOp::Bl:
                ctx.lr = next_pc;
                [[fallthrough]];
            case FastOp::B:
                target_pc = operand;
                break;
            case FastOp::Bclr:
                if (eval_bo_bi(ctx, rd, ra)) {
                    target_pc = ctx.lr & 0xFFFFFFFCu;
                }
                if (record) ctx.lr = next_pc;
                break;
            case FastOp::Bcctr:
                if ((rd & 0x10u) != 0u || ctx.get_cr_bit(ra) == ((rd & 0x08u) != 0u)) {
                    target_pc = ctx.ctr & 0xFFFFFFFCu;
                }
                if (record) ctx.lr = next_pc;
                break;
            case FastOp::Mflr: ctx.r[rd] = ctx.lr; break;
            case FastOp::Mtlr: ctx.lr = ctx.r[rd]; break;
            case FastOp::Mfctr: ctx.r[rd] = ctx.ctr; break;
            case FastOp::Mtctr: ctx.ctr = ctx.r[rd]; break;
            case FastOp::Or:
                ctx.r[ra] = ctx.r[rd] | ctx.r[rb];
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            case FastOp::Add:
                ctx.r[rd] = ctx.r[ra] + ctx.r[rb];
                if (record) ctx.update_cr0(ctx.r[rd]);
                break;
            case FastOp::Subf:
                ctx.r[rd] = ctx.r[rb] - ctx.r[ra];
                if (record) ctx.update_cr0(ctx.r[rd]);
                break;
            case FastOp::Mullw:
                ctx.r[rd] = ctx.r[ra] * ctx.r[rb];
                if (record) ctx.update_cr0(ctx.r[rd]);
                break;
            case FastOp::Fadds:
                write_single_result(ctx, rd, static_cast<float>(ctx.f[ra] + ctx.f[rb]), record);
                break;
            case FastOp::Fsubs:
                write_single_result(ctx, rd, static_cast<float>(ctx.f[ra] - ctx.f[rb]), record);
                break;
            case FastOp::Fmuls:
                write_single_result(ctx, rd, static_cast<float>(ctx.f[ra] * ctx.f[operand]), record);
                break;
            case FastOp::Fmadds:
                write_single_result(ctx, rd, static_cast<float>(fused_multiply_add(ctx.f[ra], ctx.f[operand], ctx.f[rb])), record);
                break;
            case FastOp::Fmr:
                ctx.f[rd] = ctx.f[rb];
                ctx.ps0[rd] = static_cast<float>(ctx.f[rd]);
                if (record) ctx.update_cr1_from_fpscr();
                break;
            case FastOp::Rlwimi: {
                ctx.r[ra] = (ctx.r[ra] & ~operand) | (rotl32(ctx.r[rd], rb) & operand);
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::Subfic: {
                const uint32_t source = ctx.r[ra];
                ctx.r[rd] = operand - source;
                ctx.set_ca(operand >= source);
                break;
            }
            case FastOp::Addic:
            case FastOp::AddicRecord: {
                const uint64_t sum = static_cast<uint64_t>(ctx.r[ra]) + operand;
                ctx.r[rd] = static_cast<uint32_t>(sum);
                ctx.set_ca(sum > UINT32_MAX);
                if (decoded->op == FastOp::AddicRecord) ctx.update_cr0(ctx.r[rd]);
                break;
            }
            case FastOp::Lmw: {
                auto ea = addr();
                for (auto i = rd; i < 32u; ++i, ea += 4u) ctx.r[i] = read_mem1<&Memory::read_u32>(mem, ea);
                break;
            }
            case FastOp::Stmw: {
                auto ea = addr();
                for (auto i = rd; i < 32u; ++i, ea += 4u) write_mem1<&Memory::write_u32>(mem, ea, ctx.r[i]);
                break;
            }
            case FastOp::PsqL:
            case FastOp::PsqLu: {
                const auto ea = addr();
                if ((ctx.gqr[rb & 7u] & 0x00040000u) == 0u) {
                    ctx.ps0[rd] = std::bit_cast<float>(read_mem1<&Memory::read_u32>(mem, ea));
                    ctx.ps1[rd] = (rb & 8u) ? 1.0f : std::bit_cast<float>(read_mem1<&Memory::read_u32>(mem, ea + 4u));
                    ctx.f[rd] = static_cast<double>(ctx.ps0[rd]);
                } else {
                    ctx.psq_load(mem, rd, ea, (rb & 8u) != 0u, rb & 7u);
                }
                if (decoded->op == FastOp::PsqLu && ra) ctx.r[ra] = ea;
                break;
            }
            case FastOp::PsqSt:
            case FastOp::PsqStu: {
                const auto ea = addr();
                if ((ctx.gqr[rb & 7u] & 4u) == 0u) {
                    write_mem1<&Memory::write_u32>(mem, ea, std::bit_cast<uint32_t>(ctx.ps0[rd]));
                    if (!(rb & 8u)) write_mem1<&Memory::write_u32>(mem, ea + 4u, std::bit_cast<uint32_t>(ctx.ps1[rd]));
                } else {
                    ctx.psq_store(mem, rd, ea, (rb & 8u) != 0u, rb & 7u);
                }
                if (decoded->op == FastOp::PsqStu && ra) ctx.r[ra] = ea;
                break;
            }
            case FastOp::PsMr: {
                write_pair(ctx.ps0[rb],
                           ctx.ps1[rb]);
                break;
            }
            case FastOp::PsMul: {
                write_pair(ctx.ps0[ra] * ctx.ps0[operand],
                           ctx.ps1[ra] * ctx.ps1[operand]);
                break;
            }
            case FastOp::PsAdd: {
                write_pair(ctx.ps0[ra] + ctx.ps0[rb],
                           ctx.ps1[ra] + ctx.ps1[rb]);
                break;
            }
            case FastOp::PsMadd: {
                write_pair(static_cast<float>(fused_multiply_add(static_cast<double>(ctx.ps0[ra]), static_cast<double>(ctx.ps0[operand]), static_cast<double>(ctx.ps0[rb]))),
                           static_cast<float>(fused_multiply_add(static_cast<double>(ctx.ps1[ra]), static_cast<double>(ctx.ps1[operand]), static_cast<double>(ctx.ps1[rb]))));
                break;
            }
            case FastOp::PsMsub: {
                write_pair(static_cast<float>(fused_multiply_add(static_cast<double>(ctx.ps0[ra]), static_cast<double>(ctx.ps0[operand]), -static_cast<double>(ctx.ps0[rb]))),
                           static_cast<float>(fused_multiply_add(static_cast<double>(ctx.ps1[ra]), static_cast<double>(ctx.ps1[operand]), -static_cast<double>(ctx.ps1[rb]))));
                break;
            }
            case FastOp::PsMerge00: {
                write_pair(ctx.ps0[ra],
                           ctx.ps0[rb]);
                break;
            }
            case FastOp::PsMerge01: {
                write_pair(ctx.ps0[ra],
                           ctx.ps1[rb]);
                break;
            }
            case FastOp::PsMerge10: {
                write_pair(ctx.ps1[ra],
                           ctx.ps0[rb]);
                break;
            }
            case FastOp::PsMerge11: {
                write_pair(ctx.ps1[ra],
                           ctx.ps1[rb]);
                break;
            }
            case FastOp::Lbzx: {
                ctx.r[rd] = read_mem1<&Memory::read_u8>(mem, base() + ctx.r[rb]);
                break;
            }
            case FastOp::Lhzx: {
                ctx.r[rd] = read_mem1<&Memory::read_u16>(mem, base() + ctx.r[rb]);
                break;
            }
            case FastOp::Stbx: {
                write_mem1<&Memory::write_u8>(mem, base() + ctx.r[rb], static_cast<uint8_t>(ctx.r[rd]));
                break;
            }
            case FastOp::Sthx: {
                write_mem1<&Memory::write_u16>(mem, base() + ctx.r[rb], static_cast<uint16_t>(ctx.r[rd]));
                break;
            }
            case FastOp::Stwx: {
                write_mem1<&Memory::write_u32>(mem, base() + ctx.r[rb], static_cast<uint32_t>(ctx.r[rd]));
                break;
            }
            case FastOp::Lfsx: {
                write_single_result(ctx, rd, std::bit_cast<float>(read_mem1<&Memory::read_u32>(mem, base() + ctx.r[rb])), false);
                break;
            }
            case FastOp::Stfsx: {
                write_mem1<&Memory::write_u32>(mem, base() + ctx.r[rb], std::bit_cast<uint32_t>(static_cast<float>(ctx.f[rd])));
                break;
            }
            case FastOp::Extsh: {
                ctx.r[ra] = static_cast<uint32_t>(static_cast<int16_t>(ctx.r[rd]));
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::Extsb: {
                ctx.r[ra] = static_cast<uint32_t>(static_cast<int8_t>(ctx.r[rd]));
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::Cntlzw: {
                ctx.r[ra] = static_cast<uint32_t>(std::countl_zero(ctx.r[rd]));
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::And: {
                ctx.r[ra] = ctx.r[rd] & ctx.r[rb];
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::Xor: {
                ctx.r[ra] = ctx.r[rd] ^ ctx.r[rb];
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::Slw: {
                const uint32_t shift = ctx.r[rb] & 63u;
                ctx.r[ra] = shift < 32u ? ctx.r[rd] << shift : 0u;
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::Srw: {
                const uint32_t shift = ctx.r[rb] & 63u;
                ctx.r[ra] = shift < 32u ? ctx.r[rd] >> shift : 0u;
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::Srawi: {
                const auto source = static_cast<int32_t>(ctx.r[rd]);
                ctx.set_ca(source < 0 && (ctx.r[rd] & ((1u << rb) - 1u)) != 0u);
                ctx.r[ra] = static_cast<uint32_t>(source >> rb);
                if (record) ctx.update_cr0(ctx.r[ra]);
                break;
            }
            case FastOp::Mfcr: {
                ctx.r[rd] = ctx.pack_cr();
                break;
            }
            case FastOp::Mtcrf: {
                ctx.unpack_cr(static_cast<uint8_t>(operand), ctx.r[rd]);
                break;
            }
            case FastOp::Fdiv: {
                ctx.f[rd] = ctx.f[ra] / ctx.f[rb];
                ctx.ps0[rd] = static_cast<float>(ctx.f[rd]);
                if (record) ctx.update_cr1_from_fpscr();
                break;
            }
            case FastOp::Fmadd: {
                ctx.f[rd] = fused_multiply_add(ctx.f[ra], ctx.f[operand], ctx.f[rb]);
                ctx.ps0[rd] = static_cast<float>(ctx.f[rd]);
                if (record) ctx.update_cr1_from_fpscr();
                break;
            }
            case FastOp::Frsp: {
                ctx.f[rd] = static_cast<float>(ctx.f[rb]);
                ctx.ps0[rd] = static_cast<float>(ctx.f[rd]);
                if (record) ctx.update_cr1_from_fpscr();
                break;
            }
            case FastOp::Fneg: {
                ctx.f[rd] = -ctx.f[rb];
                ctx.ps0[rd] = static_cast<float>(ctx.f[rd]);
                if (record) ctx.update_cr1_from_fpscr();
                break;
            }
            case FastOp::Fabs: {
                ctx.f[rd] = std::fabs(ctx.f[rb]);
                ctx.ps0[rd] = static_cast<float>(ctx.f[rd]);
                if (record) ctx.update_cr1_from_fpscr();
                break;
            }
            case FastOp::Fdivs: {
                write_single_result(ctx, rd, static_cast<float>(ctx.f[ra] / ctx.f[rb]), record);
                break;
            }
            case FastOp::Fnmsubs: {
                write_single_result(ctx, rd, -static_cast<float>(fused_multiply_add(ctx.f[ra], ctx.f[operand], -ctx.f[rb])), record);
                break;
            }
            case FastOp::Fcmp: {
                const uint8_t bits = fp_compare_bits(ctx.f[ra], ctx.f[rb]);
                ctx.cr[rd >> 2] = bits;
                ctx.fpscr = (ctx.fpscr & ~0xF000u) | (static_cast<uint32_t>(bits) << 12);
                break;
            }
            case FastOp::Fctiwz: {
                const double v = ctx.f[rb];
                const auto i = std::isnan(v) ? INT32_MIN : static_cast<int32_t>(std::clamp(v, double(INT32_MIN), double(INT32_MAX)));
                ctx.f[rd] = std::bit_cast<double>(0xFFF8000000000000ull | static_cast<uint32_t>(i));
                if (record) ctx.update_cr1_from_fpscr();
                break;
            }
            case FastOp::Cror:
                ctx.set_cr_bit(rd, ctx.get_cr_bit(ra) || ctx.get_cr_bit(rb));
                break;
            case FastOp::Mulli:
                ctx.r[rd] = ctx.r[ra] * operand;
                break;
            case FastOp::Lhax:
                ctx.r[rd] = static_cast<uint32_t>(static_cast<int16_t>(read_mem1<&Memory::read_u16>(mem, base() + ctx.r[rb])));
                break;
            case FastOp::Lfsu: {
                const auto ea = ctx.r[ra] + operand;
                write_single_result(ctx, rd, std::bit_cast<float>(read_mem1<&Memory::read_u32>(mem, ea)), false);
                if (ra) ctx.r[ra] = ea;
                break;
            }
            case FastOp::PsMadds0:
            case FastOp::PsMadds1: {
                const double scale = decoded->op == FastOp::PsMadds0 ? ctx.ps0[operand] : ctx.ps1[operand];
                write_pair(static_cast<float>(fused_multiply_add(double(ctx.ps0[ra]), scale, double(ctx.ps0[rb]))),
                           static_cast<float>(fused_multiply_add(double(ctx.ps1[ra]), scale, double(ctx.ps1[rb]))));
                break;
            }
            case FastOp::Generic:
                if (!execute_generic(ctx, mem, swap_guest_bytes(raw_be), next_pc, target_pc)) goto unsupported_opcode;
                break;
        }

        ctx.pc = target_pc;
        ctx.insn_count += 1;
        ctx.tb_ticks += 4;
        status = StepStatus::Ok;
        last_pc = cur_pc;
        cur_pc = target_pc;
        last_raw_be = raw_be;
        if (target_pc == 0u && !single_step) {
            ++executed;
            status = StepStatus::HaltedReturnToZero;
            break;
        }
    }
    goto finish;

unsupported_opcode:
    status = StepStatus::UnsupportedOpcode;
    last_pc = cur_pc;
    last_raw_be = raw_be;

finish:
    StepResult res{};
    res.status = status;
    res.executed = executed;
    res.last_pc = last_pc;
    res.last_insn = swap_guest_bytes(last_raw_be);
    if (!single_step && (status == StepStatus::HaltedReturnToZero || status == StepStatus::InvalidPc)) {
        capture_stack_backtrace(ctx, mem, res);
        if (halt_log_cb_) halt_log_cb_(res, format_halt_backtrace(res));
    }
    return res;
}

void PpcInterpreter::capture_stack_backtrace(
    const PPCContext& ctx,
    const Memory& mem,
    StepResult& out
) noexcept {
    out.fault_pc        = ctx.pc;
    out.lr              = ctx.lr;
    out.ctr             = ctx.ctr;
    out.sp              = ctx.r[1];
    out.backtrace_depth = 0u;

    uint32_t cur_sp = ctx.r[1];
    for (size_t depth = 0u; depth < kMaxBacktraceDepth; ++depth) {
        if (cur_sp == 0u || (cur_sp & 3u) != 0u || !mem.is_valid_range(cur_sp, 8u)) {
            break;
        }
        const uint32_t next_sp = mem.read_u32(cur_sp);
        if (next_sp == 0u) {
            break;
        }
        uint32_t saved_lr = 0u;
        if ((next_sp & 3u) == 0u && mem.is_valid_range(next_sp + 4u, 4u)) {
            saved_lr = mem.read_u32(next_sp + 4u);
        }
        out.backtrace[depth] = BacktraceFrame{cur_sp, saved_lr};
        out.backtrace_depth = static_cast<uint32_t>(depth + 1u);

        if (next_sp <= cur_sp || (next_sp & 3u) != 0u || !mem.is_valid_range(next_sp, 8u)) {
            break;
        }
        cur_sp = next_sp;
    }
}

std::string PpcInterpreter::format_halt_backtrace(const StepResult& res) {
    char hdr[192];
    const char* tag = (res.status == StepStatus::HaltedReturnToZero) ? "HaltedReturnToZero"
                    : (res.status == StepStatus::InvalidPc)          ? "InvalidPc"
                                                                     : "Halt";
    std::snprintf(
        hdr, sizeof(hdr),
        "[PPC %s] fault_pc=0x%08X last_pc=0x%08X last_insn=0x%08X lr=0x%08X ctr=0x%08X sp=0x%08X frames=%u",
        tag, res.fault_pc, res.last_pc, res.last_insn, res.lr, res.ctr, res.sp, res.backtrace_depth
    );
    std::string out(hdr);
    for (uint32_t i = 0u; i < res.backtrace_depth && i < static_cast<uint32_t>(kMaxBacktraceDepth); ++i) {
        char fbuf[64];
        std::snprintf(
            fbuf, sizeof(fbuf),
            " #%u[sp=0x%08X lr=0x%08X]",
            i, res.backtrace[i].sp, res.backtrace[i].lr
        );
        out += fbuf;
    }
    return out;
}

StepStatus PpcInterpreter::step_one(PPCContext& ctx, Memory& mem, uint32_t& out_insn) const {
    out_insn = 0u;
    return run_loop(ctx, mem, 1u, &out_insn).status;
}

StepResult PpcInterpreter::run_budget(PPCContext& ctx, Memory& mem, uint32_t max_insns, const std::stop_token& stop) const {
    return run_loop(ctx, mem, max_insns, nullptr, stop);
}

} // namespace vj::runtime
