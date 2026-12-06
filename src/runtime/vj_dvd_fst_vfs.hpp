#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vj::runtime {

struct FstEntry {
    int32_t     entrynum    = -1;
    std::string name{};
    std::string full_path{};
    bool        is_dir      = false;
    uint32_t    disc_offset = 0u; // For files: byte offset on disc; for dirs: parent index
    uint32_t    size_bytes  = 0u; // For files: byte size; for dirs: next sibling index
};

struct VfsResolvedEntry {
    bool        found             = false;
    int32_t     entrynum          = -1;
    std::string canonical_path{};
    bool        is_dir            = false;
    uint32_t    disc_offset       = 0u;
    uint32_t    size_bytes        = 0u;
    bool        is_overridden     = false;
    int32_t     override_priority = 0;
};

enum class DvdRequestState : uint8_t {
    Pending    = 0u,
    InProgress = 1u,
    Completed  = 2u,
    Canceled   = 3u,
    Error      = 4u
};

struct DvdReadResult {
    uint64_t             request_id    = 0u;
    int32_t              entrynum      = -1;
    DvdRequestState      state         = DvdRequestState::Error;
    bool                 from_override = false;
    std::vector<uint8_t> data{};
    std::string          error{};
};

using DvdReadCallback = std::function<void(const DvdReadResult&)>;
using BaseDiscReadFn  = std::function<bool(uint32_t disc_offset, uint32_t length, std::vector<uint8_t>& out_bytes)>;

struct DvdTimingModel {
    uint64_t seek_cycles        = 500u;
    uint64_t cycles_per_byte    = 2u;
    uint64_t override_seek_cost = 50u;
};

struct VfsStats {
    uint64_t completed_reads = 0u;
    uint64_t canceled_reads  = 0u;
    uint64_t failed_reads    = 0u;
    uint64_t override_hits   = 0u;
    uint64_t base_disc_hits  = 0u;
    uint64_t total_bytes     = 0u;
};

class VjDvdFstVfs {
public:
    VjDvdFstVfs() = default;

    void reset();
    void set_timing_model(const DvdTimingModel& model) noexcept { timing_ = model; }
    void set_base_disc_reader(BaseDiscReadFn reader) { base_reader_ = std::move(reader); }

    // Clean-room big-endian GameCube FST parser (12-byte entries + trailing string table)
    bool parse_fst(std::span<const uint8_t> fst_bytes, std::string& err_msg);

    // Non-destructive mod / HD texture override overlays (higher priority wins)
    bool mount_mod_overlay(const std::filesystem::path& overlay_root, int32_t priority, std::string& err_msg);
    bool add_memory_override(std::string_view virtual_path, std::vector<uint8_t> payload, int32_t priority = 0);
    bool remove_override(std::string_view virtual_path);
    void clear_overrides();

    // Path normalization & case-insensitive resolution
    static std::string normalize_path(std::string_view raw_path);
    [[nodiscard]] VfsResolvedEntry resolve_path(std::string_view virtual_path) const;
    [[nodiscard]] VfsResolvedEntry resolve_entrynum(int32_t entrynum) const;
    [[nodiscard]] int32_t path_to_entrynum(std::string_view virtual_path) const;
    [[nodiscard]] std::vector<std::string> list_paths(std::string_view prefix = "") const;
    [[nodiscard]] size_t entry_count() const noexcept { return entries_.size(); }

    // Synchronous read convenience helper
    DvdReadResult sync_read(int32_t entrynum, uint32_t offset, uint32_t length);
    DvdReadResult sync_read_path(std::string_view virtual_path, uint32_t offset, uint32_t length);

    // Asynchronous priority queue with simulated cycle budget (lower priority number runs first)
    uint64_t enqueue_read(
        int32_t entrynum,
        uint32_t offset,
        uint32_t length,
        int32_t priority,
        DvdReadCallback cb
    );
    uint64_t enqueue_read_path(
        std::string_view virtual_path,
        uint32_t offset,
        uint32_t length,
        int32_t priority,
        DvdReadCallback cb
    );
    bool cancel_request(uint64_t request_id);

    // Advances simulated DVD clock by cycle_budget; returns number of requests completed in this tick.
    uint32_t tick_cycles(uint64_t cycle_budget);
    [[nodiscard]] size_t pending_request_count() const noexcept { return queue_.size(); }
    [[nodiscard]] const VfsStats& stats() const noexcept { return stats_; }

private:
    struct OverrideEntry {
        int32_t               priority = 0;
        bool                  is_file_backed = false;
        std::filesystem::path host_path{};
        std::vector<uint8_t>  memory_bytes{};
        uint32_t              size_bytes = 0u;
    };

    struct QueuedRequest {
        uint64_t        request_id       = 0u;
        int32_t         entrynum         = -1;
        std::string     normalized_path{};
        uint32_t        offset           = 0u;
        uint32_t        length           = 0u;
        int32_t         priority         = 2;
        uint64_t        remaining_cycles = 0u;
        DvdRequestState state            = DvdRequestState::Pending;
        DvdReadCallback callback{};
    };

    DvdReadResult execute_read_now(uint64_t req_id, int32_t entrynum, const std::string& norm_path, uint32_t offset, uint32_t length);

    DvdTimingModel                                timing_{};
    BaseDiscReadFn                                base_reader_{};
    std::vector<FstEntry>                         entries_{};
    std::unordered_map<std::string, int32_t>      path_to_entry_{};
    std::unordered_map<std::string, OverrideEntry> overrides_{};
    std::vector<QueuedRequest>                    queue_{};
    uint64_t                                      next_request_id_ = 1u;
    VfsStats                                      stats_{};
};

} // namespace vj::runtime
