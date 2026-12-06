#include "runtime/vj_gx_display_list_decoder.hpp"

#include <bit>
#include <cmath>
#include <cstring>

namespace vj::runtime {

namespace {

[[nodiscard]] uint16_t read_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

[[nodiscard]] uint32_t read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}

[[nodiscard]] float decode_scalar(const uint8_t* p, GxDlCompType t, uint8_t frac_bits) noexcept {
    const float scale = (frac_bits == 0u) ? 1.0f : std::ldexp(1.0f, -static_cast<int>(frac_bits));
    switch (t) {
        case GxDlCompType::U8:
            return static_cast<float>(p[0]) * scale;
        case GxDlCompType::S8:
            return static_cast<float>(static_cast<int8_t>(p[0])) * scale;
        case GxDlCompType::U16:
            return static_cast<float>(read_be16(p)) * scale;
        case GxDlCompType::S16:
            return static_cast<float>(static_cast<int16_t>(read_be16(p))) * scale;
        case GxDlCompType::F32:
            return std::bit_cast<float>(read_be32(p));
    }
    return 0.0f;
}

} // namespace

VjGxDisplayListDecoder::VjGxDisplayListDecoder(uint32_t max_call_depth)
    : max_call_depth_(max_call_depth > 0u ? max_call_depth : 1u) {
    dl_scratch_stack_.resize(max_call_depth_);
}

void VjGxDisplayListDecoder::reset_state() noexcept {
    vcd_ = GxDlVcdState{};
    vats_.fill(GxDlVatEntry{});
    pos_arr_ = GxDlArrayBinding{};
    nrm_arr_ = GxDlArrayBinding{};
    clr0_arr_ = GxDlArrayBinding{};
    tex0_arr_ = GxDlArrayBinding{};
    vertices_.clear();
    batches_.clear();
}

void VjGxDisplayListDecoder::reserve_buffers(size_t vertex_capacity, size_t batch_capacity) {
    vertices_.reserve(vertex_capacity);
    batches_.reserve(batch_capacity);
}

bool VjGxDisplayListDecoder::set_vat(uint8_t vat_idx, const GxDlVatEntry& entry) noexcept {
    if (vat_idx >= kGxDlVatCount) {
        return false;
    }
    vats_[vat_idx] = entry;
    return true;
}

const GxDlVatEntry& VjGxDisplayListDecoder::vat(uint8_t vat_idx) const noexcept {
    return vats_[vat_idx & 7u];
}

size_t VjGxDisplayListDecoder::comp_byte_size(GxDlCompType t) noexcept {
    switch (t) {
        case GxDlCompType::U8:
        case GxDlCompType::S8:
            return 1u;
        case GxDlCompType::U16:
        case GxDlCompType::S16:
            return 2u;
        case GxDlCompType::F32:
            return 4u;
    }
    return 4u;
}

size_t VjGxDisplayListDecoder::attr_byte_size(GxDlAttrMode mode, const GxDlAttrFormat& fmt) noexcept {
    switch (mode) {
        case GxDlAttrMode::None:    return 0u;
        case GxDlAttrMode::Index8:  return 1u;
        case GxDlAttrMode::Index16: return 2u;
        case GxDlAttrMode::Direct:  return static_cast<size_t>(fmt.comp_count) * comp_byte_size(fmt.comp_type);
    }
    return 0u;
}

bool VjGxDisplayListDecoder::unpack_attr_floats(
    std::span<const uint8_t> stream,
    size_t& cursor,
    GxDlAttrMode mode,
    const GxDlAttrFormat& fmt,
    const GxDlArrayBinding& arr,
    const GxDlReadMemFn& read_mem,
    float* dst_floats,
    uint8_t max_comps
) const noexcept {
    if (mode == GxDlAttrMode::None) {
        return true;
    }
    const size_t elem_size = comp_byte_size(fmt.comp_type);
    const size_t direct_bytes = static_cast<size_t>(fmt.comp_count) * elem_size;
    std::array<uint8_t, 16u> tmp{};
    const uint8_t* src_ptr = nullptr;

    if (mode == GxDlAttrMode::Direct) {
        if (cursor + direct_bytes > stream.size()) {
            return false;
        }
        src_ptr = stream.data() + cursor;
        cursor += direct_bytes;
    } else {
        uint32_t idx = 0u;
        if (mode == GxDlAttrMode::Index8) {
            if (cursor + 1u > stream.size()) return false;
            idx = stream[cursor++];
        } else {
            if (cursor + 2u > stream.size()) return false;
            idx = read_be16(stream.data() + cursor);
            cursor += 2u;
        }
        if (!read_mem || direct_bytes > tmp.size()) {
            return false;
        }
        const uint32_t stride = (arr.stride > 0u) ? arr.stride : static_cast<uint32_t>(direct_bytes);
        const uint32_t addr = arr.base_addr + idx * stride;
        if (!read_mem(addr, tmp.data(), direct_bytes)) {
            return false;
        }
        src_ptr = tmp.data();
    }

    const uint8_t count = (fmt.comp_count < max_comps) ? fmt.comp_count : max_comps;
    for (uint8_t c = 0u; c < count; ++c) {
        dst_floats[c] = decode_scalar(src_ptr + static_cast<size_t>(c) * elem_size, fmt.comp_type, fmt.frac_bits);
    }
    return true;
}

