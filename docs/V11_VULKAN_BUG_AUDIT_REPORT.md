# Viewtiful Joe (GVFJ08) — VjV11 Vulkan 1.3 Windowed Stability & Performance Bug Audit

Audited source snapshots: `src/gfx/vj_vulkan_host.cpp` (2804 lines), `src/gfx/vj_host_common.hpp`, `src/gfx/vj_gfx_host.hpp`.

## Summary of Confirmed Findings

| ID | Severity | Location | Hazard |
| :--- | :---: | :--- | :--- |
| VK-01 | **P0** | `vj_vulkan_host.cpp:2259-2272`, `2653-2676` | Double-acquire / orphaned swapchain image & semaphore reuse if `render_frame()` is called twice before `end_frame_and_present()` |
| VK-02 | **P0** | `vj_vulkan_host.cpp:642-669` | `submit_one_time_commands()` destroys `done_fence` even when `vkWaitForFences` times out (`VUID-vkDestroyFence-fence-01120`) and resets an in-flight command buffer |
| VK-03 | **P1** | `vj_vulkan_host.cpp:2747-2766` | `capture_framebuffer_rgba8()` falls back to `efb_msaa_img` with `vkCmdCopyImageToBuffer` (invalid if `samples > 1`) and assumes `SHADER_READ_ONLY_OPTIMAL` |
| VK-04 | **P1** | `vj_vulkan_host.cpp:2280-2292` | Per-frame heap allocations (`pending_uploads`, `all_verts`, `all_indices`, `prepared_batches`) inside `render_frame()` hot path |
| VK-05 | **P1** | `vj_vulkan_host.cpp:220-221`, `1729`, `2234` | Minimize/restore transitions do not transition through an explicit swapchain state machine (`Idle`/`Acquired`/`Submitted`) |
| VK-06 | **P2** | `vj_vulkan_host.cpp:858-864` | Unbounded `gx_desc_pools` growth without watermark cap or pool reset on scene transitions |

## Detailed Root Causes & Minimal Unified Patch Snippets

### VK-01 (P0): Double-Acquire & Semaphore Reuse Guard
- **Root Cause**: `Win32VulkanHost::render_frame()` calls `vkAcquireNextImageKHR` (`L2259-2260`) using `slot.image_available_sem` without verifying that the frame state is `Idle`. When `VjRuntimeHost::handle_gx_copy_tex()` calls `render_frame()` without `end_frame_and_present()`, a subsequent `render_frame()` in the same VI field can acquire a second swapchain image before the first is presented.
- **Fix**: Gate acquire/submit/present with `vj::VjV11VulkanSyncGuard` (`acquire_once` invariant).

```diff
--- a/src/gfx/vj_vulkan_host.cpp
+++ b/src/gfx/vj_vulkan_host.cpp
@@ -2249,6 +2249,7 @@ void Win32VulkanHost::render_frame(const GXFrameData& frame, const TextureDecode
     if (!headless_) {
+        if (!impl_->sync_guard.can_acquire()) return;
         if (impl_->swapchain_dirty || !impl_->swapchain) {
```

### VK-02 (P0): `submit_one_time_commands` Unsignaled Fence Destruction on Timeout
- **Root Cause**: At `L664-667`, if `vkWaitForFences` returns `VK_TIMEOUT`, `ok` is `false` yet `vkDestroyFence(device, done_fence, nullptr)` still executes immediately while the GPU may still reference `done_fence` and `one_time_cmd`.
- **Fix**: On timeout, fall back to `vkQueueWaitIdle` / device-lost escalation before destroying `done_fence` or reusing `one_time_cmd`.

```diff
--- a/src/gfx/vj_vulkan_host.cpp
+++ b/src/gfx/vj_vulkan_host.cpp
@@ -664,5 +664,8 @@
             constexpr uint64_t kOneTimeTimeoutNs = 2000000000ULL;
             ok = (vk.vkWaitForFences(device, 1u, &done_fence, vk::VK_TRUE, kOneTimeTimeoutNs) == vk::VK_SUCCESS);
+            if (!ok) {
+                vk.vkQueueWaitIdle(graphics_queue);
+            }
         }
         vk.vkDestroyFence(device, done_fence, nullptr);
```

### VK-03 (P1): `capture_framebuffer_rgba8` Multisample Guard
- **Root Cause**: `L2747` falls back to `efb_msaa_img` when `efb_resolved_img` is null, then calls `vkCmdCopyImageToBuffer` (`L2759`), which is only valid for `VK_SAMPLE_COUNT_1_BIT` images.
- **Fix**: Refuse `vkCmdCopyImageToBuffer` on `efb_msaa_img` when `msaa_samples > 1u`; require resolved single-sample EFB image.

### VK-04 (P1): Eliminate Per-Frame `std::vector` Heap Allocations
- **Root Cause**: `L2280-2292` constructs 4 local `std::vector`s on every `render_frame()` call, causing allocator churn on AMD Radeon iGPU 60 FPS windowed runs.
- **Fix**: Promote `pending_uploads`, `all_verts`, `all_indices`, and `prepared_batches` to `Impl` member buffers and call `.clear()` each frame.

### VK-05 & VK-06 (P1/P2): Deferred Resize/Minimize State Machine & Descriptor Pool Watermark
- **Fix**: Wire `vj::VjV11VulkanSyncGuard` (`src/gfx/vj_v11_vulkan_sync_guard.{hpp,cpp}`) to enforce `Idle -> Acquired -> Submitted -> Idle`, track deferred `WM_SIZE` / minimize-restore, enforce finite timeouts, verify per-slot semaphore reuse, and cap descriptor pool growth via watermark alerts.
