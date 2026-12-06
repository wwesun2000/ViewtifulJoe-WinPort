#include "../../src/gfx/vj_v11_vulkan_sync_guard.hpp"

#include "ngc_vulkan_minimal.hpp"
#include <array>
#include <cassert>
#include <iostream>

namespace {

void test_normal_lifecycle_and_double_acquire_prevention() {
    vj::VjV11VulkanSyncGuard guard;
    assert(guard.state() == vj::VjV11FrameState::Idle);
    assert(!guard.complete_acquire(vj::VjV11AcquireStatus::Success, 0u));
    assert(guard.begin_acquire(0u));
    assert(!guard.begin_acquire(1u));
    assert(guard.complete_acquire(vj::VjV11AcquireStatus::Success, 0u));
    assert(guard.state() == vj::VjV11FrameState::Acquired);

    // Double-acquire blocked while frame is Acquired
    assert(!guard.begin_acquire(0u));
    assert(guard.telemetry().double_acquire_blocked == 2u);

    assert(guard.mark_submitted(0u));
    assert(guard.complete_present(vj::VjV11AcquireStatus::Success));
    assert(guard.state() == vj::VjV11FrameState::Idle);

    // Slot 0 semaphore still in flight until fence signals -> reuse blocked
    assert(!guard.begin_acquire(0u));
    guard.on_fence_signaled(0u);
    assert(guard.begin_acquire(0u));
}

void test_resize_minimize_out_of_date_suboptimal_and_timeout() {
    vj::VjV11VulkanSyncGuard guard;
    guard.on_wm_size(1920u, 1080u);
    assert(guard.needs_swapchain_recreate());
    guard.on_swapchain_recreated(1920u, 1080u);
    assert(!guard.needs_swapchain_recreate());

    // Minimize blocks acquire; restore marks dirty
    guard.on_minimized();
    assert(!guard.begin_acquire(0u));
    guard.on_restored(1920u, 1080u);
    assert(guard.needs_swapchain_recreate());
    guard.on_swapchain_recreated(1920u, 1080u);

    // OUT_OF_DATE marks dirty without entering Acquired
    assert(guard.begin_acquire(0u));
    assert(!guard.complete_acquire(vj::VjV11AcquireStatus::OutOfDate, 0u));
    assert(guard.needs_swapchain_recreate());
    assert(guard.state() == vj::VjV11FrameState::Idle);
    guard.on_swapchain_recreated(1920u, 1080u);

    // SUBOPTIMAL enters Acquired AND marks dirty for next frame
    assert(guard.begin_acquire(0u));
    assert(guard.complete_acquire(vj::VjV11AcquireStatus::Suboptimal, 1u));
    assert(guard.state() == vj::VjV11FrameState::Acquired);
    assert(guard.needs_swapchain_recreate());
    assert(guard.mark_submitted(0u));
    assert(guard.complete_present(vj::VjV11AcquireStatus::Suboptimal));
    guard.on_fence_signaled(0u);
    guard.on_swapchain_recreated(1920u, 1080u);

    // 3 consecutive timeouts trigger recovery_required
    guard.on_fence_timeout();
    guard.on_fence_timeout();
    assert(!guard.is_recovery_required());
    guard.on_fence_timeout();
    assert(guard.is_recovery_required());
    guard.on_swapchain_recreated(1920u, 1080u);
    assert(!guard.is_recovery_required());

    // A failed submission leaves the acquire semaphore unavailable until recreation.
    assert(guard.begin_acquire(1u));
    assert(guard.complete_acquire(vj::VjV11AcquireStatus::Success, 1u));
    guard.abort_acquired_frame();
    assert(guard.state() == vj::VjV11FrameState::Idle);
    assert(guard.is_recovery_required() && guard.needs_swapchain_recreate());
    assert(!guard.begin_acquire(1u));
    guard.on_swapchain_recreated(1920u, 1080u);
    assert(guard.begin_acquire(1u));
    assert(!guard.complete_acquire(vj::VjV11AcquireStatus::Timeout, 0u));

    // Descriptor pool watermark
    assert(guard.check_descriptor_pool_growth(4u));
    assert(!guard.check_descriptor_pool_growth(12u));
    assert(guard.telemetry().descriptor_pool_watermark_hits == 1u);
}

} // namespace

int main() {
    using namespace pn03::vk;
    constexpr std::array modes{VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_MAILBOX_KHR};
    static_assert(choose_present_mode(true, modes) == VK_PRESENT_MODE_MAILBOX_KHR);
    constexpr std::array relaxed{VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_FIFO_RELAXED_KHR};
    static_assert(choose_present_mode(true, relaxed) == VK_PRESENT_MODE_FIFO_RELAXED_KHR);
    static_assert(choose_present_mode(true, {}) == VK_PRESENT_MODE_FIFO_KHR);
    static_assert(choose_present_mode(false, modes) == VK_PRESENT_MODE_MAILBOX_KHR);
    static_assert(choose_present_mode(false, std::span(modes).first(2)) == VK_PRESENT_MODE_IMMEDIATE_KHR);
    static_assert(choose_present_mode(false, std::span(modes).subspan(1, 1)) == VK_PRESENT_MODE_FIFO_KHR);
    static_assert(choose_present_mode(false, {}) == VK_PRESENT_MODE_FIFO_KHR);
    test_normal_lifecycle_and_double_acquire_prevention();
    test_resize_minimize_out_of_date_suboptimal_and_timeout();
    std::cout << "[PASS] test_v11_vulkan_sync_guard (all 2 suites passed)\n";
    return 0;
}
