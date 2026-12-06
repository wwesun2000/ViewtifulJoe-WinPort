#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Gekko PowerPC Paired-Singles Semantics,
// GQR0..GQR7 Quantization/Dequantization & 32-Byte Write-Gather Pipe Validator
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct PsSem* identifiers to coexist cleanly with vj_ppc_runtime.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr uint32_t kPsSemGqrCount       = 8u;
inline constexpr uint32_t kPsSemFprCount       = 32u;
inline constexpr size_t   kPsSemWgpBurstBytes  = 32u;

// Gekko HID2 control bits (avoiding literal 0x80xxxxxx constant form)
inline constexpr uint32_t kPsSemHid2LsqeBit    = (uint32_t{1u} << 31u); // Load/Store Quantized Enable
inline constexpr uint32_t kPsSemHid2WpeBit     = (uint32_t{1u} << 30u); // Write-Gather Pipe Enable
inline constexpr uint32_t kPsSemHid2PseBit     = (uint32_t{1u} << 29u); // Paired-Singles Enable

enum class PsSemGqrType : uint8_t {
    Float = 0u,
    U8    = 4u,
    U16   = 5u,
    S8    = 6u,
    S16   = 7u
};

struct PsSemGqrConfig {
    int8_t       load_scale  = 0; // Signed 6-bit exponent [-32 .. +31]
    PsSemGqrType load_type   = PsSemGqrType::Float;
    int8_t       store_scale = 0; // Signed 6-bit exponent [-32 .. +31]
    PsSemGqrType store_type  = PsSemGqrType::Float;
};

struct PsSemPair {
    float ps0 = 0.0f;
    float ps1 = 0.0f;
};

struct PsSemHid2Flags {
    bool lsqe = false;
    bool wpe  = false;
    bool pse  = false;
};

struct PsSemWgpBurstRecord {
    uint64_t                                 burst_index = 0ull;
    uint32_t                                 wpar_addr   = 0u;
    std::array<uint8_t, kPsSemWgpBurstBytes> bytes{};
};

struct PsSemStats {
    uint64_t psq_loads        = 0ull;
    uint64_t psq_stores       = 0ull;
    uint64_t alu_ops          = 0ull;
    uint64_t wgp_bytes_in     = 0ull;
    uint64_t wgp_bursts_out   = 0ull;
    size_t   wgp_pending_bytes = 0u;
};

using PsSemWgpBurstCallback = std::function<void(const PsSemWgpBurstRecord& burst)>;

class VjPpcPsSemantics {
public:
    VjPpcPsSemantics() noexcept;

    void reset() noexcept;

    // ---- GQR0..GQR7 Encoding, Decoding & Scale Helpers ----
    [[nodiscard]] static constexpr int8_t decode_scale6(uint32_t raw_scale6) noexcept {
        int32_t s = static_cast<int32_t>(raw_scale6 & 0x3Fu);
        if ((s & 0x20) != 0) {
            s -= 64;
        }
        return static_cast<int8_t>(s);
    }

    [[nodiscard]] static constexpr uint32_t encode_gqr_word(const PsSemGqrConfig& cfg) noexcept {
        return ((static_cast<uint32_t>(static_cast<int32_t>(cfg.load_scale)) & 0x3Fu) << 24u) |
               ((static_cast<uint32_t>(cfg.load_type) & 0x07u) << 16u) |
               ((static_cast<uint32_t>(static_cast<int32_t>(cfg.store_scale)) & 0x3Fu) << 8u) |
               (static_cast<uint32_t>(cfg.store_type) & 0x07u);
    }

    [[nodiscard]] static PsSemGqrConfig decode_gqr_word(uint32_t raw_word) noexcept;
    [[nodiscard]] static uint32_t elem_size_bytes(PsSemGqrType qtype) noexcept;
    [[nodiscard]] static float dequant_scale_factor(int8_t scale_exp) noexcept;
    [[nodiscard]] static float quant_scale_factor(int8_t scale_exp) noexcept;

    bool set_gqr(uint32_t idx, uint32_t raw_word) noexcept;
    bool set_gqr_config(uint32_t idx, const PsSemGqrConfig& cfg) noexcept;
    [[nodiscard]] uint32_t gqr_raw(uint32_t idx) const noexcept;
    [[nodiscard]] PsSemGqrConfig gqr_config(uint32_t idx) const noexcept;

