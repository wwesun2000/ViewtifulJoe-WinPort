#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace vj {

// Native x64 C++20 accelerated hot memory & decompression loops (VjV11).
// Entry-point-only registration via verified symbol table; zero hardcoded unverified addresses.

enum class VjV11HotMemOp : uint8_t {
    None = 0u,
    Memcpy = 1u,
    Memmove = 2u,
    Memset = 3u,
    DcZeroRange = 4u,
    WordAlignedCopy = 5u,
    LzsDecompress = 6u,
    RleUnpack = 7u
};

struct VjV11HotMemStats {
    uint64_t calls_memcpy = 0ull;
    uint64_t calls_memmove = 0ull;
    uint64_t calls_memset = 0ull;
    uint64_t calls_dc_zero = 0ull;
    uint64_t calls_word_copy = 0ull;
    uint64_t calls_lzs = 0ull;
    uint64_t calls_rle = 0ull;
    uint64_t total_bytes_processed = 0ull;
};

class VjV11HotMemEntryTable {
public:
    static constexpr uint32_t kMem1Base = 0x80000000u;
    static constexpr uint32_t kMem1Size = 0x01800000u; // 24 MiB

    // Registers a verified .text entry-point virtual address (must be 4-byte aligned in MEM1).
    [[nodiscard]] bool register_entry(uint32_t entry_va, VjV11HotMemOp op);

    // Parses verified symbol JSON entries ({"address":"0x80...","name":"memcpy"}) into op table.
    [[nodiscard]] size_t load_from_symbol_json(std::string_view json_text);

    [[nodiscard]] VjV11HotMemOp lookup(uint32_t pc_va) const noexcept;
    [[nodiscard]] size_t size() const noexcept { return entries_.size(); }
    void clear() noexcept { entries_.clear(); }

private:
    std::unordered_map<uint32_t, VjV11HotMemOp> entries_;
};

// Bounds-checked MEM1 native accelerated memory routines.
[[nodiscard]] bool vj_v11_hot_memcpy(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint32_t src_va, uint32_t len, VjV11HotMemStats* stats = nullptr) noexcept;

[[nodiscard]] bool vj_v11_hot_memmove(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint32_t src_va, uint32_t len, VjV11HotMemStats* stats = nullptr) noexcept;

[[nodiscard]] bool vj_v11_hot_memset(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint8_t value, uint32_t len, VjV11HotMemStats* stats = nullptr) noexcept;

// GameCube DCZeroRange semantics: zeroes all 32-byte cache lines intersecting [addr_va, addr_va + len).
[[nodiscard]] bool vj_v11_hot_dc_zero_range(
    uint8_t* mem1, size_t mem1_size, uint32_t addr_va, uint32_t len, VjV11HotMemStats* stats = nullptr) noexcept;

// 4-byte aligned big-endian word block copy.
[[nodiscard]] bool vj_v11_hot_word_aligned_copy(
    uint8_t* mem1, size_t mem1_size, uint32_t dst_va, uint32_t src_va, uint32_t word_count, VjV11HotMemStats* stats = nullptr) noexcept;

// Standard 4096-byte ring-buffer LZS/LZSS decompression (init cursor 0xFEE, LSB-first flags).
[[nodiscard]] bool vj_v11_hot_lzs_decompress(
    uint8_t* mem1,
    size_t mem1_size,
    uint32_t dst_va,
    uint32_t dst_capacity,
    uint32_t src_va,
    uint32_t src_len,
    uint32_t& out_written,
    VjV11HotMemStats* stats = nullptr) noexcept;

// Signed control-byte RLE unpack (ctrl < 0x80: ctrl+1 literals; ctrl >= 0x80: repeat next byte (ctrl&0x7F)+3 times).
[[nodiscard]] bool vj_v11_hot_rle_unpack(
    uint8_t* mem1,
    size_t mem1_size,
    uint32_t dst_va,
    uint32_t dst_capacity,
    uint32_t src_va,
    uint32_t src_len,
    uint32_t& out_written,
    VjV11HotMemStats* stats = nullptr) noexcept;

} // namespace vj
