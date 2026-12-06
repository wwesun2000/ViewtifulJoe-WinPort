#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Flipper GX Display List & VAT0..7
// Attribute Format Unpacker (standalone C++20, zero heap churn hot path)
// Uses distinct GxDl* identifiers to coexist cleanly with vj_gx_types.hpp
// and vj_dolphin_gx_state.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "gfx/vj_gx_types.hpp"
#include "runtime/vj_dolphin_gx_state.hpp"

namespace vj::runtime {

inline constexpr size_t kGxDlVatCount = 8u;
inline constexpr uint32_t kGxDlDefaultMaxCallDepth = 8u;

enum class GxDlAttrMode : uint8_t {
    None = 0u,
    Direct = 1u,
    Index8 = 2u,
    Index16 = 3u
};

enum class GxDlCompType : uint8_t {
    U8 = 0u,
    S8 = 1u,
    U16 = 2u,
    S16 = 3u,
    F32 = 4u
};

struct GxDlAttrFormat {
    uint8_t comp_count = 3u; // e.g., 2 (XY/ST) or 3 (XYZ) or 4 (RGBA)
    GxDlCompType comp_type = GxDlCompType::F32;
    uint8_t frac_bits = 0u;  // fixed-point right shift 2^(-frac_bits)
};

struct GxDlVatEntry {
    GxDlAttrFormat pos{3u, GxDlCompType::F32, 0u};
    GxDlAttrFormat nrm{3u, GxDlCompType::F32, 0u};
    GxDlAttrFormat clr0{4u, GxDlCompType::U8, 0u};
    GxDlAttrFormat tex0{2u, GxDlCompType::F32, 0u};
};

struct GxDlVcdState {
    GxDlAttrMode pos = GxDlAttrMode::Direct;
    GxDlAttrMode nrm = GxDlAttrMode::None;
    GxDlAttrMode clr0 = GxDlAttrMode::None;
    GxDlAttrMode tex0 = GxDlAttrMode::None;
};

struct GxDlArrayBinding {
    uint32_t base_addr = 0u;
    uint32_t stride = 0u;
};

struct GxDlVertex {
    float px = 0.0f;
    float py = 0.0f;
    float pz = 0.0f;
    float nx = 0.0f;
    float ny = 0.0f;
    float nz = 0.0f;
    uint32_t rgba = 0xFFFFFFFFu;
    float u0 = 0.0f;
    float v0 = 0.0f;
};

struct GxDlPrimBatch {
    uint8_t primitive_opcode = 0u; // e.g. 0x90 triangles, 0x98 strip, 0x80 quads
    uint8_t vat_index = 0u;
    size_t first_vertex = 0u;
    size_t vertex_count = 0u;
};

enum class GxDlDecodeStatus : uint8_t {
    Ok = 0u,
    TruncatedCommand,
    MaxDepthExceeded,
    MemoryReadFailed,
    UnknownCommand
};

struct GxDlDecodeResult {
    GxDlDecodeStatus status = GxDlDecodeStatus::Ok;
    size_t bytes_consumed = 0u;
    uint32_t display_lists_invoked = 0u;
    uint32_t max_depth_reached = 0u;
    uint32_t nop_count = 0u;
    uint32_t reg_writes_skipped = 0u;
};

using GxDlReadMemFn = std::function<bool(uint32_t addr, uint8_t* dst, size_t len)>;

class VjGxDisplayListDecoder {
public:
    explicit VjGxDisplayListDecoder(uint32_t max_call_depth = kGxDlDefaultMaxCallDepth);

    void reset_state() noexcept;
    void reserve_buffers(size_t vertex_capacity, size_t batch_capacity);

    void set_vcd(const GxDlVcdState& vcd) noexcept { vcd_ = vcd; }
    [[nodiscard]] const GxDlVcdState& vcd() const noexcept { return vcd_; }

    bool set_vat(uint8_t vat_idx, const GxDlVatEntry& entry) noexcept;
    [[nodiscard]] const GxDlVatEntry& vat(uint8_t vat_idx) const noexcept;

    void set_pos_array(GxDlArrayBinding b) noexcept { pos_arr_ = b; }
    void set_nrm_array(GxDlArrayBinding b) noexcept { nrm_arr_ = b; }
    void set_clr0_array(GxDlArrayBinding b) noexcept { clr0_arr_ = b; }
    void set_tex0_array(GxDlArrayBinding b) noexcept { tex0_arr_ = b; }

    [[nodiscard]] static size_t comp_byte_size(GxDlCompType t) noexcept;
    [[nodiscard]] static size_t attr_byte_size(GxDlAttrMode mode, const GxDlAttrFormat& fmt) noexcept;

    // Decodes a Flipper GX command stream into reusable internal vertex & batch buffers.
    [[nodiscard]] GxDlDecodeResult decode(
        std::span<const uint8_t> fifo_bytes,
        const GxDlReadMemFn& read_mem
    );

    [[nodiscard]] const std::vector<GxDlVertex>& vertices() const noexcept { return vertices_; }
    [[nodiscard]] const std::vector<GxDlPrimBatch>& batches() const noexcept { return batches_; }

private:
    GxDlDecodeStatus decode_stream(
        std::span<const uint8_t> bytes,
        const GxDlReadMemFn& read_mem,
        uint32_t depth,
        GxDlDecodeResult& out,
        size_t& local_consumed
    );

    bool unpack_attr_floats(
        std::span<const uint8_t> stream,
        size_t& cursor,
        GxDlAttrMode mode,
        const GxDlAttrFormat& fmt,
        const GxDlArrayBinding& arr,
        const GxDlReadMemFn& read_mem,
        float* dst_floats,
        uint8_t max_comps
    ) const noexcept;

    bool unpack_color_rgba(
        std::span<const uint8_t> stream,
        size_t& cursor,
        GxDlAttrMode mode,
        const GxDlAttrFormat& fmt,
        const GxDlArrayBinding& arr,
        const GxDlReadMemFn& read_mem,
        uint32_t& out_rgba
    ) const noexcept;

    uint32_t max_call_depth_ = kGxDlDefaultMaxCallDepth;
    GxDlVcdState vcd_{};
    std::array<GxDlVatEntry, kGxDlVatCount> vats_{};
    GxDlArrayBinding pos_arr_{};
    GxDlArrayBinding nrm_arr_{};
    GxDlArrayBinding clr0_arr_{};
    GxDlArrayBinding tex0_arr_{};

    std::vector<GxDlVertex> vertices_;
    std::vector<GxDlPrimBatch> batches_;
    std::vector<std::vector<uint8_t>> dl_scratch_stack_;
};

} // namespace vj::runtime
