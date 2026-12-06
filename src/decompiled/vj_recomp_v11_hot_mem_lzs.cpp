#include "vj_recomp_v11_hot_mem_lzs.hpp"

#include <array>
#include <cctype>
#include <cstring>

namespace vj {
namespace {

[[nodiscard]] bool va_range_to_offset(uint32_t va, uint32_t len, size_t mem1_size, size_t& out_off) noexcept {
    const uint32_t phys = va & 0x1FFFFFFFu;
    const size_t off = static_cast<size_t>(phys);
    if (off > mem1_size) {
        return false;
    }
    if (static_cast<size_t>(len) > (mem1_size - off)) {
        return false;
    }
    out_off = off;
    return true;
}

[[nodiscard]] bool parse_hex_u32(std::string_view s, uint32_t& out_val) noexcept {
    if (s.size() >= 2u && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s.remove_prefix(2u);
    }
    if (s.empty() || s.size() > 8u) {
        return false;
    }
    uint32_t acc = 0u;
    for (const char ch : s) {
        uint32_t digit = 0u;
        if (ch >= '0' && ch <= '9') {
            digit = static_cast<uint32_t>(ch - '0');
        } else if (ch >= 'a' && ch <= 'f') {
            digit = static_cast<uint32_t>(ch - 'a' + 10);
        } else if (ch >= 'A' && ch <= 'F') {
            digit = static_cast<uint32_t>(ch - 'A' + 10);
        } else {
            return false;
        }
        acc = (acc << 4u) | digit;
    }
    out_val = acc;
    return true;
}

[[nodiscard]] VjV11HotMemOp classify_symbol_name(std::string_view name) noexcept {
    if (name == "memcpy") {
        return VjV11HotMemOp::Memcpy;
    }
    if (name == "memmove") {
        return VjV11HotMemOp::Memmove;
    }
    if (name == "memset") {
        return VjV11HotMemOp::Memset;
    }
    if (name == "DCZeroRange") {
        return VjV11HotMemOp::DcZeroRange;
    }
    if (name == "vj_word_copy" || name == "WordCopy") {
        return VjV11HotMemOp::WordAlignedCopy;
    }
    if (name == "lzs_decompress" || name == "LZS_Decompress") {
        return VjV11HotMemOp::LzsDecompress;
    }
    if (name == "rle_unpack" || name == "RLE_Unpack") {
        return VjV11HotMemOp::RleUnpack;
    }
    return VjV11HotMemOp::None;
}

[[nodiscard]] bool extract_json_string_field(std::string_view obj, std::string_view key, std::string_view& out_val) noexcept {
    const std::string needle = "\"" + std::string(key) + "\"";
    const size_t kpos = obj.find(needle);
    if (kpos == std::string_view::npos) {
        return false;
    }
    const size_t colon = obj.find(':', kpos + needle.size());
    if (colon == std::string_view::npos) {
        return false;
    }
    const size_t q1 = obj.find('"', colon + 1u);
    if (q1 == std::string_view::npos) {
        return false;
    }
    const size_t q2 = obj.find('"', q1 + 1u);
    if (q2 == std::string_view::npos) {
        return false;
    }
    out_val = obj.substr(q1 + 1u, q2 - q1 - 1u);
    return true;
}

} // namespace

bool VjV11HotMemEntryTable::register_entry(uint32_t entry_va, VjV11HotMemOp op) {
    if (op == VjV11HotMemOp::None) {
        return false;
    }
    if ((entry_va & 3u) != 0u) {
        return false;
    }
    if (entry_va < kMem1Base || entry_va >= (kMem1Base + kMem1Size)) {
        return false;
    }
    entries_[entry_va] = op;
    return true;
}

size_t VjV11HotMemEntryTable::load_from_symbol_json(std::string_view json_text) {
    size_t registered = 0u;
    size_t pos = 0u;
    while (pos < json_text.size()) {
        const size_t lb = json_text.find('{', pos);
        if (lb == std::string_view::npos) {
            break;
        }
        const size_t rb = json_text.find('}', lb + 1u);
        if (rb == std::string_view::npos) {
            break;
        }
        const std::string_view obj = json_text.substr(lb, rb - lb + 1u);
        std::string_view addr_str{};
        std::string_view name_str{};
        if (extract_json_string_field(obj, "address", addr_str) && extract_json_string_field(obj, "name", name_str)) {
            uint32_t va = 0u;
            const VjV11HotMemOp op = classify_symbol_name(name_str);
            if (op != VjV11HotMemOp::None && parse_hex_u32(addr_str, va)) {
                if (register_entry(va, op)) {
                    ++registered;
                }
            }
        }
        pos = rb + 1u;
    }
    return registered;
}

VjV11HotMemOp VjV11HotMemEntryTable::lookup(uint32_t pc_va) const noexcept {
    const auto it = entries_.find(pc_va);
    return (it != entries_.end()) ? it->second : VjV11HotMemOp::None;
}

bool vj_v11_hot_memcpy(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint32_t src_va, uint32_t len, VjV11HotMemStats* stats) noexcept {
    if (mem1 == nullptr) {
        return false;
    }
    size_t dst_off = 0u;
    size_t src_off = 0u;
    if (!va_range_to_offset(dst_va, len, mem1_size, dst_off) || !va_range_to_offset(src_va, len, mem1_size, src_off)) {
        return false;
    }
    if (len > 0u) {
        std::memmove(mem1 + dst_off, mem1 + src_off, static_cast<size_t>(len));
    }
    if (stats != nullptr) {
        ++stats->calls_memcpy;
        stats->total_bytes_processed += len;
    }
    return true;
}

bool vj_v11_hot_memmove(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint32_t src_va, uint32_t len, VjV11HotMemStats* stats) noexcept {
    if (mem1 == nullptr) {
        return false;
    }
    size_t dst_off = 0u;
    size_t src_off = 0u;
    if (!va_range_to_offset(dst_va, len, mem1_size, dst_off) || !va_range_to_offset(src_va, len, mem1_size, src_off)) {
        return false;
    }
    if (len > 0u) {
        std::memmove(mem1 + dst_off, mem1 + src_off, static_cast<size_t>(len));
    }
    if (stats != nullptr) {
        ++stats->calls_memmove;
        stats->total_bytes_processed += len;
    }
    return true;
}

bool vj_v11_hot_memset(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint8_t value, uint32_t len, VjV11HotMemStats* stats) noexcept {
    if (mem1 == nullptr) {
        return false;
    }
    size_t dst_off = 0u;
    if (!va_range_to_offset(dst_va, len, mem1_size, dst_off)) {
        return false;
    }
    if (len > 0u) {
        std::memset(mem1 + dst_off, static_cast<int>(value), static_cast<size_t>(len));
    }
    if (stats != nullptr) {
        ++stats->calls_memset;
        stats->total_bytes_processed += len;
    }
    return true;
}

bool vj_v11_hot_dc_zero_range(
    uint8_t* mem1, size_t mem1_size, uint32_t addr_va, uint32_t len, VjV11HotMemStats* stats) noexcept {
    if (mem1 == nullptr) {
        return false;
    }
    if (len == 0u) {
        if (stats != nullptr) {
            ++stats->calls_dc_zero;
        }
        return true;
    }
    const uint32_t aligned_start = addr_va & ~31u;
    const uint32_t end_raw = addr_va + len;
    if (end_raw < addr_va) {
        return false;
    }
    const uint32_t aligned_end = (end_raw + 31u) & ~31u;
    if (aligned_end < aligned_start) {
        return false;
    }
    const uint32_t aligned_len = aligned_end - aligned_start;
    size_t dst_off = 0u;
    if (!va_range_to_offset(aligned_start, aligned_len, mem1_size, dst_off)) {
        return false;
    }
    std::memset(mem1 + dst_off, 0, static_cast<size_t>(aligned_len));
    if (stats != nullptr) {
        ++stats->calls_dc_zero;
        stats->total_bytes_processed += aligned_len;
    }
    return true;
}

bool vj_v11_hot_word_aligned_copy(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint32_t src_va, uint32_t word_count, VjV11HotMemStats* stats) noexcept {
    if (mem1 == nullptr || (dst_va & 3u) != 0u || (src_va & 3u) != 0u) {
        return false;
    }
    if (word_count > (0xFFFFFFFFu / 4u)) {
        return false;
    }
    const uint32_t byte_len = word_count * 4u;
    size_t dst_off = 0u;
    size_t src_off = 0u;
    if (!va_range_to_offset(dst_va, byte_len, mem1_size, dst_off) || !va_range_to_offset(src_va, byte_len, mem1_size, src_off)) {
        return false;
    }
    if (byte_len > 0u) {
        std::memmove(mem1 + dst_off, mem1 + src_off, static_cast<size_t>(byte_len));
    }
    if (stats != nullptr) {
        ++stats->calls_word_copy;
        stats->total_bytes_processed += byte_len;
    }
    return true;
}

bool vj_v11_hot_lzs_decompress(
    uint8_t* mem1,
    size_t mem1_size,
    uint32_t dst_va,
    uint32_t dst_capacity,
    uint32_t src_va,
    uint32_t src_len,
    uint32_t& out_written,
    VjV11HotMemStats* stats) noexcept {
    out_written = 0u;
    if (mem1 == nullptr) {
        return false;
    }
    size_t dst_off = 0u;
    size_t src_off = 0u;
    if (!va_range_to_offset(dst_va, dst_capacity, mem1_size, dst_off) || !va_range_to_offset(src_va, src_len, mem1_size, src_off)) {
        return false;
    }

    constexpr uint32_t kRingSize = 4096u;
    constexpr uint32_t kRingMask = kRingSize - 1u;
    std::array<uint8_t, kRingSize> ring{};
    uint32_t ring_pos = 0x0FEEu;

    const uint8_t* src = mem1 + src_off;
    uint8_t* dst = mem1 + dst_off;
    uint32_t sp = 0u;
    uint32_t dp = 0u;
    uint32_t flags = 0u;

    while (sp < src_len && dp < dst_capacity) {
        flags >>= 1u;
        if ((flags & 0x0100u) == 0u) {
            flags = static_cast<uint32_t>(src[sp++]) | 0xFF00u;
            if (sp >= src_len) {
                break;
            }
        }
        if ((flags & 1u) != 0u) {
            const uint8_t b = src[sp++];
            dst[dp++] = b;
            ring[ring_pos] = b;
            ring_pos = (ring_pos + 1u) & kRingMask;
        } else {
            if ((sp + 2u) > src_len) {
                return false;
            }
            const uint32_t lo = src[sp++];
            const uint32_t hi = src[sp++];
            const uint32_t ref_pos = lo | ((hi & 0xF0u) << 4u);
            const uint32_t match_len = (hi & 0x0Fu) + 3u;
            for (uint32_t k = 0u; k < match_len; ++k) {
                if (dp >= dst_capacity) {
                    return false;
                }
                const uint8_t b = ring[(ref_pos + k) & kRingMask];
                dst[dp++] = b;
                ring[ring_pos] = b;
                ring_pos = (ring_pos + 1u) & kRingMask;
            }
        }
    }

    out_written = dp;
    if (stats != nullptr) {
        ++stats->calls_lzs;
        stats->total_bytes_processed += dp;
    }
    return true;
}

bool vj_v11_hot_rle_unpack(
    uint8_t* mem1,
    size_t mem1_size,
    uint32_t dst_va,
    uint32_t dst_capacity,
    uint32_t src_va,
    uint32_t src_len,
    uint32_t& out_written,
    VjV11HotMemStats* stats) noexcept {
    out_written = 0u;
    if (mem1 == nullptr) {
        return false;
    }
    size_t dst_off = 0u;
    size_t src_off = 0u;
    if (!va_range_to_offset(dst_va, dst_capacity, mem1_size, dst_off) || !va_range_to_offset(src_va, src_len, mem1_size, src_off)) {
        return false;
    }

    const uint8_t* src = mem1 + src_off;
    uint8_t* dst = mem1 + dst_off;
    uint32_t sp = 0u;
    uint32_t dp = 0u;

    while (sp < src_len) {
        const uint8_t ctrl = src[sp++];
        if ((ctrl & 0x80u) == 0u) {
            const uint32_t run = static_cast<uint32_t>(ctrl) + 1u;
            if ((sp + run) > src_len || (dp + run) > dst_capacity) {
                return false;
            }
            std::memcpy(dst + dp, src + sp, static_cast<size_t>(run));
            sp += run;
            dp += run;
        } else {
            const uint32_t run = static_cast<uint32_t>(ctrl & 0x7Fu) + 3u;
            if (sp >= src_len || (dp + run) > dst_capacity) {
                return false;
            }
            const uint8_t val = src[sp++];
            std::memset(dst + dp, static_cast<int>(val), static_cast<size_t>(run));
            dp += run;
        }
    }

    out_written = dp;
    if (stats != nullptr) {
        ++stats->calls_rle;
        stats->total_bytes_processed += dp;
    }
    return true;
}

} // namespace vj
