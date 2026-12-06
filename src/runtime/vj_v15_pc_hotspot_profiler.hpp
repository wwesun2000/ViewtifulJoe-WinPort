#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::runtime {

struct VjHotFunctionEntry {
    uint32_t entry_pc           = 0u;
    uint64_t total_insns        = 0u;
    uint64_t call_count         = 0u;
    uint64_t interpreted_insns  = 0u;
    double   share_percent      = 0.0;
    double   cumulative_percent = 0.0;
};

class VjV15PcHotspotProfiler {
public:
    static constexpr uint32_t kProfileBase  = 0x80003100u;
    static constexpr uint32_t kProfileEnd   = 0x80200000u;
    static constexpr size_t   kProfileSlots = static_cast<size_t>((kProfileEnd - kProfileBase) / 4u);

    VjV15PcHotspotProfiler() = default;

    void set_enabled(bool enable);
    [[nodiscard]] bool is_enabled() const noexcept { return enabled_; }
    [[nodiscard]] size_t allocated_slots() const noexcept { return pc_hits_.size(); }
    void reset_counts() noexcept;

    // The desktop controller scopes this pointer to the guest execution thread.
    static inline thread_local VjV15PcHotspotProfiler* active = nullptr;

    inline void record_pc(uint32_t pc, uint32_t instructions = 1u) noexcept {
        if (!enabled_) {
            return;
        }
        const uint32_t off = pc - kProfileBase;
        if ((off & 3u) == 0 && off < (kProfileEnd - kProfileBase)) {
            pc_hits_[static_cast<size_t>(off >> 2u)] += instructions;
            total_recorded_insns_ += instructions;
        }
    }

    inline void record_interpreted(uint32_t pc) noexcept {
        record_pc(pc);
        const uint32_t offset = pc - kProfileBase;
        if (enabled_ && !(offset & 3u) && offset < kProfileEnd - kProfileBase)
            ++interpreted_hits_[offset >> 2u];
    }

    inline void record_call(uint32_t entry_pc) noexcept {
        if (!enabled_) {
            return;
        }
        const uint32_t off = entry_pc - kProfileBase;
        if ((off & 3u) == 0 && off < (kProfileEnd - kProfileBase)) {
            ++call_hits_[static_cast<size_t>(off >> 2u)];
        }
    }

    void load_symbol_entries(const std::vector<uint32_t>& sorted_entries);
    bool load_symbol_entries_from_json(const std::string& json_path);

    [[nodiscard]] uint64_t total_recorded_insns() const noexcept { return total_recorded_insns_; }
    [[nodiscard]] size_t symbol_count() const noexcept { return symbol_entries_.size(); }

    [[nodiscard]] std::vector<VjHotFunctionEntry> top_functions(size_t limit) const;
    [[nodiscard]] std::string to_json(size_t limit = 200u) const;
    bool write_json_file(const std::string& path, size_t limit = 200u) const;

private:
    bool                  enabled_              = false;
    uint64_t              total_recorded_insns_ = 0u;
    std::vector<uint64_t> pc_hits_;
    std::vector<uint64_t> call_hits_;
    std::vector<uint64_t> interpreted_hits_;
    std::vector<uint32_t> symbol_entries_;
};

} // namespace vj::runtime
