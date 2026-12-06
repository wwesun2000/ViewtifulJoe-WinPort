#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace vj {

// Verified GVFJ08 Rev 0 DOL .text section bounds (include/vj_game_adapter.hpp)
inline constexpr uint32_t kVjV6Gvfj08TextStart = 0x80003100u;
inline constexpr uint32_t kVjV6Gvfj08TextEnd   = 0x801F6760u;

enum class VjV6WatchdogAnomaly : uint16_t {
    None = 0u,
    NullVtableBranch = 1u,
    OutOfRangeBranchPc = 2u,
    MisalignedBranchPc = 3u,
    OsReceiveMsgSpinWarning = 4u,
    OsReceiveMsgSpinCeiling = 5u,
    DvdAsyncCallbackStall = 6u,
    AxVoiceUnderrunSpike = 7u,
    FiberStarvation = 8u
};

struct VjV6WatchdogConfig {
    // Default Read-Only Shadow Mode: pure observer, never mutates Guest MEM1.
    bool shadow_mode = true;
    uint32_t text_start = kVjV6Gvfj08TextStart;
    uint32_t text_end = kVjV6Gvfj08TextEnd;
    uint32_t os_recv_spin_warn_threshold = 192u;
    uint32_t os_recv_spin_ceiling = 256u;
    uint32_t dvd_async_max_pending_frames = 180u;
    uint32_t ax_underrun_spike_threshold = 4u;
    uint32_t fiber_starvation_max_idle_frames = 120u;
};

struct VjV6WatchdogEvent {
    uint64_t frame_index = 0ull;
    VjV6WatchdogAnomaly code = VjV6WatchdogAnomaly::None;
    uint32_t detail_u32 = 0u;
    std::string message;
};

struct VjV6FiberRecord {
    uint32_t fiber_id = 0u;
    uint32_t entry_pc = 0u;
    uint64_t last_tick_frame = 0ull;
    uint64_t total_ticks = 0ull;
    bool active = true;
};

struct VjV6DvdPendingRead {
    uint32_t request_id = 0u;
    uint64_t enqueue_frame = 0ull;
    uint32_t byte_length = 0u;
    bool completed = false;
};

class VjV6FiberDvdWatchdog {
public:
    explicit VjV6FiberDvdWatchdog(const VjV6WatchdogConfig& config = VjV6WatchdogConfig{}) noexcept;

    [[nodiscard]] const VjV6WatchdogConfig& config() const noexcept { return config_; }
    [[nodiscard]] bool is_shadow_mode() const noexcept { return config_.shadow_mode; }
    [[nodiscard]] const std::vector<VjV6WatchdogEvent>& events() const noexcept { return events_; }
    [[nodiscard]] bool is_healthy() const noexcept { return events_.empty(); }

    void reset() noexcept;
    void advance_frame(uint64_t frame_index);

    // Pre-check indirect branch (blrl) target PC against GVFJ08 .text bounds.
    [[nodiscard]] VjV6WatchdogAnomaly check_indirect_branch_target(uint32_t target_pc, uint32_t caller_pc = 0u);

    void register_fiber(uint32_t fiber_id, uint32_t entry_pc);
    void record_fiber_tick(uint32_t fiber_id);
    void deactivate_fiber(uint32_t fiber_id);

    // Tracks OSReceiveMessage blocking spin depth (warns approaching 256-round ceiling).
    [[nodiscard]] VjV6WatchdogAnomaly record_os_receive_msg_spin(uint32_t spin_depth);

    // Tracks pending DVDReadAsyncPrio callback queue latency.
    void record_dvd_async_enqueue(uint32_t request_id, uint32_t byte_length);
    void record_dvd_async_complete(uint32_t request_id);
    [[nodiscard]] size_t pending_dvd_count() const noexcept;

    // Tracks AX audio voice starvation / underrun spikes.
    [[nodiscard]] VjV6WatchdogAnomaly record_ax_frame(uint32_t active_voices, uint32_t underrun_events);

    [[nodiscard]] static const char* anomaly_name(VjV6WatchdogAnomaly code) noexcept;
    [[nodiscard]] std::string export_mcp_diag_json() const;

private:
    void push_event(VjV6WatchdogAnomaly code, uint32_t detail_u32, const std::string& msg);

    VjV6WatchdogConfig config_{};
    uint64_t current_frame_ = 0ull;
    uint32_t peak_os_recv_spin_ = 0u;
    uint64_t total_ax_underruns_ = 0ull;
    uint32_t consecutive_ax_underrun_frames_ = 0u;
    uint32_t peak_dvd_latency_frames_ = 0u;
    std::unordered_map<uint32_t, VjV6FiberRecord> fibers_;
    std::unordered_map<uint32_t, VjV6DvdPendingRead> dvd_reads_;
    std::vector<VjV6WatchdogEvent> events_;
};

} // namespace vj
