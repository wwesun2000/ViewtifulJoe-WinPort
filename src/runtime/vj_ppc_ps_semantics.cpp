#include "vj_ppc_ps_semantics.hpp"

#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace vj::runtime {

namespace {

uint16_t read_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

uint32_t read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

void write_be16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[1] = static_cast<uint8_t>(v & 0xFFu);
}

void write_be32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

} // namespace

VjPpcPsSemantics::VjPpcPsSemantics() noexcept {
    reset();
}

void VjPpcPsSemantics::reset() noexcept {
    gqr_.fill(0u);
    fpr_.fill(PsSemPair{});
    hid2_ = kPsSemHid2PseBit | kPsSemHid2LsqeBit | kPsSemHid2WpeBit;
    wpar_ = 0x0C008000u;
    wgp_pending_.clear();
    wgp_history_.clear();
    psq_loads_      = 0ull;
    psq_stores_     = 0ull;
    alu_ops_        = 0ull;
    wgp_bytes_in_   = 0ull;
    wgp_bursts_out_ = 0ull;
}

PsSemGqrType VjPpcPsSemantics::sanitize_gqr_type(uint32_t raw_type) noexcept {
    switch (raw_type & 0x07u) {
        case 4u: return PsSemGqrType::U8;
        case 5u: return PsSemGqrType::U16;
        case 6u: return PsSemGqrType::S8;
        case 7u: return PsSemGqrType::S16;
        default: return PsSemGqrType::Float;
    }
}

PsSemGqrConfig VjPpcPsSemantics::decode_gqr_word(uint32_t raw_word) noexcept {
    PsSemGqrConfig cfg{};
    cfg.load_scale  = decode_scale6((raw_word >> 24u) & 0x3Fu);
    cfg.load_type   = sanitize_gqr_type((raw_word >> 16u) & 0x07u);
    cfg.store_scale = decode_scale6((raw_word >> 8u) & 0x3Fu);
    cfg.store_type  = sanitize_gqr_type(raw_word & 0x07u);
    return cfg;
}

uint32_t VjPpcPsSemantics::elem_size_bytes(PsSemGqrType qtype) noexcept {
    switch (qtype) {
        case PsSemGqrType::U8:
        case PsSemGqrType::S8:  return 1u;
        case PsSemGqrType::U16:
        case PsSemGqrType::S16: return 2u;
        case PsSemGqrType::Float:
        default:                return 4u;
    }
}

float VjPpcPsSemantics::dequant_scale_factor(int8_t scale_exp) noexcept {
    return std::ldexp(1.0f, -static_cast<int>(scale_exp));
}

float VjPpcPsSemantics::quant_scale_factor(int8_t scale_exp) noexcept {
    return std::ldexp(1.0f, static_cast<int>(scale_exp));
}

bool VjPpcPsSemantics::set_gqr(uint32_t idx, uint32_t raw_word) noexcept {
    if (idx >= kPsSemGqrCount) {
        return false;
    }
    gqr_[idx] = raw_word;
    return true;
}

bool VjPpcPsSemantics::set_gqr_config(uint32_t idx, const PsSemGqrConfig& cfg) noexcept {
    return set_gqr(idx, encode_gqr_word(cfg));
}

uint32_t VjPpcPsSemantics::gqr_raw(uint32_t idx) const noexcept {
    return (idx < kPsSemGqrCount) ? gqr_[idx] : 0u;
}

PsSemGqrConfig VjPpcPsSemantics::gqr_config(uint32_t idx) const noexcept {
    return decode_gqr_word(gqr_raw(idx));
}

PsSemHid2Flags VjPpcPsSemantics::hid2_flags() const noexcept {
    PsSemHid2Flags f{};
    f.lsqe = (hid2_ & kPsSemHid2LsqeBit) != 0u;
    f.wpe  = (hid2_ & kPsSemHid2WpeBit) != 0u;
    f.pse  = (hid2_ & kPsSemHid2PseBit) != 0u;
    return f;
}

bool VjPpcPsSemantics::set_fpr(uint32_t reg, PsSemPair val) noexcept {
    if (reg >= kPsSemFprCount) {
        return false;
    }
    fpr_[reg] = val;
    return true;
}

PsSemPair VjPpcPsSemantics::fpr(uint32_t reg) const noexcept {
    return (reg < kPsSemFprCount) ? fpr_[reg] : PsSemPair{};
}

