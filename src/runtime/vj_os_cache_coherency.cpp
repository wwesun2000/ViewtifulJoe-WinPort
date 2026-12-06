#include "runtime/vj_os_cache_coherency.hpp"

#include <cstring>

namespace vj::runtime {

void VjOsCacheCoherency::reset() {
    code_blocks_.clear();
    lc_enabled_ = false;
    lc_ram_.fill(uint8_t{0u});
    lc_line_valid_.fill(uint8_t{0u});
    stats_ = OsCacheStats{};
}

OsCacheAlignedRange VjOsCacheCoherency::align_range_to_cachelines(
    uint32_t addr,
    uint32_t len
) noexcept {
    if (len == 0u) {
        return OsCacheAlignedRange{addr & ~(kOsCacheLineBytes - 1u), 0u, 0u};
    }
    const uint64_t start = static_cast<uint64_t>(addr) & ~static_cast<uint64_t>(kOsCacheLineBytes - 1u);
    const uint64_t end = (static_cast<uint64_t>(addr) + static_cast<uint64_t>(len) + (kOsCacheLineBytes - 1u)) &
                         ~static_cast<uint64_t>(kOsCacheLineBytes - 1u);
    const uint32_t aligned_len = static_cast<uint32_t>(end - start);
    return OsCacheAlignedRange{
        static_cast<uint32_t>(start),
        aligned_len,
        aligned_len / kOsCacheLineBytes
    };
}

bool VjOsCacheCoherency::ranges_overlap(
    uint32_t a_start,
    uint32_t a_len,
    uint32_t b_start,
    uint32_t b_len
) noexcept {
    if (a_len == 0u || b_len == 0u) {
        return false;
    }
    const uint64_t a_end = static_cast<uint64_t>(a_start) + a_len;
    const uint64_t b_end = static_cast<uint64_t>(b_start) + b_len;
    return static_cast<uint64_t>(a_start) < b_end && static_cast<uint64_t>(b_start) < a_end;
}

OsCacheAlignedRange VjOsCacheCoherency::dc_flush_range(uint32_t addr, uint32_t len) {
    const auto r = align_range_to_cachelines(addr, len);
    stats_.dc_flush_calls += 1ull;
    stats_.dc_flush_lines += r.line_count;
    if (r.length > 0u && dc_flush_cb_) {
        dc_flush_cb_(r.start, r.length);
    }
    return r;
}

OsCacheAlignedRange VjOsCacheCoherency::dc_invalidate_range(uint32_t addr, uint32_t len) {
    const auto r = align_range_to_cachelines(addr, len);
    stats_.dc_invalidate_calls += 1ull;
    return r;
}

bool VjOsCacheCoherency::dc_zero_range(uint32_t addr, uint32_t len, const OsCacheZeroMemFn& zero_fn) {
    const auto r = align_range_to_cachelines(addr, len);
    stats_.dc_zero_calls += 1ull;
    if (r.length == 0u) {
        return true;
    }
    if (!zero_fn || !zero_fn(r.start, r.length)) {
        return false;
    }
    stats_.dc_zero_bytes += r.length;
    (void)notify_memory_write(r.start, r.length);
    return true;
}

OsCacheAlignedRange VjOsCacheCoherency::ic_invalidate_range(uint32_t addr, uint32_t len) {
    const auto r = align_range_to_cachelines(addr, len);
    stats_.ic_invalidate_calls += 1ull;
    stats_.ic_invalidate_lines += r.line_count;
    if (r.length > 0u) {
        for (auto& [base, blk] : code_blocks_) {
            if (ranges_overlap(blk.start_addr, blk.byte_len, r.start, r.length)) {
                blk.stale = false;
            }
        }
        if (ic_cb_) {
            ic_cb_(r.start, r.length);
        }
    }
    return r;
}

void VjOsCacheCoherency::register_code_block(uint32_t start_addr, uint32_t byte_len) {
    code_blocks_[start_addr] = OsCacheCodeBlock{start_addr, byte_len, false};
}

size_t VjOsCacheCoherency::notify_memory_write(uint32_t addr, uint32_t len) noexcept {
    size_t newly_flagged = 0u;
    for (auto& [base, blk] : code_blocks_) {
        if (!blk.stale && ranges_overlap(blk.start_addr, blk.byte_len, addr, len)) {
            blk.stale = true;
            ++newly_flagged;
            stats_.stale_code_flags += 1ull;
        }
    }
    return newly_flagged;
}

bool VjOsCacheCoherency::is_code_block_stale(uint32_t start_addr) const noexcept {
    const auto it = code_blocks_.find(start_addr);
    return (it != code_blocks_.end()) && it->second.stale;
}

size_t VjOsCacheCoherency::stale_code_block_count() const noexcept {
    size_t count = 0u;
    for (const auto& [base, blk] : code_blocks_) {
        if (blk.stale) {
            ++count;
        }
    }
    return count;
}

void VjOsCacheCoherency::lc_enable() noexcept {
    lc_enabled_ = true;
    lc_line_valid_.fill(uint8_t{0u});
}

void VjOsCacheCoherency::lc_disable() noexcept {
    lc_enabled_ = false;
    lc_line_valid_.fill(uint8_t{0u});
}

bool VjOsCacheCoherency::lc_load_data(
    uint32_t lc_dst,
    uint32_t mem_src,
    uint32_t len,
    const OsCacheReadMemFn& read_fn
) {
    if (!lc_enabled_ || !read_fn || len == 0u) {
        return false;
    }
    if ((lc_dst & 31u) != 0u || (mem_src & 31u) != 0u || (len & 31u) != 0u) {
        return false;
    }
    if (lc_dst < kOsCacheLcBase || (lc_dst - kOsCacheLcBase) + len > kOsCacheLcSize) {
        return false;
    }
    const uint32_t off = lc_dst - kOsCacheLcBase;
    if (!read_fn(mem_src, lc_ram_.data() + off, len)) {
        return false;
    }
    const uint32_t first_line = off / kOsCacheLineBytes;
    const uint32_t line_cnt = len / kOsCacheLineBytes;
    for (uint32_t i = 0u; i < line_cnt; ++i) {
        lc_line_valid_[first_line + i] = uint8_t{1u};
    }
    stats_.lc_dma_loads += 1ull;
    return true;
}

bool VjOsCacheCoherency::lc_store_data(
    uint32_t mem_dst,
    uint32_t lc_src,
    uint32_t len,
    const OsCacheWriteMemFn& write_fn
) {
    if (!lc_enabled_ || !write_fn || len == 0u) {
        return false;
    }
    if ((mem_dst & 31u) != 0u || (lc_src & 31u) != 0u || (len & 31u) != 0u) {
        return false;
    }
    if (lc_src < kOsCacheLcBase || (lc_src - kOsCacheLcBase) + len > kOsCacheLcSize) {
        return false;
    }
    const uint32_t off = lc_src - kOsCacheLcBase;
    if (!write_fn(mem_dst, lc_ram_.data() + off, len)) {
        return false;
    }
    (void)notify_memory_write(mem_dst, len);
    stats_.lc_dma_stores += 1ull;
    return true;
}

bool VjOsCacheCoherency::lc_read_bytes(uint32_t lc_addr, uint8_t* dst, uint32_t len) const noexcept {
    if (!lc_enabled_ || dst == nullptr || lc_addr < kOsCacheLcBase) {
        return false;
    }
    const uint32_t off = lc_addr - kOsCacheLcBase;
    if (off + len > kOsCacheLcSize) {
        return false;
    }
    std::memcpy(dst, lc_ram_.data() + off, len);
    return true;
}

bool VjOsCacheCoherency::lc_write_bytes(uint32_t lc_addr, const uint8_t* src, uint32_t len) noexcept {
    if (!lc_enabled_ || src == nullptr || lc_addr < kOsCacheLcBase) {
        return false;
    }
    const uint32_t off = lc_addr - kOsCacheLcBase;
    if (off + len > kOsCacheLcSize) {
        return false;
    }
    std::memcpy(lc_ram_.data() + off, src, len);
    const uint32_t first_line = off / kOsCacheLineBytes;
    const uint32_t last_line = (off + len - 1u) / kOsCacheLineBytes;
    for (uint32_t l = first_line; l <= last_line; ++l) {
        lc_line_valid_[l] = uint8_t{1u};
    }
    return true;
}

bool VjOsCacheCoherency::is_lc_line_valid(uint32_t line_idx) const noexcept {
    return (line_idx < kOsCacheLcLineCount) && (lc_line_valid_[line_idx] != 0u);
}

OsCacheStats VjOsCacheCoherency::stats() const noexcept {
    OsCacheStats s = stats_;
    s.lc_enabled = lc_enabled_;
    return s;
}

} // namespace vj::runtime