bool VjGxDisplayListDecoder::unpack_color_rgba(
    std::span<const uint8_t> stream,
    size_t& cursor,
    GxDlAttrMode mode,
    const GxDlAttrFormat& fmt,
    const GxDlArrayBinding& arr,
    const GxDlReadMemFn& read_mem,
    uint32_t& out_rgba
) const noexcept {
    if (mode == GxDlAttrMode::None) {
        out_rgba = 0xFFFFFFFFu;
        return true;
    }
    const size_t direct_bytes = static_cast<size_t>(fmt.comp_count) * comp_byte_size(fmt.comp_type);
    std::array<uint8_t, 16u> tmp{};
    const uint8_t* src_ptr = nullptr;

    if (mode == GxDlAttrMode::Direct) {
        if (cursor + direct_bytes > stream.size()) return false;
        src_ptr = stream.data() + cursor;
        cursor += direct_bytes;
    } else {
        uint32_t idx = 0u;
        if (mode == GxDlAttrMode::Index8) {
            if (cursor + 1u > stream.size()) return false;
            idx = stream[cursor++];
        } else {
            if (cursor + 2u > stream.size()) return false;
            idx = read_be16(stream.data() + cursor);
            cursor += 2u;
        }
        if (!read_mem || direct_bytes > tmp.size()) return false;
        const uint32_t stride = (arr.stride > 0u) ? arr.stride : static_cast<uint32_t>(direct_bytes);
        if (!read_mem(arr.base_addr + idx * stride, tmp.data(), direct_bytes)) {
            return false;
        }
        src_ptr = tmp.data();
    }

    if (direct_bytes >= 4u) {
        out_rgba = read_be32(src_ptr);
    } else if (direct_bytes == 3u) {
        out_rgba = (static_cast<uint32_t>(src_ptr[0]) << 24u) |
                   (static_cast<uint32_t>(src_ptr[1]) << 16u) |
                   (static_cast<uint32_t>(src_ptr[2]) << 8u) | 0xFFu;
    } else {
        out_rgba = 0xFFFFFFFFu;
    }
    return true;
}