float VjPpcPsSemantics::read_quantized_elem(
    std::span<const uint8_t> mem,
    size_t offset,
    PsSemGqrType qtype,
    int8_t scale_exp
) noexcept {
    switch (qtype) {
        case PsSemGqrType::U8:
            return static_cast<float>(mem[offset]) * dequant_scale_factor(scale_exp);
        case PsSemGqrType::U16:
            return static_cast<float>(read_be16(&mem[offset])) * dequant_scale_factor(scale_exp);
        case PsSemGqrType::S8:
            return static_cast<float>(static_cast<int8_t>(mem[offset])) * dequant_scale_factor(scale_exp);
        case PsSemGqrType::S16:
            return static_cast<float>(static_cast<int16_t>(read_be16(&mem[offset]))) * dequant_scale_factor(scale_exp);
        case PsSemGqrType::Float:
        default: {
            // Preserve exact IEEE-754 bit pattern including NaN payloads and denormals.
            const uint32_t bits = read_be32(&mem[offset]);
            return std::bit_cast<float>(bits);
        }
    }
}

void VjPpcPsSemantics::write_quantized_elem(
    std::span<uint8_t> mem,
    size_t offset,
    float val,
    PsSemGqrType qtype,
    int8_t scale_exp
) noexcept {
    if (qtype == PsSemGqrType::Float) {
        // Preserve exact IEEE-754 bit pattern including NaN payloads and denormals.
        write_be32(&mem[offset], std::bit_cast<uint32_t>(val));
        return;
    }

    if (std::isnan(val)) {
        if (qtype == PsSemGqrType::U8) {
            mem[offset] = 0u;
        } else if (qtype == PsSemGqrType::U16) {
            write_be16(&mem[offset], 0u);
        } else if (qtype == PsSemGqrType::S8) {
            mem[offset] = 0x80u; // -128
        } else {
            write_be16(&mem[offset], 0x8000u); // -32768
        }
        return;
    }

    const double scaled = static_cast<double>(val) * static_cast<double>(quant_scale_factor(scale_exp));
    if (qtype == PsSemGqrType::U8) {
        const double vc = (scaled < 0.0) ? 0.0 : ((scaled > 255.0) ? 255.0 : scaled);
        mem[offset] = static_cast<uint8_t>(static_cast<int32_t>(vc));
    } else if (qtype == PsSemGqrType::U16) {
        const double vc = (scaled < 0.0) ? 0.0 : ((scaled > 65535.0) ? 65535.0 : scaled);
        write_be16(&mem[offset], static_cast<uint16_t>(static_cast<int32_t>(vc)));
    } else if (qtype == PsSemGqrType::S8) {
        const double vc = (scaled < -128.0) ? -128.0 : ((scaled > 127.0) ? 127.0 : scaled);
        mem[offset] = static_cast<uint8_t>(static_cast<int8_t>(static_cast<int32_t>(vc)));
    } else {
        const double vc = (scaled < -32768.0) ? -32768.0 : ((scaled > 32767.0) ? 32767.0 : scaled);
        write_be16(&mem[offset], static_cast<uint16_t>(static_cast<int16_t>(static_cast<int32_t>(vc))));
    }
}

bool VjPpcPsSemantics::psq_load(
    std::span<const uint8_t> mem,
    size_t offset,
    uint32_t frd,
    bool w_bit,
    uint32_t gqr_idx
) noexcept {
    const PsSemHid2Flags hf = hid2_flags();
    if (!hf.pse || !hf.lsqe || frd >= kPsSemFprCount || gqr_idx >= kPsSemGqrCount) {
        return false;
    }
    const PsSemGqrConfig cfg = decode_gqr_word(gqr_[gqr_idx]);
    const size_t elem_sz     = static_cast<size_t>(elem_size_bytes(cfg.load_type));
    const size_t total_sz    = w_bit ? elem_sz : (elem_sz * 2u);
    if (offset > mem.size() || (mem.size() - offset) < total_sz) {
        return false;
    }

    PsSemPair out{};
    out.ps0 = read_quantized_elem(mem, offset, cfg.load_type, cfg.load_scale);
    out.ps1 = w_bit ? 1.0f : read_quantized_elem(mem, offset + elem_sz, cfg.load_type, cfg.load_scale);
    fpr_[frd] = out;
    ++psq_loads_;
    return true;
}