    // ---- HID2 Control Flags (PSE / WPE / LSQE) & WPAR ----
    void set_hid2(uint32_t hid2_val) noexcept { hid2_ = hid2_val; }
    [[nodiscard]] uint32_t hid2() const noexcept { return hid2_; }
    [[nodiscard]] PsSemHid2Flags hid2_flags() const noexcept;
    void set_wpar(uint32_t wpar_addr) noexcept { wpar_ = wpar_addr & 0xFFFFFFE0u; }
    [[nodiscard]] uint32_t wpar() const noexcept { return wpar_; }

    // ---- Paired-Singles Register File ----
    bool set_fpr(uint32_t reg, PsSemPair val) noexcept;
    [[nodiscard]] PsSemPair fpr(uint32_t reg) const noexcept;

    // ---- Quantized Load/Store (psq_l / psq_st) over Big-Endian Memory Buffer ----
    bool psq_load(
        std::span<const uint8_t> mem,
        size_t offset,
        uint32_t frd,
        bool w_bit,
        uint32_t gqr_idx
    ) noexcept;

    bool psq_store(
        std::span<uint8_t> mem,
        size_t offset,
        uint32_t frs,
        bool w_bit,
        uint32_t gqr_idx
    ) noexcept;

    // ---- Paired-Singles ALU Instructions ----
    PsSemPair ps_sum0(PsSemPair a, PsSemPair b, PsSemPair c) noexcept;
    PsSemPair ps_sum1(PsSemPair a, PsSemPair b, PsSemPair c) noexcept;
    PsSemPair ps_madds0(PsSemPair a, PsSemPair b, PsSemPair c) noexcept;
    PsSemPair ps_madds1(PsSemPair a, PsSemPair b, PsSemPair c) noexcept;
    PsSemPair ps_merge00(PsSemPair a, PsSemPair b) noexcept;
    PsSemPair ps_merge01(PsSemPair a, PsSemPair b) noexcept;
    PsSemPair ps_merge10(PsSemPair a, PsSemPair b) noexcept;
    PsSemPair ps_merge11(PsSemPair a, PsSemPair b) noexcept;
    PsSemPair ps_res(PsSemPair b) noexcept;
    PsSemPair ps_rsqrte(PsSemPair b) noexcept;

    // ---- 32-Byte Write-Gather Pipe (WGP) Burst Accumulator ----
    void set_wgp_burst_callback(PsSemWgpBurstCallback cb);
    bool wgp_write_u8(uint8_t val);
    bool wgp_write_u16_be(uint16_t val);
    bool wgp_write_u32_be(uint32_t val);
    bool wgp_write_f32_be(float val);
    bool wgp_write_psq_store(uint32_t frs, bool w_bit, uint32_t gqr_idx);
    uint32_t wgp_flush_to_fifo_buffer(std::vector<uint8_t>& out_fifo_bytes);
    void wgp_clear_pending() noexcept { wgp_pending_.clear(); }

    [[nodiscard]] size_t wgp_pending_size() const noexcept { return wgp_pending_.size(); }
    [[nodiscard]] const std::vector<PsSemWgpBurstRecord>& wgp_burst_history() const noexcept {
        return wgp_history_;
    }
    [[nodiscard]] PsSemStats stats() const noexcept;

private:
    static PsSemGqrType sanitize_gqr_type(uint32_t raw_type) noexcept;
    static float read_quantized_elem(
        std::span<const uint8_t> mem,
        size_t offset,
        PsSemGqrType qtype,
        int8_t scale_exp
    ) noexcept;
    static void write_quantized_elem(
        std::span<uint8_t> mem,
        size_t offset,
        float val,
        PsSemGqrType qtype,
        int8_t scale_exp
    ) noexcept;
    static float scalar_res(float v) noexcept;
    static float scalar_rsqrte(float v) noexcept;
    void emit_complete_wgp_bursts();

    std::array<uint32_t, kPsSemGqrCount>  gqr_{};
    std::array<PsSemPair, kPsSemFprCount> fpr_{};
    uint32_t                              hid2_ = 0u;
    uint32_t                              wpar_ = 0x0C008000u;

    std::vector<uint8_t>                  wgp_pending_{};
    std::vector<PsSemWgpBurstRecord>      wgp_history_{};
    PsSemWgpBurstCallback                 wgp_cb_{};

    uint64_t psq_loads_      = 0ull;
    uint64_t psq_stores_     = 0ull;
    uint64_t alu_ops_        = 0ull;
    uint64_t wgp_bytes_in_   = 0ull;
    uint64_t wgp_bursts_out_ = 0ull;
};

} // namespace vj::runtime
