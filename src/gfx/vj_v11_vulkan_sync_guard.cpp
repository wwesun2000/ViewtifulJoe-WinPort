#include "vj_v11_vulkan_sync_guard.hpp"

namespace vj {

VjV11VulkanSyncGuard::VjV11VulkanSyncGuard(const VjV11SyncGuardConfig& cfg) noexcept : cfg_(cfg) {
    if (cfg_.max_frames_in_flight == 0u || cfg_.max_frames_in_flight > kMaxSlots) {
        cfg_.max_frames_in_flight = 2u;
    }
    if (cfg_.max_consecutive_timeouts == 0u) cfg_.max_consecutive_timeouts = 3u;
    if (cfg_.fence_timeout_ns == 0ull) {
        cfg_.fence_timeout_ns = 2000000000ull;
    }
    if (cfg_.acquire_timeout_ns == 0ull) {
        cfg_.acquire_timeout_ns = 100000000ull;
    }
}

void VjV11VulkanSyncGuard::on_wm_size(uint32_t width, uint32_t height) noexcept {
    if (width == 0u || height == 0u) {
        minimized_ = true;
        return;
    }
    minimized_ = false;
    pending_w_ = width;
    pending_h_ = height;
    swapchain_dirty_ = true;
}

void VjV11VulkanSyncGuard::on_minimized() noexcept {
    minimized_ = true;
}

void VjV11VulkanSyncGuard::on_restored(uint32_t width, uint32_t height) noexcept {
    on_wm_size(width, height);
}

void VjV11VulkanSyncGuard::on_swapchain_recreated(uint32_t width, uint32_t height) noexcept {
    pending_w_ = width;
    pending_h_ = height;
    swapchain_dirty_ = false;
    recovery_required_ = false;
    consecutive_timeouts_ = 0u;
    state_ = VjV11FrameState::Idle;
    acquire_started_ = false;
    slot_semaphore_in_flight_.fill(false);
    ++stats_.swapchain_recreations;
}

bool VjV11VulkanSyncGuard::begin_acquire(uint32_t frame_slot) noexcept {
    if (minimized_ || recovery_required_) {
        return false;
    }
    if (acquire_started_ || state_ != VjV11FrameState::Idle) {
        ++stats_.double_acquire_blocked;
        return false;
    }
    const uint32_t slot = frame_slot % cfg_.max_frames_in_flight;
    if (slot_semaphore_in_flight_[slot]) {
        // Fence has not yet signaled for this frame slot; semaphore reuse forbidden
        ++stats_.double_acquire_blocked;
        return false;
    }
    acquire_started_ = true;
    active_slot_ = slot;
    return true;
}

bool VjV11VulkanSyncGuard::complete_acquire(VjV11AcquireStatus status, uint32_t swapchain_image_index) noexcept {
    if (!acquire_started_ || state_ != VjV11FrameState::Idle) return false;
    acquire_started_ = false;
    switch (status) {
        case VjV11AcquireStatus::Success:
            state_ = VjV11FrameState::Acquired;
            active_image_index_ = swapchain_image_index;
            slot_semaphore_in_flight_[active_slot_] = true;
            consecutive_timeouts_ = 0u;
            ++stats_.acquires_ok;
            return true;
        case VjV11AcquireStatus::Suboptimal:
            // Image IS acquired and semaphore WILL signal; submit then recreate on next frame
            state_ = VjV11FrameState::Acquired;
            active_image_index_ = swapchain_image_index;
            slot_semaphore_in_flight_[active_slot_] = true;
            swapchain_dirty_ = true;
            consecutive_timeouts_ = 0u;
            ++stats_.acquires_ok;
            return true;
        case VjV11AcquireStatus::OutOfDate:
            swapchain_dirty_ = true;
            state_ = VjV11FrameState::Idle;
            return false;
        case VjV11AcquireStatus::Timeout:
            on_fence_timeout();
            state_ = VjV11FrameState::Idle;
            return false;
        case VjV11AcquireStatus::DeviceLost:
            recovery_required_ = true;
            swapchain_dirty_ = true;
            state_ = VjV11FrameState::Idle;
            return false;
    }
    return false;
}

bool VjV11VulkanSyncGuard::mark_submitted(uint32_t frame_slot) noexcept {
    const uint32_t slot = frame_slot % cfg_.max_frames_in_flight;
    if (state_ != VjV11FrameState::Acquired || slot != active_slot_) {
        return false;
    }
    state_ = VjV11FrameState::Submitted;
    return true;
}

bool VjV11VulkanSyncGuard::complete_present(VjV11AcquireStatus present_status) noexcept {
    if (state_ != VjV11FrameState::Submitted) {
        return false;
    }
    state_ = VjV11FrameState::Idle;
    if (present_status == VjV11AcquireStatus::OutOfDate || present_status == VjV11AcquireStatus::Suboptimal) {
        swapchain_dirty_ = true;
    } else if (present_status == VjV11AcquireStatus::DeviceLost) {
        recovery_required_ = true;
        swapchain_dirty_ = true;
    }
    return (present_status == VjV11AcquireStatus::Success || present_status == VjV11AcquireStatus::Suboptimal);
}

void VjV11VulkanSyncGuard::abort_acquired_frame() noexcept {
    if (state_ != VjV11FrameState::Acquired) return;
    state_ = VjV11FrameState::Idle;
    recovery_required_ = true;
    swapchain_dirty_ = true;
}

void VjV11VulkanSyncGuard::on_fence_signaled(uint32_t frame_slot) noexcept {
    const uint32_t slot = frame_slot % cfg_.max_frames_in_flight;
    slot_semaphore_in_flight_[slot] = false;
    consecutive_timeouts_ = 0u;
}

void VjV11VulkanSyncGuard::on_fence_timeout() noexcept {
    ++stats_.timeout_events;
    ++consecutive_timeouts_;
    if (consecutive_timeouts_ >= cfg_.max_consecutive_timeouts) {
        recovery_required_ = true;
        swapchain_dirty_ = true;
    }
}

bool VjV11VulkanSyncGuard::check_descriptor_pool_growth(uint32_t current_pool_count) noexcept {
    if (current_pool_count > cfg_.descriptor_pool_watermark) {
        ++stats_.descriptor_pool_watermark_hits;
        return false;
    }
    return true;
}

} // namespace vj