GxDlDecodeStatus VjGxDisplayListDecoder::decode_stream(
    std::span<const uint8_t> bytes,
    const GxDlReadMemFn& read_mem,
    uint32_t depth,
    GxDlDecodeResult& out,
    size_t& local_consumed
) {
    size_t pos = 0u;
    while (pos < bytes.size()) {
        const size_t cmd_start = pos;
        const uint8_t cmd = bytes[pos];

        if (cmd == 0x00u) {
            // GX_CMD_NOP
            pos += 1u;
            out.nop_count += 1u;
            local_consumed = pos;
            continue;
        }

        if (cmd == 0x08u) {
            // Load CP reg: 1 + 1 + 4 = 6 bytes
            if (pos + 6u > bytes.size()) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::TruncatedCommand;
            }
            pos += 6u;
            out.reg_writes_skipped += 1u;
            local_consumed = pos;
            continue;
        }

        if (cmd == 0x10u) {
            // Load XF reg: 1 + 2 (count-1) + 2 (addr) + 4*count
            if (pos + 5u > bytes.size()) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::TruncatedCommand;
            }
            const uint32_t count = static_cast<uint32_t>(read_be16(bytes.data() + pos + 1u)) + 1u;
            const size_t total = 5u + static_cast<size_t>(count) * 4u;
            if (pos + total > bytes.size()) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::TruncatedCommand;
            }
            pos += total;
            out.reg_writes_skipped += 1u;
            local_consumed = pos;
            continue;
        }

        if (cmd == 0x61u) {
            // Load BP reg: 1 + 4 = 5 bytes
            if (pos + 5u > bytes.size()) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::TruncatedCommand;
            }
            pos += 5u;
            out.reg_writes_skipped += 1u;
            local_consumed = pos;
            continue;
        }

        if (cmd == 0x40u) {
            // GXCallDisplayList: 1 + 4 (addr) + 4 (size) = 9 bytes
            if (pos + 9u > bytes.size()) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::TruncatedCommand;
            }
            if (depth >= max_call_depth_) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::MaxDepthExceeded;
            }
            const uint32_t dl_addr = read_be32(bytes.data() + pos + 1u);
            const uint32_t dl_size = read_be32(bytes.data() + pos + 5u);
            if (!read_mem) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::MemoryReadFailed;
            }
            auto& scratch = dl_scratch_stack_[depth];
            scratch.resize(dl_size);
            if (dl_size > 0u && !read_mem(dl_addr, scratch.data(), dl_size)) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::MemoryReadFailed;
            }
            out.display_lists_invoked += 1u;
            const uint32_t next_depth = depth + 1u;
            if (next_depth > out.max_depth_reached) {
                out.max_depth_reached = next_depth;
            }
            size_t nested_consumed = 0u;
            const GxDlDecodeStatus st = decode_stream(
                std::span<const uint8_t>(scratch.data(), scratch.size()),
                read_mem,
                next_depth,
                out,
                nested_consumed
            );
            if (st != GxDlDecodeStatus::Ok) {
                local_consumed = cmd_start;
                return st;
            }
            pos += 9u;
            local_consumed = pos;
            continue;
        }

        if ((cmd & 0x80u) != 0u) {
            // Primitive draw command: 1 (opcode|vat) + 2 (vertex count) + N vertices
            if (pos + 3u > bytes.size()) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::TruncatedCommand;
            }
            const uint8_t prim_op = static_cast<uint8_t>(cmd & 0xF8u);
            const uint8_t vat_idx = static_cast<uint8_t>(cmd & 0x07u);
            const uint16_t vcount = read_be16(bytes.data() + pos + 1u);
            const auto& vat_entry = vats_[vat_idx];

            const size_t stride_in_fifo =
                attr_byte_size(vcd_.pos, vat_entry.pos) +
                attr_byte_size(vcd_.nrm, vat_entry.nrm) +
                attr_byte_size(vcd_.clr0, vat_entry.clr0) +
                attr_byte_size(vcd_.tex0, vat_entry.tex0);

            const size_t total_cmd_bytes = 3u + static_cast<size_t>(vcount) * stride_in_fifo;
            if (pos + total_cmd_bytes > bytes.size()) {
                local_consumed = cmd_start;
                return GxDlDecodeStatus::TruncatedCommand;
            }

            size_t cursor = pos + 3u;
            const size_t first_vtx = vertices_.size();
            for (uint16_t i = 0u; i < vcount; ++i) {
                GxDlVertex v{};
                float p3[3] = {0.0f, 0.0f, 0.0f};
                float n3[3] = {0.0f, 0.0f, 0.0f};
                float uv[2] = {0.0f, 0.0f};

                if (!unpack_attr_floats(bytes, cursor, vcd_.pos, vat_entry.pos, pos_arr_, read_mem, p3, 3u) ||
                    !unpack_attr_floats(bytes, cursor, vcd_.nrm, vat_entry.nrm, nrm_arr_, read_mem, n3, 3u) ||
                    !unpack_color_rgba(bytes, cursor, vcd_.clr0, vat_entry.clr0, clr0_arr_, read_mem, v.rgba) ||
                    !unpack_attr_floats(bytes, cursor, vcd_.tex0, vat_entry.tex0, tex0_arr_, read_mem, uv, 2u)) {
                    vertices_.resize(first_vtx);
                    local_consumed = cmd_start;
                    return GxDlDecodeStatus::MemoryReadFailed;
                }
                v.px = p3[0];
                v.py = p3[1];
                v.pz = p3[2];
                v.nx = n3[0];
                v.ny = n3[1];
                v.nz = n3[2];
                v.u0 = uv[0];
                v.v0 = uv[1];
                vertices_.push_back(v);
            }

            batches_.push_back(GxDlPrimBatch{prim_op, vat_idx, first_vtx, vcount});
            pos = cursor;
            local_consumed = pos;
            continue;
        }

        local_consumed = cmd_start;
        return GxDlDecodeStatus::UnknownCommand;
    }

    local_consumed = pos;
    return GxDlDecodeStatus::Ok;
}

GxDlDecodeResult VjGxDisplayListDecoder::decode(
    std::span<const uint8_t> fifo_bytes,
    const GxDlReadMemFn& read_mem
) {
    vertices_.clear();
    batches_.clear();
    GxDlDecodeResult out{};
    size_t consumed = 0u;
    out.status = decode_stream(fifo_bytes, read_mem, 0u, out, consumed);
    out.bytes_consumed = consumed;
    return out;
}

} // namespace vj::runtime
