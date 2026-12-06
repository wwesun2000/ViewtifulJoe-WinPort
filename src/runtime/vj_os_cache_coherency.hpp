#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Gekko L1 Data/Instruction Cache &
// 16 KB Locked-L1 Coherency Tracker
// Standalone C++20; uses distinct OsCache* identifiers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

#include "runtime/vj_ppc_runtime.hpp"

namespace vj::runtime {

inline constexpr uint32_t kOsCacheLineBytes = 32u;
inline constexpr uint32_t kOsCacheLcBase = 0xE0000000u;
inline constexpr uint32_t kOsCacheLcSize = 0x00004000u; // 16 KB
inline constexpr size_t   kOsCacheLcLineCount = kOsCacheLcSize / kOsCacheLineBytes;

struct OsCacheAlignedRange {
    uint32_t start = 0u;
    uint32_t length = 0u;
    uint32_t line_count = 0u;
};

struct OsCacheCodeBlock {
    uint32_t start_addr = 0u;
    uint32_t byte_len = 0u;
    bool stale = false;
};

struct OsCacheStats {
    uint64_t dc_flush_calls = 0ull;
    uint64_t dc_flush_lines = 0ull;
    uint64_t dc_invalidate_calls = 0ull;
    uint64_t dc_zero_calls = 0ull;
    uint64_t dc_zero_bytes = 0ull;
    uint64_t ic_invalidate_calls = 0ull;
    uint64_t ic_invalidate_lines = 0ull;
    uint64_t stale_code_flags = 0ull;
    uint64_t lc_dma_loads = 0ull;
    uint64_t lc_dma_stores = 0ull;
    bool lc_enabled = false;
};

using OsCacheInvalidationCb = std::function<void(uint32_t aligned_addr, uint32_t aligned_len)>;
using OsCacheZeroMemFn = std::function<bool(uint32_t addr, uint32_t len)>;
using OsCacheReadMemFn = std::function<bool(uint32_t addr, uint8_t* dst, uint32_t len)>;
using OsCacheWriteMemFn = std::function<bool(uint32_t addr, const uint8_t* src, uint32_t len)>;

class VjOsCacheCoherency {
public:
    VjOsCacheCoherency() noexcept = default;

    void reset();

    [[nodiscard]] static OsCacheAlignedRange align_range_to_cachelines(
        uint32_t addr,
        uint32_t len
    ) noexcept;

    void set_icache_invalidate_callback(OsCacheInvalidationCb cb) { ic_cb_ = std::move(cb); }
    void set_dcache_flush_callback(OsCacheInvalidationCb cb) { dc_flush_cb_ = std::move(cb); }

    // ---- L1 Data & Instruction Cache Operations ----
    OsCacheAlignedRange dc_flush_range(uint32_t addr, uint32_t len);
    OsCacheAlignedRange dc_invalidate_range(uint32_t addr, uint32_t len);
    bool dc_zero_range(uint32_t addr, uint32_t len, const OsCacheZeroMemFn& zero_fn);
    OsCacheAlignedRange ic_invalidate_range(uint32_t addr, uint32_t len);

    // ---- Stale Code-Block Coherency Tracking ----
    void register_code_block(uint32_t start_addr, uint32_t byte_len);
    size_t notify_memory_write(uint32_t addr, uint32_t len) noexcept;
    [[nodiscard]] bool is_code_block_stale(uint32_t start_addr) const noexcept;
    [[nodiscard]] size_t stale_code_block_count() const noexcept;

    // ---- 16 KB Locked-L1 Cache (LCEnable / LCLoadData / LCStoreData) ----
    void lc_enable() noexcept;
    void lc_disable() noexcept;
    [[nodiscard]] bool is_lc_enabled() const noexcept { return lc_enabled_; }

    bool lc_load_data(uint32_t lc_dst, uint32_t mem_src, uint32_t len, const OsCacheReadMemFn& read_fn);
    bool lc_store_data(uint32_t mem_dst, uint32_t lc_src, uint32_t len, const OsCacheWriteMemFn& write_fn);
    [[nodiscard]] bool lc_read_bytes(uint32_t lc_addr, uint8_t* dst, uint32_t len) const noexcept;
    [[nodiscard]] bool lc_write_bytes(uint32_t lc_addr, const uint8_t* src, uint32_t len) noexcept;
    [[nodiscard]] bool is_lc_line_valid(uint32_t line_idx) const noexcept;

    [[nodiscard]] OsCacheStats stats() const noexcept;

private:
    static bool ranges_overlap(uint32_t a_start, uint32_t a_len, uint32_t b_start, uint32_t b_len) noexcept;

    OsCacheInvalidationCb ic_cb_{};
    OsCacheInvalidationCb dc_flush_cb_{};

    std::unordered_map<uint32_t, OsCacheCodeBlock> code_blocks_;
    bool lc_enabled_ = false;
    std::array<uint8_t, kOsCacheLcSize> lc_ram_{};
    std::array<uint8_t, kOsCacheLcLineCount> lc_line_valid_{};
    OsCacheStats stats_{};
};

} // namespace vj::runtime
