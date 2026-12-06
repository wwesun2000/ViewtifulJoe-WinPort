#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj {

// Header-clean Vulkan 1.3 Windowed Frame & Swapchain Sync State Machine (VjV11).
// Zero Win32/Vulkan header dependencies; zero timers/animations (DEC-004).

enum class VjV11FrameState : uint8_t {
    Idle = 0u,
    Acquired = 1u,
    Submitted = 2u
};

enum class VjV11AcquireStatus : uint8_t {
    Success = 0u,
    Suboptimal = 1u,
    OutOfDate = 2u,
    Timeout = 3u,
    DeviceLost = 4u
};

struct VjV11SyncGuardConfig {
    uint32_t max_frames_in_flight = 2u;
    uint64_t fence_timeout_ns = 2000000000ull;   // 2s finite timeout
    uint64_t acquire_timeout_ns = 100000000ull;  // 100ms finite timeout
    uint32_t max_consecutive_timeouts = 3u;
    uint32_t descriptor_pool_watermark = 8u;
};

struct VjV11SyncGuardTelemetry {
    uint64_t acquires_ok = 0ull;
    uint64_t double_acquire_blocked = 0ull;
    uint64_t swapchain_recreations = 0ull;
    uint64_t timeout_events = 0ull;
    uint64_t descriptor_pool_watermark_hits = 0ull;
};

class VjV11VulkanSyncGuard {
public:
    explicit VjV11VulkanSyncGuard(const VjV11SyncGuardConfig& cfg = VjV11SyncGuardConfig{}) noexcept;

    void on_wm_size(uint32_t width, uint32_t height) noexcept;
    void on_minimized() noexcept;
    void on_restored(uint32_t width, uint32_t height) noexcept;

    [[nodiscard]] bool is_minimized() const noexcept { return minimized_; }
    [[nodiscard]] bool needs_swapchain_recreate() const noexcept { return swapchain_dirty_ && !minimized_; }
    [[nodiscard]] uint32_t pending_width() const noexcept { return pending_w_; }
    [[nodiscard]] uint32_t pending_height() const noexcept { return pending_h_; }
    [[nodiscard]] VjV11FrameState state() const noexcept { return state_; }
    [[nodiscard]] bool is_recovery_required() const noexcept { return recovery_required_; }

    // Marks swapchain recreation completed (resets frame state to Idle and clears dirty flag).
    void on_swapchain_recreated(uint32_t width, uint32_t height) noexcept;

    // Enforces acquire_once invariant and checks semaphore reuse safety for frame_slot.
    [[nodiscard]] bool begin_acquire(uint32_t frame_slot) noexcept;
    [[nodiscard]] bool complete_acquire(VjV11AcquireStatus status, uint32_t swapchain_image_index) noexcept;

    [[nodiscard]] bool mark_submitted(uint32_t frame_slot) noexcept;
    [[nodiscard]] bool complete_present(VjV11AcquireStatus present_status) noexcept;
    void abort_acquired_frame() noexcept;
    void on_fence_signaled(uint32_t frame_slot) noexcept;
    void on_fence_timeout() noexcept;

    // Descriptor pool growth watermark guard (returns false when pool count exceeds watermark).
    [[nodiscard]] bool check_descriptor_pool_growth(uint32_t current_pool_count) noexcept;

    [[nodiscard]] const VjV11SyncGuardConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] const VjV11SyncGuardTelemetry& telemetry() const noexcept { return stats_; }

private:
    static constexpr size_t kMaxSlots = 4u;

    VjV11SyncGuardConfig cfg_{};
    VjV11SyncGuardTelemetry stats_{};
    VjV11FrameState state_ = VjV11FrameState::Idle;
    bool acquire_started_ = false;
    bool minimized_ = false;
    bool swapchain_dirty_ = false;
    bool recovery_required_ = false;
    uint32_t pending_w_ = 0u;
    uint32_t pending_h_ = 0u;
    uint32_t active_slot_ = 0u;
    uint32_t active_image_index_ = 0u;
    uint32_t consecutive_timeouts_ = 0u;
    std::array<bool, kMaxSlots> slot_semaphore_in_flight_{};
};

} // namespace vj