bool VjPpcPsSemantics::psq_store(
    std::span<uint8_t> mem,
    size_t offset,
    uint32_t frs,
    bool w_bit,
    uint32_t gqr_idx
) noexcept {
    const PsSemHid2Flags hf = hid2_flags();
    if (!hf.pse || !hf.lsqe || frs >= kPsSemFprCount || gqr_idx >= kPsSemGqrCount) {
        return false;
    }
    const PsSemGqrConfig cfg = decode_gqr_word(gqr_[gqr_idx]);
    const size_t elem_sz     = static_cast<size_t>(elem_size_bytes(cfg.store_type));
    const size_t total_sz    = w_bit ? elem_sz : (elem_sz * 2u);
    if (offset > mem.size() || (mem.size() - offset) < total_sz) {
        return false;
    }

    const PsSemPair src = fpr_[frs];
    write_quantized_elem(mem, offset, src.ps0, cfg.store_type, cfg.store_scale);
    if (!w_bit) {
        write_quantized_elem(mem, offset + elem_sz, src.ps1, cfg.store_type, cfg.store_scale);
    }
    ++psq_stores_;
    return true;
}

PsSemPair VjPpcPsSemantics::ps_sum0(PsSemPair a, PsSemPair b, PsSemPair c) noexcept {
    ++alu_ops_;
    return PsSemPair{a.ps0 + b.ps1, c.ps1};
}

PsSemPair VjPpcPsSemantics::ps_sum1(PsSemPair a, PsSemPair b, PsSemPair c) noexcept {
    ++alu_ops_;
    return PsSemPair{c.ps0, a.ps0 + b.ps1};
}

PsSemPair VjPpcPsSemantics::ps_madds0(PsSemPair a, PsSemPair b, PsSemPair c) noexcept {
    ++alu_ops_;
    return PsSemPair{a.ps0 * c.ps0 + b.ps0, a.ps1 * c.ps0 + b.ps1};
}

PsSemPair VjPpcPsSemantics::ps_madds1(PsSemPair a, PsSemPair b, PsSemPair c) noexcept {
    ++alu_ops_;
    return PsSemPair{a.ps0 * c.ps1 + b.ps0, a.ps1 * c.ps1 + b.ps1};
}

PsSemPair VjPpcPsSemantics::ps_merge00(PsSemPair a, PsSemPair b) noexcept {
    ++alu_ops_;
    return PsSemPair{a.ps0, b.ps0};
}

PsSemPair VjPpcPsSemantics::ps_merge01(PsSemPair a, PsSemPair b) noexcept {
    ++alu_ops_;
    return PsSemPair{a.ps0, b.ps1};
}

PsSemPair VjPpcPsSemantics::ps_merge10(PsSemPair a, PsSemPair b) noexcept {
    ++alu_ops_;
    return PsSemPair{a.ps1, b.ps0};
}

PsSemPair VjPpcPsSemantics::ps_merge11(PsSemPair a, PsSemPair b) noexcept {
    ++alu_ops_;
    return PsSemPair{a.ps1, b.ps1};
}

float VjPpcPsSemantics::scalar_res(float v) noexcept {
    if (std::isnan(v)) return v;
    if (v == 0.0f) return std::copysign(std::numeric_limits<float>::infinity(), v);
    return 1.0f / v;
}

float VjPpcPsSemantics::scalar_rsqrte(float v) noexcept {
    if (std::isnan(v)) return v;
    if (v < 0.0f) return std::numeric_limits<float>::quiet_NaN();
    if (v == 0.0f) return std::copysign(std::numeric_limits<float>::infinity(), v);
    return 1.0f / std::sqrt(v);
}

PsSemPair VjPpcPsSemantics::ps_res(PsSemPair b) noexcept {
    ++alu_ops_;
    return PsSemPair{scalar_res(b.ps0), scalar_res(b.ps1)};
}

PsSemPair VjPpcPsSemantics::ps_rsqrte(PsSemPair b) noexcept {
    ++alu_ops_;
    return PsSemPair{scalar_rsqrte(b.ps0), scalar_rsqrte(b.ps1)};
}

void VjPpcPsSemantics::set_wgp_burst_callback(PsSemWgpBurstCallback cb) {
    wgp_cb_ = std::move(cb);
}

