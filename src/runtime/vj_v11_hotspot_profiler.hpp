#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace vj {

// Zero-Overhead-When-Off PowerPC PC Hotspot Profiler & Symbol Resolver (VjV11).
// Fixed-size open-addressed sample table: zero heap allocations during sampling.

struct VjV11SymbolEntry {
    uint32_t entry_va = 0u;
    uint32_t end_va = 0u;
    std::string name;
};

struct VjV11HotspotRecord {
    uint32_t entry_va = 0u;
    std::string symbol_name;
    uint64_t sample_count = 0ull;
    double percentage = 0.0;
};

class VjV11HotspotProfiler {
public:
    static constexpr size_t kTableCapacity = 4096u; // Power of two
    static constexpr size_t kTableMask = kTableCapacity - 1u;

    void set_enabled(bool enabled) noexcept { enabled_ = enabled; }
    [[nodiscard]] bool is_enabled() const noexcept { return enabled_; }

    void set_sample_stride(uint32_t stride) noexcept { stride_ = (stride == 0u) ? 1u : stride; }
    [[nodiscard]] uint32_t sample_stride() const noexcept { return stride_; }

    void set_symbols(std::vector<VjV11SymbolEntry> symbols);
    [[nodiscard]] size_t load_symbols_from_json(std::string_view json_text);

    void reset_samples() noexcept;

    // Inline zero-overhead-when-disabled fast path
    inline void sample_if_enabled(uint32_t pc_va) noexcept {
        if (!enabled_) {
            return;
        }
        ++step_counter_;
        if ((step_counter_ % stride_) != 0ull) {
            return;
        }
        record_pc_sample(pc_va);
    }

    [[nodiscard]] uint64_t total_samples() const noexcept { return total_samples_; }
    [[nodiscard]] std::vector<VjV11HotspotRecord> compute_top_hotspots(size_t top_n) const;
    [[nodiscard]] std::string export_json_report(size_t top_n) const;

private:
    struct Slot {
        uint32_t pc_va = 0u;
        uint64_t count = 0ull;
    };

    void record_pc_sample(uint32_t pc_va) noexcept;
    [[nodiscard]] const VjV11SymbolEntry* resolve_symbol(uint32_t pc_va) const noexcept;

    bool enabled_ = false;
    uint32_t stride_ = 256u;
    uint64_t step_counter_ = 0ull;
    uint64_t total_samples_ = 0ull;
    uint64_t dropped_samples_ = 0ull;
    std::array<Slot, kTableCapacity> table_{};
    std::vector<VjV11SymbolEntry> symbols_;
};

} // namespace vj