void VjPpcPsSemantics::emit_complete_wgp_bursts() {
    while (wgp_pending_.size() >= kPsSemWgpBurstBytes) {
        PsSemWgpBurstRecord rec{};
        rec.burst_index = wgp_bursts_out_;
        rec.wpar_addr   = wpar_;
        for (size_t i = 0u; i < kPsSemWgpBurstBytes; ++i) {
            rec.bytes[i] = wgp_pending_[i];
        }
        wgp_pending_.erase(wgp_pending_.begin(), wgp_pending_.begin() + static_cast<std::ptrdiff_t>(kPsSemWgpBurstBytes));
        ++wgp_bursts_out_;
        wgp_history_.push_back(rec);
        if (wgp_cb_) {
            wgp_cb_(rec);
        }
    }
}

bool VjPpcPsSemantics::wgp_write_u8(uint8_t val) {
    if (!hid2_flags().wpe) {
        return false;
    }
    wgp_pending_.push_back(val);
    ++wgp_bytes_in_;
    emit_complete_wgp_bursts();
    return true;
}

bool VjPpcPsSemantics::wgp_write_u16_be(uint16_t val) {
    if (!hid2_flags().wpe) {
        return false;
    }
    wgp_pending_.push_back(static_cast<uint8_t>((val >> 8u) & 0xFFu));
    wgp_pending_.push_back(static_cast<uint8_t>(val & 0xFFu));
    wgp_bytes_in_ += 2ull;
    emit_complete_wgp_bursts();
    return true;
}

bool VjPpcPsSemantics::wgp_write_u32_be(uint32_t val) {
    if (!hid2_flags().wpe) {
        return false;
    }
    wgp_pending_.push_back(static_cast<uint8_t>((val >> 24u) & 0xFFu));
    wgp_pending_.push_back(static_cast<uint8_t>((val >> 16u) & 0xFFu));
    wgp_pending_.push_back(static_cast<uint8_t>((val >> 8u) & 0xFFu));
    wgp_pending_.push_back(static_cast<uint8_t>(val & 0xFFu));
    wgp_bytes_in_ += 4ull;
    emit_complete_wgp_bursts();
    return true;
}

bool VjPpcPsSemantics::wgp_write_f32_be(float val) {
    return wgp_write_u32_be(std::bit_cast<uint32_t>(val));
}

bool VjPpcPsSemantics::wgp_write_psq_store(uint32_t frs, bool w_bit, uint32_t gqr_idx) {
    const PsSemHid2Flags hf = hid2_flags();
    if (!hf.wpe || !hf.pse || !hf.lsqe || frs >= kPsSemFprCount || gqr_idx >= kPsSemGqrCount) {
        return false;
    }
    const PsSemGqrConfig cfg = decode_gqr_word(gqr_[gqr_idx]);
    const size_t elem_sz     = static_cast<size_t>(elem_size_bytes(cfg.store_type));
    const size_t total_sz    = w_bit ? elem_sz : (elem_sz * 2u);
    std::array<uint8_t, 8u> scratch{};
    if (!psq_store(std::span<uint8_t>(scratch.data(), total_sz), 0u, frs, w_bit, gqr_idx)) {
        return false;
    }
    for (size_t i = 0u; i < total_sz; ++i) {
        wgp_pending_.push_back(scratch[i]);
    }
    wgp_bytes_in_ += static_cast<uint64_t>(total_sz);
    emit_complete_wgp_bursts();
    return true;
}

uint32_t VjPpcPsSemantics::wgp_flush_to_fifo_buffer(std::vector<uint8_t>& out_fifo_bytes) {
    const uint32_t count = static_cast<uint32_t>(wgp_history_.size());
    for (const auto& burst : wgp_history_) {
        out_fifo_bytes.insert(out_fifo_bytes.end(), burst.bytes.begin(), burst.bytes.end());
    }
    return count;
}

PsSemStats VjPpcPsSemantics::stats() const noexcept {
    PsSemStats st{};
    st.psq_loads         = psq_loads_;
    st.psq_stores        = psq_stores_;
    st.alu_ops           = alu_ops_;
    st.wgp_bytes_in      = wgp_bytes_in_;
    st.wgp_bursts_out    = wgp_bursts_out_;
    st.wgp_pending_bytes = wgp_pending_.size();
    return st;
}

} // namespace vj::runtime
