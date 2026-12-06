#include "vj_vulkan_host.hpp"
#include "vj_v11_vulkan_sync_guard.hpp"
#include "ngc_vulkan_minimal.hpp"
#include "ngc_vulkan_shaders.hpp"
#include "ngc_logger.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "vj_win32_host_window.inl"
#endif

namespace pn03::vk {

bool VkDynamicDispatch::load_loader() noexcept {
#ifdef _WIN32
    if (!dll) {
        dll = LoadLibraryW(L"vulkan-1.dll");
    }
    if (!dll) return false;
    auto get_sym = [&](const char* name) -> void* {
        return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(dll), name));
    };
    bool ok = true;
    ok &= load_proc(vkGetInstanceProcAddr, get_sym("vkGetInstanceProcAddr"));
    ok &= load_proc(vkGetDeviceProcAddr, get_sym("vkGetDeviceProcAddr"));
    ok &= load_proc(vkCreateInstance, get_sym("vkCreateInstance"));
    ok &= load_proc(vkDestroyInstance, get_sym("vkDestroyInstance"));
    ok &= load_proc(vkEnumeratePhysicalDevices, get_sym("vkEnumeratePhysicalDevices"));
    ok &= load_proc(vkGetPhysicalDeviceProperties, get_sym("vkGetPhysicalDeviceProperties"));
    ok &= load_proc(vkGetPhysicalDeviceFeatures, get_sym("vkGetPhysicalDeviceFeatures"));
    ok &= load_proc(vkGetPhysicalDeviceFormatProperties, get_sym("vkGetPhysicalDeviceFormatProperties"));
    ok &= load_proc(vkGetPhysicalDeviceImageFormatProperties, get_sym("vkGetPhysicalDeviceImageFormatProperties"));
    ok &= load_proc(vkGetPhysicalDeviceQueueFamilyProperties, get_sym("vkGetPhysicalDeviceQueueFamilyProperties"));
    ok &= load_proc(vkGetPhysicalDeviceMemoryProperties, get_sym("vkGetPhysicalDeviceMemoryProperties"));
    ok &= load_proc(vkCreateDevice, get_sym("vkCreateDevice"));
    ok &= load_proc(vkDestroyDevice, get_sym("vkDestroyDevice"));
    return ok;
#else
    return false;
#endif
}

void VkDynamicDispatch::unload() noexcept {
#ifdef _WIN32
    if (dll) {
        FreeLibrary(static_cast<HMODULE>(dll));
        dll = nullptr;
    }
#endif
}

} // namespace pn03::vk

namespace vj {

namespace vk = pn03::vk;

namespace {

constexpr uint32_t kMaxFramesInFlight       = 2u;
// GXCopyTex submissions must not consume either of the two presentation slots.
// Stage 1 submits three EFB feedback copies between display copies.
constexpr uint32_t kCopySlots = 3u * kMaxFramesInFlight;
constexpr uint32_t kSubmissionSlots = kMaxFramesInFlight + kCopySlots;
constexpr size_t   kGxUboStride             = 256u;
constexpr size_t   kMaxGxUboSlotsPerFrame   = kHostMaxDynamicIndices / 3u + 2u;
constexpr uint32_t kDescPoolChunkSets       = 4096u;
constexpr size_t   kMaxCachedDescSets       = 8192u;
constexpr vk::VkFlags kVkAccessTransferReadBit = 0x00000800u; // VK_ACCESS_TRANSFER_READ_BIT
constexpr vk::VkFlags kVkMemoryPropertyHostCachedBit = 0x00000008u; // VK_MEMORY_PROPERTY_HOST_CACHED_BIT

struct UploadBlock {
    vk::VkBuffer buffer = nullptr;
    vk::VkDeviceMemory memory = nullptr;
    void* mapped = nullptr;
    size_t capacity = 0u;
    size_t used = 0u;
};

struct CachedDescriptor {
    vk::VkDescriptorSet set = nullptr;
    vk::VkDescriptorPool pool = nullptr;
    uint64_t last_use = 0u;
};

struct DescriptorPool {
    vk::VkDescriptorPool handle = nullptr;
    uint32_t used = 0u;
};

struct CachedTexture {
    vk::VkImage        img             = nullptr;
    vk::VkDeviceMemory mem             = nullptr;
    vk::VkImageView    view            = nullptr;
    uint32_t           w               = 0u;
    uint32_t           h               = 0u;
    uint16_t           guest_width = 0, guest_height = 0;
    uint32_t           guest_format = 0;
    bool               copy_ready      = false;
    size_t             byte_size       = 0u;
    uint64_t           last_used_frame = 0u;
};

struct OvDrawItem {
    vk::VkDescriptorSet desc_set = nullptr;
    uint32_t            idx_off  = 0u;
};

struct PendingImageUpload {
    vk::VkImage        img         = nullptr;
    vk::VkBuffer       staging_buf = nullptr;
    vk::VkDeviceSize   offset      = 0u;
    uint32_t           w           = 0u;
    uint32_t           h           = 0u;
};

struct TexDescKey {
    uint64_t view0 = 0u;
    uint64_t view1 = 0u;
    uint32_t samp0 = 0u;
    uint32_t samp1 = 0u;
    bool operator==(const TexDescKey& o) const noexcept {
        return view0 == o.view0 && view1 == o.view1 && samp0 == o.samp0 && samp1 == o.samp1;
    }
};

struct TexDescKeyHash {
    size_t operator()(const TexDescKey& k) const noexcept {
        uint64_t h = k.view0 * 11400714819323198485ULL;
        h ^= k.view1 + 0x9e3779b97f4a7c15ULL + (h << 6u) + (h >> 2u);
        h ^= (static_cast<uint64_t>(k.samp0) << 16u) | static_cast<uint64_t>(k.samp1);
        h ^= h >> 30u;
        h *= 0xbf58476d1ce4e5b9ULL;
        h ^= h >> 27u;
        return static_cast<size_t>(h);
    }
};

struct FrameSlot {
    vk::VkFence         in_flight_fence     = nullptr;
    bool                fence_pending       = false;
    vk::VkFence         acquire_fence       = nullptr;
    bool                acquire_aborted    = false;
    vk::VkSemaphore     image_available_sem = nullptr;
    vk::VkCommandBuffer cmd_buf             = nullptr;

    vk::VkBuffer        dyn_vb              = nullptr;
    vk::VkDeviceMemory  dyn_vb_mem          = nullptr;
    void*               dyn_vb_mapped       = nullptr;
    size_t              dyn_vb_bytes        = 0u;

    vk::VkBuffer        dyn_ib              = nullptr;
    vk::VkDeviceMemory  dyn_ib_mem          = nullptr;
    void*               dyn_ib_mapped       = nullptr;
    size_t              dyn_ib_bytes        = 0u;

    vk::VkBuffer        fxaa_ubo            = nullptr;
    vk::VkDeviceMemory  fxaa_ubo_mem        = nullptr;
    void*               fxaa_ubo_mapped     = nullptr;
    vk::VkDescriptorSet fxaa_desc_set       = nullptr;

    UploadBlock scene;
    CachedTexture xfb;
    std::vector<PendingImageUpload> xfb_upload;
    std::vector<UploadBlock> uploads;
    std::unordered_map<TexDescKey, CachedDescriptor, TexDescKeyHash> descriptors;
    std::vector<CachedDescriptor> retired_descriptors;
    std::vector<CachedTexture>    retired_textures;
};

vk::VkFlags sample_count_to_vk(uint32_t count) noexcept {
    switch (count) {
        case 8u: return vk::VK_SAMPLE_COUNT_8_BIT;
        case 4u: return vk::VK_SAMPLE_COUNT_4_BIT;
        case 2u: return vk::VK_SAMPLE_COUNT_2_BIT;
        default: return vk::VK_SAMPLE_COUNT_1_BIT;
    }
}

uint32_t resolve_requested_msaa(AntiAliasingMode mode) noexcept {
    switch (mode) {
        case AntiAliasingMode::MSAA_2x: return 2u;
        case AntiAliasingMode::MSAA_4x: return 4u;
        case AntiAliasingMode::MSAA_8x: return 8u;
        default: return 1u;
    }
}

vk::VkSamplerAddressMode wrap_to_vk(uint32_t w) noexcept {
    if (w == 0u) return vk::VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (w == 2u) return vk::VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    return vk::VK_SAMPLER_ADDRESS_MODE_REPEAT;
}


inline uint32_t make_gx_blend_key(const GXDrawBatch& b) noexcept {
    return (b.blend_type & 1u) |
           ((b.blend_subtract ? 1u : 0u) << 1u) |
           ((b.blend_logic_en ? 1u : 0u) << 2u) |
           ((b.blend_src & 7u) << 3u) |
           ((b.blend_dst & 7u) << 6u) |
           ((b.blend_logic_op & 0xFu) << 9u) |
           ((b.color_update ? 1u : 0u) << 13u) |
           ((b.alpha_update ? 1u : 0u) << 14u) |
           (((b.z_enable ? b.z_func : 3u) & 7u) << 15u);
}

using VkBlendFactorT = decltype(vk::VkPipelineColorBlendAttachmentState::srcColorBlendFactor);
using VkBlendOpT     = decltype(vk::VkPipelineColorBlendAttachmentState::colorBlendOp);

// Standard Vulkan 1.0/1.3 VkBlendFactor / VkBlendOp specification integer values
inline VkBlendFactorT gx_blend_to_vk_color(uint32_t factor, bool is_src) noexcept {
    switch (factor & 7u) {
        case 0u: return static_cast<VkBlendFactorT>(0u); // VK_BLEND_FACTOR_ZERO
        case 1u: return static_cast<VkBlendFactorT>(1u); // VK_BLEND_FACTOR_ONE
        case 2u: return static_cast<VkBlendFactorT>(is_src ? 4u : 2u); // DST_COLOR / SRC_COLOR
        case 3u: return static_cast<VkBlendFactorT>(is_src ? 5u : 3u); // ONE_MINUS_DST_COLOR / ONE_MINUS_SRC_COLOR
        case 4u: return static_cast<VkBlendFactorT>(6u); // VK_BLEND_FACTOR_SRC_ALPHA
        case 5u: return static_cast<VkBlendFactorT>(7u); // VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA
        case 6u: return static_cast<VkBlendFactorT>(8u); // VK_BLEND_FACTOR_DST_ALPHA
        case 7u: return static_cast<VkBlendFactorT>(9u); // VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA
        default: return static_cast<VkBlendFactorT>(1u);
    }
}

inline VkBlendFactorT gx_blend_to_vk_alpha(uint32_t factor, bool is_src) noexcept {
    switch (factor & 7u) {
        case 0u: return static_cast<VkBlendFactorT>(0u); // ZERO
        case 1u: return static_cast<VkBlendFactorT>(1u); // ONE
        case 2u: return static_cast<VkBlendFactorT>(is_src ? 8u : 6u); // DST_ALPHA / SRC_ALPHA
        case 3u: return static_cast<VkBlendFactorT>(is_src ? 9u : 7u); // ONE_MINUS_DST_ALPHA / ONE_MINUS_SRC_ALPHA
        case 4u: return static_cast<VkBlendFactorT>(6u); // SRC_ALPHA
        case 5u: return static_cast<VkBlendFactorT>(7u); // ONE_MINUS_SRC_ALPHA
        case 6u: return static_cast<VkBlendFactorT>(8u); // DST_ALPHA
        case 7u: return static_cast<VkBlendFactorT>(9u); // ONE_MINUS_DST_ALPHA
        default: return static_cast<VkBlendFactorT>(1u);
    }
}

#ifdef _WIN32
LRESULT CALLBACK VjVulkanWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* host = reinterpret_cast<Win32VulkanHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CLOSE:
            if (host) host->mark_close_requested();
            return 0;
        case WM_DESTROY:
            if (host) host->mark_close_requested();
            return 0;
        case WM_SIZE:
            if (host) {
                host->handle_window_resize(wParam == SIZE_MINIMIZED ? 0u : LOWORD(lParam),
                                           wParam == SIZE_MINIMIZED ? 0u : HIWORD(lParam));
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && (GetKeyState(VK_SHIFT) & 0x8000) != 0) {
                if (host) host->mark_close_requested();
                return 0;
            }
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}
#endif

// GX scrolls the strips by rotating the order of three adjacent tiles. Identify
// complete bands in spatial order while preserving the original draw order.
struct FilmTile {
    size_t batch;
    uint32_t material;
    bool top;
    float left, right, height;
};

void mark_film_bands(const GXFrameData& frame, size_t vertices, size_t indices,
                     float x, float y, float w, float h, std::vector<FilmTile>& tiles,
                     std::vector<uint8_t>& wide) {
    wide.assign(frame.draw_batches.size(), 0);
    tiles.clear();
    for (size_t i = 0; i < frame.draw_batches.size(); ++i) {
        const auto& b = frame.draw_batches[i];
        if (b.proj_type != 1u || !b.color_update || b.has_stage1_tex) continue;
        if (b.has_texture && ((b.texture.format != GX_TF_C4 && b.texture.format != GX_TF_C8) ||
            !b.texture.height || b.texture.width < 3u * b.texture.height)) continue;
        const auto q = VjV3FilmGrainClassifier::compute_ortho_bounds(b, frame.vertices.data(), vertices,
            frame.indices.data(), indices, x, y, w, h, b.index_count);
        if (!q.valid || q.span_y() <= 0.01f || q.span_y() > 0.4f || q.span_x() <= 0.f) continue;
        const bool top = q.max_ny >= 0.90f && q.min_ny > 0.5f;
        const bool bottom = q.min_ny <= -0.90f && q.max_ny < -0.5f;
        if (!top && !bottom) continue;
        if (!b.has_texture) {
            bool black = true;
            for (size_t j = 0; j < b.index_count; ++j) {
                const auto& c = frame.vertices[frame.indices[b.index_offset+j]].color0;
                if (c[0] > .02f || c[1] > .02f || c[2] > .02f) { black = false; break; }
            }
            if (!black) continue;
        }
        tiles.push_back({i, b.has_texture ? b.texture.data_vaddr : 0u, top, q.min_nx, q.max_nx, q.span_y()});
    }
    std::sort(tiles.begin(), tiles.end(), [](const FilmTile& a, const FilmTile& b) {
        if (a.material != b.material) return a.material < b.material;
        if (a.top != b.top) return a.top < b.top;
        return a.left < b.left;
    });
    for (size_t first = 0; first < tiles.size();) {
        size_t end = first;
        float right[2] = {-1.f, -1.f};
        const auto& seed = tiles[first];
        while (end < tiles.size() && tiles[end].material == seed.material) {
            const auto& t = tiles[end++];
            if (std::fabs(t.height - seed.height) <= .04f && t.left <= right[t.top] + .03f)
                right[t.top] = (std::max)(right[t.top], t.right);
        }
        if (right[0] >= .95f && right[1] >= .95f) {
            for (size_t j = first; j < end; ++j)
                if (std::fabs(tiles[j].height - seed.height) <= .04f) wide[tiles[j].batch] = 1u;
        }
        first = end;
    }
}

// The theater close-up blends four slightly offset copies at quarter opacity.
bool has_four_offset_copy_taps(const GXFrameData& frame, size_t first, size_t vertices, size_t indices,
                               float x, float y, float w, float h) {
    if (frame.draw_batches.size() - first < 4u) return false;
    const auto& texture = frame.draw_batches[first].texture;
    bool above = false, below = false, left = false, right = false;
    for (size_t i = first; i < first + 4u; ++i) {
        const auto& b = frame.draw_batches[i];
        if (b.proj_type != 1u || !b.has_texture || b.has_stage1_tex || b.index_count != 6u ||
            b.texture.data_vaddr != texture.data_vaddr || b.texture.width != texture.width ||
            b.texture.height != texture.height || b.texture.format != texture.format ||
            b.blend_type != 1u || b.blend_src != 4u || b.blend_dst != 5u || b.blend_subtract) return false;
        const auto q = VjV3FilmGrainClassifier::compute_ortho_bounds(b, frame.vertices.data(), vertices,
            frame.indices.data(), indices, x, y, w, h, 6u);
        if (!q.valid || std::fabs(q.min_nx + 1.f) > .02f || std::fabs(q.max_nx - 1.f) > .02f ||
            std::fabs(q.min_ny + 1.f) > .02f || std::fabs(q.max_ny - 1.f) > .02f ||
            std::fabs(q.min_u) > .001f || std::fabs(q.min_v) > .001f ||
            std::fabs(q.max_u - 1.f) > .001f || std::fabs(q.max_v - 1.f) > .001f) return false;
        for (size_t j = 0; j < b.index_count; ++j)
            if (std::fabs(frame.vertices[frame.indices[b.index_offset+j]].color0[3] - .25f) > .003f) return false;
        above |= q.max_ny > 1.001f;
        below |= q.min_ny < -1.001f;
        left |= q.min_nx < -1.001f;
        right |= q.max_nx > 1.001f;
    }
    return above && below && left && right;
}

} // namespace

struct Win32VulkanHost::Impl {
    vk::VkDynamicDispatch               vk{};
    vk::VkInstance                      instance        = nullptr;
    vk::VkPhysicalDevice                phys_dev        = nullptr;
    vk::VkDevice                        device          = nullptr;
    vk::VkQueue                         graphics_queue  = nullptr;
    vk::VkQueue                         present_queue = nullptr;
    uint32_t                            family_queue_count = 1u;
#ifdef _WIN32
    HANDLE present_thread = nullptr, present_request = nullptr, present_done = nullptr;
    bool stop_present = false, present_pending = false;
    struct PresentJob {
        vk::VkSwapchainKHR chain{};
        vk::VkSemaphore semaphore{};
        uint32_t image{};
        vk::VkResult result{};
        double elapsed_ms{};
        std::chrono::steady_clock::time_point ended{};
    } job;
    static DWORD WINAPI run_present(void* user) {
        auto& self = *static_cast<Impl*>(user);
        while (WaitForSingleObject(self.present_request, INFINITE) == WAIT_OBJECT_0 && !self.stop_present) {
            auto& job = self.job;
            vk::VkPresentInfoKHR info{};
            info.sType = vk::VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            info.waitSemaphoreCount = info.swapchainCount = 1u;
            info.pWaitSemaphores = &job.semaphore;
            info.pSwapchains = &job.chain;
            info.pImageIndices = &job.image;
            const auto start = self.trace_start();
            job.result = self.vk.vkQueuePresentKHR(self.present_queue, &info);
            if (self.trace_wsi) {
                job.ended = Clock::now();
                job.elapsed_ms = std::chrono::duration<double, std::milli>(job.ended - start).count();
            }
            SetEvent(self.present_done);
        }
        return 0u;
    }
#endif
    uint32_t                            queue_family    = 0u;
    vk::VkSurfaceKHR                    surface         = nullptr;
    vk::VkPhysicalDeviceMemoryProperties mem_props{};
    bool                                aniso_supported = false;

    vk::VkCommandPool                   cmd_pool        = nullptr;
    vk::VkCommandBuffer                 one_time_cmd    = nullptr;
    vk::VkFence                         one_time_fence  = nullptr;
    bool                                one_time_pending = false;
    vk::VkSwapchainKHR                  swapchain       = nullptr;
    vk::VkFormat                        output_fmt      = vk::VK_FORMAT_B8G8R8A8_UNORM;
    bool                                output_bgra     = true;
    std::vector<vk::VkImage>            swapchain_images;
    std::vector<vk::VkImageView>        swapchain_views;
    std::vector<vk::VkFramebuffer>      swapchain_fbs;
    std::vector<vk::VkSemaphore>        render_finished_sems;
    vk::VkRenderPass                    present_render_pass = nullptr;
    vk::VkRenderPass                    capture_render_pass = nullptr;

    uint32_t composite_w = 0u;
    uint32_t composite_h = 0u;
    // Offscreen output for headless rendering or internal-resolution desktop FXAA.
    vk::VkImage                         composite_img  = nullptr;
    vk::VkDeviceMemory                  composite_mem  = nullptr;
    vk::VkImageView                     composite_view = nullptr;
    vk::VkFramebuffer                   composite_fb   = nullptr;

    // Offscreen EFB + Depth
    vk::VkFormat                        depth_fmt         = vk::VK_FORMAT_D32_SFLOAT;
    vk::VkFlags                         depth_aspect      = vk::VK_IMAGE_ASPECT_DEPTH_BIT;
    vk::VkRenderPass                    efb_render_pass   = nullptr;
    vk::VkFramebuffer                   efb_fb            = nullptr;
    vk::VkImage                         efb_msaa_img      = nullptr;
    vk::VkDeviceMemory                  efb_msaa_mem      = nullptr;
    vk::VkImageView                     efb_msaa_view     = nullptr;
    vk::VkImage                         efb_depth_img     = nullptr;
    vk::VkDeviceMemory                  efb_depth_mem     = nullptr;
    vk::VkImageView                     efb_depth_view    = nullptr;
    vk::VkImage                         efb_resolved_img  = nullptr;
    vk::VkDeviceMemory                  efb_resolved_mem  = nullptr;
    vk::VkImageView                     efb_resolved_view = nullptr;

    // Persistent host-visible readback staging buffer (avoids per-frame vkAllocateMemory/vkFreeMemory stalls)
    vk::VkBuffer                        readback_buf      = nullptr;
    vk::VkDeviceMemory                  readback_mem      = nullptr;
    void*                               readback_mapped   = nullptr;
    size_t                              readback_bytes    = 0u;

    // Deferred swapchain resize state (WM_SIZE only sets dirty flag; recreated safely while Idle)
    bool                                swapchain_dirty   = false;
    uint32_t                            pending_resize_w  = 0u;
    uint32_t                            pending_resize_h  = 0u;
    VjV11VulkanSyncGuard                sync_guard{};
    bool trace_wsi = false;
    uint32_t timed_presents = 0u;
    std::chrono::duration<double, std::milli> fence_time{}, acquire_time{}, present_time{};
    using Clock = std::chrono::steady_clock;
    std::ofstream present_trace;
    Clock::time_point present_trace_start{}, present_ended{};
    Clock::time_point trace_start() const { return trace_wsi ? Clock::now() : Clock::time_point{}; }
    bool                                device_lost = false;
    bool                                hardware_accelerated = false;
    bool                                logic_op_supported = false;

    // Persistent per-frame scratch buffers (eliminates hot-path heap allocations in render_frame)
    struct PreparedBatch {
        vk::VkPipeline      pipe = nullptr;
        vk::VkDescriptorSet desc = nullptr;
        uint32_t            ubo_dyn_off  = 0u;
        uint32_t            index_offset = 0u;
        uint32_t            index_count  = 0u;
        vk::VkViewport      vp{};
        vk::VkRect2D        sc{};
    };
    std::vector<PendingImageUpload>     scratch_pending_uploads;
    std::vector<GXVertex>               scratch_all_verts;
    std::vector<uint32_t>               scratch_all_indices;
    std::vector<FilmTile> film_tiles;
    std::vector<uint8_t> film_batches;
    std::vector<PreparedBatch>          scratch_prepared_batches;

    // Shaders, layouts, pools, pipelines
    vk::VkShaderModule                  sm_gx_vs   = nullptr;
    vk::VkShaderModule                  sm_gx_fs   = nullptr;
    vk::VkShaderModule                  sm_fxaa_vs = nullptr;
    vk::VkShaderModule                  sm_blit_fs = nullptr;
    vk::VkShaderModule                  sm_fxaa_fs = nullptr;

    vk::VkDescriptorSetLayout           gx_dsl         = nullptr;
    vk::VkPipelineLayout                gx_pl          = nullptr;
    vk::VkDescriptorSetLayout           fxaa_dsl       = nullptr;
    vk::VkPipelineLayout                fxaa_pl        = nullptr;
    vk::VkDescriptorPool                fxaa_desc_pool = nullptr;
    std::vector<DescriptorPool> gx_desc_pools;

    vk::VkPipeline                      gx_pipelines[3][3][3]{};
    std::unordered_map<uint64_t, vk::VkPipeline> gx_dyn_pipelines;
    vk::VkFlags                         cached_efb_samples = vk::VK_SAMPLE_COUNT_1_BIT;

    vk::VkPipeline get_or_create_gx_pipeline(uint32_t cull_idx, uint32_t depth_idx, const GXDrawBatch& batch) {
        const uint32_t ci = (cull_idx <= 2u) ? cull_idx : 0u;
        const uint32_t di = (depth_idx <= 2u) ? depth_idx : 0u;
        if (Win32VulkanHost::can_use_prebuilt_pipeline(batch)) {
            if (batch.blend_type == 0u) return gx_pipelines[ci][di][0];
            if (batch.blend_src == 4u && batch.blend_dst == 5u) return gx_pipelines[ci][di][1];
            if (batch.blend_src == 4u && batch.blend_dst == 1u) return gx_pipelines[ci][di][2];
        }
        const uint64_t pkey = Win32VulkanHost::make_pipeline_key(ci, di, batch);
        if (auto it = gx_dyn_pipelines.find(pkey); it != gx_dyn_pipelines.end()) {
            return it->second;
        }
        if (!device || !sm_gx_vs || !sm_gx_fs || !gx_pl || !efb_render_pass) {
            return vk::VkPipeline{};
        }

        vk::VkVertexInputBindingDescription vbd{0u, sizeof(GXVertex), vk::VK_VERTEX_INPUT_RATE_VERTEX};
        vk::VkVertexInputAttributeDescription vad[3] = {
            {0u, 0u, vk::VK_FORMAT_R32G32B32_SFLOAT,    0u},
            {2u, 0u, vk::VK_FORMAT_R32G32B32A32_SFLOAT, 24u},
            {3u, 0u, vk::VK_FORMAT_R32G32_SFLOAT,       40u}
        };
        vk::VkPipelineVertexInputStateCreateInfo vis{};
        vis.sType                           = vk::VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vis.vertexBindingDescriptionCount   = 1u;
        vis.pVertexBindingDescriptions      = &vbd;
        vis.vertexAttributeDescriptionCount = 3u;
        vis.pVertexAttributeDescriptions    = vad;

        vk::VkPipelineInputAssemblyStateCreateInfo ias{};
        ias.sType    = vk::VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
        ias.topology = vk::VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

        vk::VkPipelineViewportStateCreateInfo vps{};
        vps.sType         = vk::VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
        vps.viewportCount = 1u;
        vps.scissorCount  = 1u;

        vk::VkDynamicState dyn_states[2] = {vk::VK_DYNAMIC_STATE_VIEWPORT, vk::VK_DYNAMIC_STATE_SCISSOR};
        vk::VkPipelineDynamicStateCreateInfo dys{vk::VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0u, 2u, dyn_states};

        vk::VkPipelineShaderStageCreateInfo gx_stages[2]{};
        gx_stages[0] = {vk::VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0u, vk::VK_SHADER_STAGE_VERTEX_BIT, sm_gx_vs, "main", nullptr};
        gx_stages[1] = {vk::VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0u, vk::VK_SHADER_STAGE_FRAGMENT_BIT, sm_gx_fs, "main", nullptr};

        const bool cel_outline = Win32VulkanHost::is_cel_outline_pass(batch);
        const vk::VkFlags cull_modes[3] = {vk::VK_CULL_MODE_NONE, vk::VK_CULL_MODE_FRONT_BIT, vk::VK_CULL_MODE_BACK_BIT};
        vk::VkPipelineRasterizationStateCreateInfo rs{};
        rs.sType                   = vk::VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rs.polygonMode             = vk::VK_POLYGON_MODE_FILL;
        rs.cullMode                = cull_modes[ci];
        rs.frontFace               = vk::VK_FRONT_FACE_COUNTER_CLOCKWISE; // Live-verified GVFJ08 CCW front face (m1d_f11.bmp)
        rs.depthBiasEnable         = cel_outline ? vk::VK_TRUE : vk::VK_FALSE;
        rs.depthBiasConstantFactor = cel_outline ? Win32VulkanHost::cel_outline_depth_bias_constant() : 0.0f;
        rs.depthBiasClamp          = 0.0f;
        rs.depthBiasSlopeFactor    = cel_outline ? Win32VulkanHost::cel_outline_depth_bias_slope() : 0.0f;
        rs.lineWidth               = 1.0f;

        vk::VkPipelineMultisampleStateCreateInfo ms{};
        ms.sType                = vk::VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        ms.rasterizationSamples = cached_efb_samples;

        using VkCompareOpT = decltype(vk::VkPipelineDepthStencilStateCreateInfo::depthCompareOp);
        vk::VkPipelineDepthStencilStateCreateInfo ds{};
        ds.sType            = vk::VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        ds.depthTestEnable  = (di > 0u) ? vk::VK_TRUE : vk::VK_FALSE;
        ds.depthWriteEnable = (di == 2u) ? vk::VK_TRUE : vk::VK_FALSE;
        ds.depthCompareOp   = static_cast<VkCompareOpT>(
            batch.z_enable ? Win32VulkanHost::gx_zfunc_to_vk_compare_op(batch.z_func)
                           : static_cast<uint32_t>(vk::VK_COMPARE_OP_LESS_OR_EQUAL));

        vk::VkPipelineColorBlendAttachmentState cba{};
        cba.colorWriteMask = (batch.color_update ? 0x7u : 0u) | (batch.alpha_update ? 0x8u : 0u);
        const bool use_logic_op = logic_op_supported && gx_uses_logic_op(batch);
        if (use_logic_op) {
            cba.blendEnable = vk::VK_FALSE;
        } else if (batch.blend_subtract) {
            cba.blendEnable         = vk::VK_TRUE;
            cba.srcColorBlendFactor = static_cast<VkBlendFactorT>(1u); // ONE
            cba.dstColorBlendFactor = static_cast<VkBlendFactorT>(1u); // ONE
            cba.colorBlendOp        = static_cast<VkBlendOpT>(2u);     // VK_BLEND_OP_REVERSE_SUBTRACT
            cba.srcAlphaBlendFactor = static_cast<VkBlendFactorT>(1u);
            cba.dstAlphaBlendFactor = static_cast<VkBlendFactorT>(1u);
            cba.alphaBlendOp        = static_cast<VkBlendOpT>(2u);
        } else if (batch.blend_type != 0u) {
            cba.blendEnable         = vk::VK_TRUE;
            cba.srcColorBlendFactor = gx_blend_to_vk_color(batch.blend_src, true);
            cba.dstColorBlendFactor = gx_blend_to_vk_color(batch.blend_dst, false);
            cba.colorBlendOp        = static_cast<VkBlendOpT>(0u);     // VK_BLEND_OP_ADD
            cba.srcAlphaBlendFactor = gx_blend_to_vk_alpha(batch.blend_src, true);
            cba.dstAlphaBlendFactor = gx_blend_to_vk_alpha(batch.blend_dst, false);
            cba.alphaBlendOp        = static_cast<VkBlendOpT>(0u);
        } else if (batch.blend_logic_en) {
            const uint32_t lop = batch.blend_logic_op & 0xFu;
            if (lop == 0u) { // GX_LO_CLEAR
                cba.blendEnable         = vk::VK_TRUE;
                cba.srcColorBlendFactor = static_cast<VkBlendFactorT>(0u);
                cba.dstColorBlendFactor = static_cast<VkBlendFactorT>(0u);
                cba.colorBlendOp        = static_cast<VkBlendOpT>(0u);
                cba.srcAlphaBlendFactor = static_cast<VkBlendFactorT>(0u);
                cba.dstAlphaBlendFactor = static_cast<VkBlendFactorT>(0u);
                cba.alphaBlendOp        = static_cast<VkBlendOpT>(0u);
            } else if (lop == 5u) { // GX_LO_NOOP
                cba.blendEnable         = vk::VK_TRUE;
                cba.srcColorBlendFactor = static_cast<VkBlendFactorT>(0u);
                cba.dstColorBlendFactor = static_cast<VkBlendFactorT>(1u);
                cba.colorBlendOp        = static_cast<VkBlendOpT>(0u);
                cba.srcAlphaBlendFactor = static_cast<VkBlendFactorT>(0u);
                cba.dstAlphaBlendFactor = static_cast<VkBlendFactorT>(1u);
                cba.alphaBlendOp        = static_cast<VkBlendOpT>(0u);
            } else if (lop == 10u) { // GX_LO_INV
                cba.blendEnable         = vk::VK_TRUE;
                cba.srcColorBlendFactor = static_cast<VkBlendFactorT>(5u); // ONE_MINUS_DST_COLOR
                cba.dstColorBlendFactor = static_cast<VkBlendFactorT>(0u);
                cba.colorBlendOp        = static_cast<VkBlendOpT>(0u);
                cba.srcAlphaBlendFactor = static_cast<VkBlendFactorT>(9u); // ONE_MINUS_DST_ALPHA
                cba.dstAlphaBlendFactor = static_cast<VkBlendFactorT>(0u);
                cba.alphaBlendOp        = static_cast<VkBlendOpT>(0u);
            } else {
                cba.blendEnable = vk::VK_FALSE;
            }
        } else {
            cba.blendEnable = vk::VK_FALSE;
        }

        vk::VkPipelineColorBlendStateCreateInfo cb{};
        cb.sType           = vk::VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        cb.logicOpEnable   = use_logic_op ? vk::VK_TRUE : vk::VK_FALSE;
        cb.logicOp         = batch.blend_logic_op & 15u;
        cb.attachmentCount = 1u;
        cb.pAttachments    = &cba;

        vk::VkGraphicsPipelineCreateInfo gpci{};
        gpci.sType               = vk::VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        gpci.stageCount          = 2u;
        gpci.pStages             = gx_stages;
        gpci.pVertexInputState   = &vis;
        gpci.pInputAssemblyState = &ias;
        gpci.pViewportState      = &vps;
        gpci.pRasterizationState = &rs;
        gpci.pMultisampleState   = &ms;
        gpci.pDepthStencilState  = &ds;
        gpci.pColorBlendState    = &cb;
        gpci.pDynamicState       = &dys;
        gpci.layout              = gx_pl;
        gpci.renderPass          = efb_render_pass;

        vk::VkPipeline pipe = nullptr;
        if (vk.vkCreateGraphicsPipelines(device, nullptr, 1u, &gpci, nullptr, &pipe) != vk::VK_SUCCESS || !pipe) {
            return nullptr;
        }
        gx_dyn_pipelines[pkey] = pipe;
        return pipe;
    }
    vk::VkPipeline                      overlay_pipeline = nullptr;
    vk::VkPipeline                      fxaa_pipeline    = nullptr;
    vk::VkPipeline                      blit_pipeline    = nullptr;


    vk::VkSampler                       samplers[9]{};
    vk::VkSampler                       sampler_linear_clamp = nullptr;
    CachedTexture                       default_white_tex{};
    uint32_t                            pending_xfb_w = 0u;
    uint32_t                            pending_xfb_h = 0u;
    bool                                pending_xfb_display_as_43 = true;
    bool                                has_pending_xfb = false;

    std::unordered_map<uint64_t, CachedTexture>        tex_cache;
    std::unordered_map<uint64_t, uint32_t>             tex_cache_vaddr;
    std::unordered_map<uint32_t, CachedTexture>        efb_copy_gpu_cache;
    size_t                                             tex_cache_bytes = 0u;
    std::unordered_map<std::string, CachedTexture>     text_cache;
    uint64_t cache_frame_tick = 1u;
    uint64_t texture_use_tick = 0u;
    uint64_t descriptor_use_tick = 0u;
    bool logged_feedback = false;
    uint64_t texture_hits = 0u;
    uint64_t texture_misses = 0u;

    std::array<FrameSlot, kSubmissionSlots> frames{};
    uint32_t                            copy_cursor = 0u;
    uint32_t                            frame_cursor           = 0u;
    uint32_t                            last_submitted_slot    = 0u;
    uint32_t                            active_swapchain_image = 0u;
    bool                                frame_submitted        = false;
    bool                                has_ever_submitted     = false;
    bool                                has_efb_submission      = false;
    std::vector<OvDrawItem>             scratch_ov_items;
    FrameSlot pending_retirement;

    uint32_t find_memory_type(uint32_t type_bits, vk::VkFlags required_props) const noexcept {
        for (uint32_t i = 0u; i < mem_props.memoryTypeCount; ++i) {
            if ((type_bits & (1u << i)) != 0u &&
                (mem_props.memoryTypes[i].propertyFlags & required_props) == required_props) {
                return i;
            }
        }
        return ~0u;
    }

    bool create_buffer(size_t size, vk::VkFlags usage, vk::VkFlags required_mem,
                       vk::VkBuffer& out_buf, vk::VkDeviceMemory& out_mem) {
        vk::VkBufferCreateInfo bci{};
        bci.sType       = vk::VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bci.size        = size;
        bci.usage       = usage;
        bci.sharingMode = vk::VK_SHARING_MODE_EXCLUSIVE;
        if (vk.vkCreateBuffer(device, &bci, nullptr, &out_buf) != vk::VK_SUCCESS || !out_buf) return false;

        vk::VkMemoryRequirements req{};
        vk.vkGetBufferMemoryRequirements(device, out_buf, &req);
        const uint32_t mem_idx = find_memory_type(req.memoryTypeBits, required_mem);
        if (mem_idx == ~0u) {
            vk.vkDestroyBuffer(device, out_buf, nullptr);
            out_buf = nullptr;
            return false;
        }
        vk::VkMemoryAllocateInfo mai{};
        mai.sType           = vk::VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize  = req.size;
        mai.memoryTypeIndex = mem_idx;
        if (vk.vkAllocateMemory(device, &mai, nullptr, &out_mem) != vk::VK_SUCCESS || !out_mem) {
            vk.vkDestroyBuffer(device, out_buf, nullptr);
            out_buf = nullptr;
            return false;
        }
        if (vk.vkBindBufferMemory(device, out_buf, out_mem, 0u) != vk::VK_SUCCESS) {
            vk.vkDestroyBuffer(device, out_buf, nullptr);
            vk.vkFreeMemory(device, out_mem, nullptr);
            out_buf = nullptr;
            out_mem = nullptr;
            return false;
        }
        return true;
    }

    void destroy_buffer(vk::VkBuffer& buf, vk::VkDeviceMemory& mem, void** mapped = nullptr) {
        if (mapped && *mapped && mem) {
            vk.vkUnmapMemory(device, mem);
            *mapped = nullptr;
        }
        if (buf) { vk.vkDestroyBuffer(device, buf, nullptr); buf = nullptr; }
        if (mem) { vk.vkFreeMemory(device, mem, nullptr); mem = nullptr; }
    }

    bool create_image_2d(uint32_t w, uint32_t h, vk::VkFormat fmt, vk::VkFlags samples,
                         vk::VkFlags usage, vk::VkFlags mem_flags,
                         vk::VkImage& out_img, vk::VkDeviceMemory& out_mem) {
        vk::VkImageCreateInfo ici{};
        ici.sType         = vk::VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.imageType     = vk::VK_IMAGE_TYPE_2D;
        ici.format        = fmt;
        ici.extent        = {w, h, 1u};
        ici.mipLevels     = 1u;
        ici.arrayLayers   = 1u;
        ici.samples       = samples;
        ici.tiling        = vk::VK_IMAGE_TILING_OPTIMAL;
        ici.usage         = usage;
        ici.sharingMode   = vk::VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = vk::VK_IMAGE_LAYOUT_UNDEFINED;
        if (vk.vkCreateImage(device, &ici, nullptr, &out_img) != vk::VK_SUCCESS || !out_img) return false;

        vk::VkMemoryRequirements req{};
        vk.vkGetImageMemoryRequirements(device, out_img, &req);
        const uint32_t mem_idx = find_memory_type(req.memoryTypeBits, mem_flags);
        if (mem_idx == ~0u) {
            vk.vkDestroyImage(device, out_img, nullptr);
            out_img = nullptr;
            return false;
        }
        vk::VkMemoryAllocateInfo mai{};
        mai.sType           = vk::VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize  = req.size;
        mai.memoryTypeIndex = mem_idx;
        if (vk.vkAllocateMemory(device, &mai, nullptr, &out_mem) != vk::VK_SUCCESS || !out_mem) {
            vk.vkDestroyImage(device, out_img, nullptr);
            out_img = nullptr;
            return false;
        }
        if (vk.vkBindImageMemory(device, out_img, out_mem, 0u) != vk::VK_SUCCESS) {
            vk.vkDestroyImage(device, out_img, nullptr);
            vk.vkFreeMemory(device, out_mem, nullptr);
            out_img = nullptr;
            out_mem = nullptr;
            return false;
        }
        return true;
    }

    vk::VkImageView create_image_view_2d(vk::VkImage img, vk::VkFormat fmt, vk::VkFlags aspect) {
        vk::VkImageViewCreateInfo ivci{};
        ivci.sType                           = vk::VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image                           = img;
        ivci.viewType                        = vk::VK_IMAGE_VIEW_TYPE_2D;
        ivci.format                          = fmt;
        ivci.subresourceRange.aspectMask     = aspect;
        ivci.subresourceRange.baseMipLevel   = 0u;
        ivci.subresourceRange.levelCount     = 1u;
        ivci.subresourceRange.baseArrayLayer = 0u;
        ivci.subresourceRange.layerCount     = 1u;
        vk::VkImageView view = nullptr;
        if (vk.vkCreateImageView(device, &ivci, nullptr, &view) != vk::VK_SUCCESS) return nullptr;
        return view;
    }

    void destroy_image(vk::VkImage& img, vk::VkDeviceMemory& mem, vk::VkImageView& view) {
        if (view) { vk.vkDestroyImageView(device, view, nullptr); view = nullptr; }
        if (img)  { vk.vkDestroyImage(device, img, nullptr); img = nullptr; }
        if (mem)  { vk.vkFreeMemory(device, mem, nullptr); mem = nullptr; }
    }

    void cmd_barrier_image(vk::VkCommandBuffer cmd, vk::VkImage img, vk::VkFlags aspect,
                           vk::VkImageLayout old_layout, vk::VkImageLayout new_layout,
                           vk::VkFlags src_access, vk::VkFlags dst_access,
                           vk::VkFlags src_stage, vk::VkFlags dst_stage) {
        vk::VkImageMemoryBarrier imb{};
        imb.sType                           = vk::VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        imb.srcAccessMask                   = src_access;
        imb.dstAccessMask                   = dst_access;
        imb.oldLayout                       = old_layout;
        imb.newLayout                       = new_layout;
        imb.srcQueueFamilyIndex             = vk::VK_QUEUE_FAMILY_IGNORED;
        imb.dstQueueFamilyIndex             = vk::VK_QUEUE_FAMILY_IGNORED;
        imb.image                           = img;
        imb.subresourceRange.aspectMask     = aspect;
        imb.subresourceRange.levelCount     = 1u;
        imb.subresourceRange.layerCount     = 1u;
        vk.vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0u, 0u, nullptr, 0u, nullptr, 1u, &imb);
    }

    bool wait_for_one_time_commands() {
        if (!one_time_pending) return true;
        const auto result = vk.vkWaitForFences(device, 1u, &one_time_fence, vk::VK_TRUE,
                                               sync_guard.config().fence_timeout_ns);
        if (result != vk::VK_SUCCESS) {
            device_lost = static_cast<int>(result) == -4;
            return false;
        }
        one_time_pending = false;
        return true;
    }

    template <typename Fn>
    bool submit_one_time_commands(Fn&& record_fn) {
        if (!wait_for_one_time_commands() || vk.vkResetCommandBuffer(one_time_cmd, 0u) != vk::VK_SUCCESS) return false;
        vk::VkCommandBufferBeginInfo begin{vk::VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                           vk::VK_COMMAND_BUFFER_USAGE_ONE_TIME_BIT, nullptr};
        if (vk.vkBeginCommandBuffer(one_time_cmd, &begin) != vk::VK_SUCCESS) return false;
        record_fn(one_time_cmd);
        if (vk.vkEndCommandBuffer(one_time_cmd) != vk::VK_SUCCESS ||
            vk.vkResetFences(device, 1u, &one_time_fence) != vk::VK_SUCCESS) return false;
        vk::VkSubmitInfo submit{};
        submit.sType = vk::VK_STRUCTURE_TYPE_SUBMIT_INFO;
        submit.commandBufferCount = 1u;
        submit.pCommandBuffers = &one_time_cmd;
        const auto result = vk.vkQueueSubmit(graphics_queue, 1u, &submit, one_time_fence);
        if (result != vk::VK_SUCCESS) {
            device_lost = static_cast<int>(result) == -4;
            return false;
        }
        one_time_pending = true;
        return wait_for_one_time_commands();
    }

    bool create_mapped_stream(size_t bytes, vk::VkFlags usage, UploadBlock& out) {
        UploadBlock block{};
        if (!create_buffer(bytes, usage, vk::VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                        vk::VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, block.buffer, block.memory)) return false;
        if (vk.vkMapMemory(device, block.memory, 0u, vk::VK_WHOLE_SIZE, 0u, &block.mapped) != vk::VK_SUCCESS) {
            destroy_buffer(block.buffer, block.memory);
            return false;
        }
        block.capacity = bytes;
        out = block;
        return true;
    }

    bool queue_rgba8_upload(uint32_t w, uint32_t h, const uint8_t* rgba,
                            CachedTexture& out, std::vector<PendingImageUpload>& pending, FrameSlot& slot) {
        const size_t bytes = static_cast<size_t>(w) * h * 4u;
        if (out.img) {
            const auto staged = std::find_if(pending.begin(), pending.end(),
                [&](const PendingImageUpload& upload) { return upload.img == out.img; });
            if (staged != pending.end()) {
                const auto block = std::find_if(slot.uploads.begin(), slot.uploads.end(),
                    [&](const UploadBlock& upload) { return upload.buffer == staged->staging_buf; });
                if (block == slot.uploads.end()) return false;
                std::memcpy(static_cast<uint8_t*>(block->mapped) + staged->offset, rgba, bytes);
                return true;
            }
        }
        auto block = std::find_if(slot.uploads.begin(), slot.uploads.end(),
            [bytes](const UploadBlock& upload) { return bytes <= upload.capacity - upload.used; });
        if (block == slot.uploads.end()) {
            UploadBlock new_block{};
            const size_t previous = slot.uploads.empty() ? 0u : slot.uploads.back().capacity;
            const size_t capacity = grown_stream_capacity(bytes, previous, 1024u * 1024u, (std::max<size_t>)(bytes, 32u * 1024u * 1024u));
            if (!create_mapped_stream(capacity, vk::VK_BUFFER_USAGE_TRANSFER_SRC_BIT, new_block)) return false;
            slot.uploads.push_back(new_block);
            block = std::prev(slot.uploads.end());
        }

        if (!out.img) {
            if (!create_image_2d(w, h, vk::VK_FORMAT_R8G8B8A8_UNORM, vk::VK_SAMPLE_COUNT_1_BIT,
                                 vk::VK_IMAGE_USAGE_TRANSFER_DST_BIT | vk::VK_IMAGE_USAGE_SAMPLED_BIT,
                                 vk::VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.img, out.mem)) return false;
            out.view = create_image_view_2d(out.img, vk::VK_FORMAT_R8G8B8A8_UNORM, vk::VK_IMAGE_ASPECT_COLOR_BIT);
            if (!out.view) {
                destroy_image(out.img, out.mem, out.view);
                return false;
            }
            out.w = w;
            out.h = h;
            out.byte_size = bytes;
        }
        out.last_used_frame = cache_frame_tick;
        std::memcpy(static_cast<uint8_t*>(block->mapped) + block->used, rgba, bytes);
        pending.push_back({out.img, block->buffer, block->used, w, h});
        block->used += bytes;
        return true;
    }

    void record_pending_uploads(vk::VkCommandBuffer cmd, const std::vector<PendingImageUpload>& pending) {
        for (const auto& up : pending) {
            cmd_barrier_image(cmd, up.img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                              vk::VK_IMAGE_LAYOUT_UNDEFINED, vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                              0u, vk::VK_ACCESS_TRANSFER_WRITE_BIT,
                              vk::VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, vk::VK_PIPELINE_STAGE_TRANSFER_BIT);
            vk::VkBufferImageCopy region{};
            region.bufferOffset = up.offset;
            region.imageSubresource.aspectMask = vk::VK_IMAGE_ASPECT_COLOR_BIT;
            region.imageSubresource.layerCount = 1u;
            region.imageExtent                 = {up.w, up.h, 1u};
            vk.vkCmdCopyBufferToImage(cmd, up.staging_buf, up.img, vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1u, &region);
            cmd_barrier_image(cmd, up.img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                              vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                              vk::VK_ACCESS_TRANSFER_WRITE_BIT, vk::VK_ACCESS_SHADER_READ_BIT,
                              vk::VK_PIPELINE_STAGE_TRANSFER_BIT, vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        }
    }

    void free_descriptor(const CachedDescriptor& desc) {
        if (vk.vkFreeDescriptorSets(device, desc.pool, 1u, &desc.set) != vk::VK_SUCCESS) return;
        for (auto& pool : gx_desc_pools) {
            if (pool.handle != desc.pool) continue;
            --pool.used;
            break;
        }
    }

    void reclaim_completed_frame(FrameSlot& slot) {
        for (auto& block : slot.uploads) block.used = 0u;
        for (const auto& desc : slot.retired_descriptors) free_descriptor(desc);
        slot.retired_descriptors.clear();
        for (auto& tex : slot.retired_textures) destroy_image(tex.img, tex.mem, tex.view);
        slot.retired_textures.clear();
    }

    bool ensure_mapped_buffer(vk::VkBuffer& buffer, vk::VkDeviceMemory& memory, void*& mapped, size_t& capacity,
                              size_t required, size_t initial, size_t limit, vk::VkFlags usage) {
        if (required > limit) return false;
        if (mapped && required <= capacity) return true;
        UploadBlock replacement{};
        if (!create_mapped_stream(grown_stream_capacity(required, capacity, initial, limit), usage, replacement)) return false;
        destroy_buffer(buffer, memory, &mapped);
        buffer = replacement.buffer;
        memory = replacement.memory;
        mapped = replacement.mapped;
        capacity = replacement.capacity;
        return true;
    }

    bool prepare_slot(uint32_t fi) {
        auto& slot = frames[fi];
        if (slot.fence_pending) {
            auto result = vk.vkGetFenceStatus(device, slot.in_flight_fence);
            if (result == vk::VK_NOT_READY) {
                const auto start = trace_start();
                result = vk.vkWaitForFences(device, 1u, &slot.in_flight_fence, vk::VK_TRUE,
                                            sync_guard.config().fence_timeout_ns);
                if (trace_wsi) fence_time += Clock::now() - start;
            }
            if (result != vk::VK_SUCCESS) {
                device_lost = static_cast<int>(result) == -4;
                sync_guard.on_fence_timeout();
                return false;
            }
            if (fi < kMaxFramesInFlight) sync_guard.on_fence_signaled(fi);
            reclaim_completed_frame(slot);
            trim_descriptors(slot);
            slot.fence_pending = false;
        }
        return true;
    }

    bool ensure_scene_buffer(FrameSlot& slot, size_t slots) {
        if (slots * kGxUboStride <= slot.scene.capacity) return true;
        // Only this fenced frame slot refers to its uniform buffer.
        for (const auto& [key, desc] : slot.descriptors) free_descriptor(desc);
        slot.descriptors.clear();
        return ensure_mapped_buffer(slot.scene.buffer, slot.scene.memory, slot.scene.mapped, slot.scene.capacity,
                                    slots * kGxUboStride, 64u * kGxUboStride,
                                    kMaxGxUboSlotsPerFrame * kGxUboStride, vk::VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    }

    bool ensure_frame_dyn_buffers(FrameSlot& slot, size_t vb_bytes, size_t ib_bytes) {
        return ensure_mapped_buffer(slot.dyn_vb, slot.dyn_vb_mem, slot.dyn_vb_mapped, slot.dyn_vb_bytes,
                                    vb_bytes, 65536u * sizeof(GXVertex),
                                    kHostMaxDynamicVertices * sizeof(GXVertex), vk::VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) &&
               ensure_mapped_buffer(slot.dyn_ib, slot.dyn_ib_mem, slot.dyn_ib_mapped, slot.dyn_ib_bytes,
                                    ib_bytes, 196608u * sizeof(uint32_t),
                                    kHostMaxDynamicIndices * sizeof(uint32_t), vk::VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    }

    vk::VkDescriptorPool add_gx_desc_pool() {
        if (!sync_guard.check_descriptor_pool_growth(static_cast<uint32_t>(gx_desc_pools.size() + 1u))) return nullptr;
        vk::VkDescriptorPoolSize sizes[2]{};
        sizes[0].type            = vk::VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        sizes[0].descriptorCount = kDescPoolChunkSets;
        sizes[1].type            = vk::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        sizes[1].descriptorCount = kDescPoolChunkSets * 2u;
        vk::VkDescriptorPoolCreateInfo dpci{};
        dpci.sType         = vk::VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        dpci.flags = vk::VK_DESCRIPTOR_POOL_CREATE_FREE_SET_BIT;
        dpci.maxSets       = kDescPoolChunkSets;
        dpci.poolSizeCount = 2u;
        dpci.pPoolSizes    = sizes;
        vk::VkDescriptorPool pool = nullptr;
        if (vk.vkCreateDescriptorPool(device, &dpci, nullptr, &pool) != vk::VK_SUCCESS || !pool) return nullptr;
        gx_desc_pools.push_back({pool, 0u});
        return pool;
    }

    vk::VkDescriptorSet get_or_alloc_gx_desc_set(FrameSlot& slot, vk::VkImageView view0, vk::VkSampler samp0,
                                                 vk::VkImageView view1, vk::VkSampler samp1,
                                                 uint32_t samp0_idx, uint32_t samp1_idx) {
        TexDescKey key{reinterpret_cast<uint64_t>(view0), reinterpret_cast<uint64_t>(view1), samp0_idx, samp1_idx};
        if (auto it = slot.descriptors.find(key); it != slot.descriptors.end()) {
            it->second.last_use = ++descriptor_use_tick;
            return it->second.set;
        }

        vk::VkDescriptorSetAllocateInfo dsai{};
        dsai.sType = vk::VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        dsai.descriptorSetCount = 1u;
        dsai.pSetLayouts = &gx_dsl;
        vk::VkDescriptorSet ds = nullptr;
        bool allocated = false;
        for (auto& pool : gx_desc_pools) {
            if (pool.used >= kDescPoolChunkSets) continue;
            dsai.descriptorPool = pool.handle;
            if (vk.vkAllocateDescriptorSets(device, &dsai, &ds) != vk::VK_SUCCESS) continue;
            ++pool.used;
            allocated = true;
            break;
        }
        if (!allocated) {
            dsai.descriptorPool = add_gx_desc_pool();
            if (!dsai.descriptorPool || vk.vkAllocateDescriptorSets(device, &dsai, &ds) != vk::VK_SUCCESS) return nullptr;
            ++gx_desc_pools.back().used;
        }

        vk::VkDescriptorBufferInfo ubo_info{slot.scene.buffer, 0u, sizeof(GXSceneConstantsCPU)};
        vk::VkDescriptorImageInfo  img0{samp0, view0, vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        vk::VkDescriptorImageInfo  img1{samp1, view1, vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};

        vk::VkWriteDescriptorSet writes[3]{};
        writes[0].sType           = vk::VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet          = ds;
        writes[0].dstBinding      = 0u;
        writes[0].descriptorCount = 1u;
        writes[0].descriptorType  = vk::VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        writes[0].pBufferInfo     = &ubo_info;

        writes[1].sType           = vk::VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet          = ds;
        writes[1].dstBinding      = 1u;
        writes[1].descriptorCount = 1u;
        writes[1].descriptorType  = vk::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo      = &img0;

        writes[2].sType           = vk::VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[2].dstSet          = ds;
        writes[2].dstBinding      = 2u;
        writes[2].descriptorCount = 1u;
        writes[2].descriptorType  = vk::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[2].pImageInfo      = &img1;

        vk.vkUpdateDescriptorSets(device, 3u, writes, 0u, nullptr);
        slot.descriptors.emplace(key, CachedDescriptor{ds, dsai.descriptorPool, ++descriptor_use_tick});
        return ds;
    }

    void trim_descriptors(FrameSlot& slot) {
        // This slot is no longer in flight, so unused entries can be freed immediately.
        if (slot.descriptors.size() <= kMaxCachedDescSets / kSubmissionSlots) return;
        using Iterator = decltype(slot.descriptors)::iterator;
        std::vector<Iterator> ordered;
        ordered.reserve(slot.descriptors.size());
        for (auto it = slot.descriptors.begin(); it != slot.descriptors.end(); ++it) ordered.push_back(it);
        std::sort(ordered.begin(), ordered.end(), [](Iterator lhs, Iterator rhs) {
            return lhs->second.last_use < rhs->second.last_use;
        });
        const size_t evict_count = ordered.size() - kMaxCachedDescSets / kSubmissionSlots;
        for (size_t i = 0; i < evict_count; ++i) {
            free_descriptor(ordered[i]->second);
            slot.descriptors.erase(ordered[i]);
        }
    }

    void erase_desc_cache_for_view(vk::VkImageView view, FrameSlot& retire_slot) {
        if (!view) return;
        const uint64_t v = reinterpret_cast<uint64_t>(view);
        for (auto& slot : frames) {
            for (auto it = slot.descriptors.begin(); it != slot.descriptors.end(); ) {
                if (it->first.view0 == v || it->first.view1 == v) {
                    retire_slot.retired_descriptors.push_back(it->second);
                    it = slot.descriptors.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }

    vk::VkImageView get_or_create_gc_texture(const GXBoundTexture& tex, const GXTlutSlot& tlut,
                                             const TextureDecodeFn& decode_fn,
                                             std::vector<PendingImageUpload>& pending, FrameSlot& slot, bool& bound_copy) {
        if (tex.width == 0u || tex.height == 0u) return default_white_tex.view;
        if (tex.data_vaddr != 0u) {
            if (auto efb_it = efb_copy_gpu_cache.find(tex.data_vaddr);
                efb_it != efb_copy_gpu_cache.end() && efb_it->second.copy_ready &&
                efb_it->second.guest_width == tex.width && efb_it->second.guest_height == tex.height &&
                efb_it->second.guest_format == tex.format) {
                bound_copy = true;
                ++texture_hits;
                efb_it->second.last_used_frame = ++texture_use_tick;
                return efb_it->second.view;
            }
        }
        const uint64_t key = compute_texture_cache_key(tex, tlut);
        if (auto it = tex_cache.find(key); it != tex_cache.end()) {
            ++texture_hits;
            it->second.last_used_frame = ++texture_use_tick;
            return it->second.view;
        }
        ++texture_misses;
        const size_t expected = static_cast<size_t>(tex.width) * tex.height * 4u;
        if (expected > kGpuTextureCacheBudgetBytes) return default_white_tex.view;
        if (!decode_fn) return default_white_tex.view;
        const std::vector<uint8_t> rgba = decode_fn(tex, tlut);
        if (rgba.size() < expected) return default_white_tex.view;

        while (tex_cache.size() >= kMaxGpuCachedTextures || tex_cache_bytes + expected > kGpuTextureCacheBudgetBytes) {
            if (tex_cache.empty()) break;
            auto oldest = tex_cache.begin();
            for (auto it = tex_cache.begin(); it != tex_cache.end(); ++it) {
                if (it->second.last_used_frame < oldest->second.last_used_frame) oldest = it;
            }
            erase_desc_cache_for_view(oldest->second.view, slot);
            tex_cache_bytes -= (std::min)(tex_cache_bytes, oldest->second.byte_size);
            slot.retired_textures.push_back(oldest->second);
            tex_cache_vaddr.erase(oldest->first);
            tex_cache.erase(oldest);
        }

        CachedTexture ct{};
        if (!queue_rgba8_upload(tex.width, tex.height, rgba.data(), ct, pending, slot)) {
            return default_white_tex.view;
        }
        ct.last_used_frame = ++texture_use_tick;
        tex_cache_bytes += ct.byte_size;
        tex_cache[key] = ct;
        if (tex.data_vaddr != 0u) {
            tex_cache_vaddr[key] = tex.data_vaddr;
        }
        return ct.view;
    }

    vk::VkImageView get_or_create_text_texture(const std::string& utf8_text, int& out_w, int& out_h,
                                               std::vector<PendingImageUpload>& pending, FrameSlot& slot) {
        if (auto it = text_cache.find(utf8_text); it != text_cache.end()) {
            it->second.last_used_frame = cache_frame_tick;
            out_w = static_cast<int>(it->second.w);
            out_h = static_cast<int>(it->second.h);
            return it->second.view;
        }
        l10n::ComicTextStyle style{};
        style.bake_fill_color = false;
        l10n::RasterizedText bmp{};
        if (!l10n::rasterize_utf8_text_rgba8(utf8_text, style, bmp) || bmp.width <= 0 || bmp.height <= 0) {
            return nullptr;
        }
        if (text_cache.size() >= kMaxGpuCachedTexts) {
            auto oldest = text_cache.begin();
            for (auto it = text_cache.begin(); it != text_cache.end(); ++it) {
                if (it->second.last_used_frame < oldest->second.last_used_frame) oldest = it;
            }
            erase_desc_cache_for_view(oldest->second.view, slot);
            slot.retired_textures.push_back(oldest->second);
            text_cache.erase(oldest);
        }
        CachedTexture ct{};
        if (!queue_rgba8_upload(static_cast<uint32_t>(bmp.width), static_cast<uint32_t>(bmp.height),
                                bmp.rgba8.data(), ct, pending, slot)) {
            return nullptr;
        }
        text_cache[utf8_text] = ct;
        out_w = bmp.width;
        out_h = bmp.height;
        return ct.view;
    }
};

Win32VulkanHost::Win32VulkanHost(RuntimeConfig& cfg) : cfg_(cfg) {}

Win32VulkanHost::~Win32VulkanHost() {
    shutdown();
}

uint32_t Win32VulkanHost::make_blend_state_key(const GXDrawBatch& batch) noexcept {
    return make_gx_blend_key(batch);
}

uint64_t Win32VulkanHost::make_pipeline_key(uint32_t cull_idx, uint32_t depth_idx, const GXDrawBatch& batch) noexcept {
    const uint32_t ci = (cull_idx <= 2u) ? cull_idx : 0u;
    const uint32_t di = (depth_idx <= 2u) ? depth_idx : 0u;
    const uint32_t bkey = make_gx_blend_key(batch);
    const uint64_t cel_bit = is_cel_outline_pass(batch) ? (1ULL << 18u) : 0ULL;
    return (static_cast<uint64_t>(ci) << 24u) |
           (static_cast<uint64_t>(di) << 20u) |
           cel_bit |
           static_cast<uint64_t>(bkey);
}

bool Win32VulkanHost::can_use_prebuilt_pipeline(const GXDrawBatch& batch) noexcept {
    if (is_cel_outline_pass(batch)) {
        return false;
    }
    const bool default_zfunc = (!batch.z_enable || batch.z_func == 3u);
    if (!batch.color_update || !batch.alpha_update || !default_zfunc || batch.blend_subtract || batch.blend_logic_en) {
        return false;
    }
    if (batch.blend_type == 0u) return true;
    if (batch.blend_src == 4u && (batch.blend_dst == 5u || batch.blend_dst == 1u)) return true;
    return false;
}

Win32VulkanHost::VulkanBlendRoute Win32VulkanHost::classify_blend_route(const GXDrawBatch& batch) noexcept {
    if (batch.blend_subtract) {
        return VulkanBlendRoute::Subtract;
    }
    if (batch.blend_type != 0u) {
        if (batch.color_update && batch.alpha_update && !batch.blend_logic_en) {
            if (batch.blend_src == 4u && batch.blend_dst == 5u) return VulkanBlendRoute::AlphaStandard;
            if (batch.blend_src == 4u && batch.blend_dst == 1u) return VulkanBlendRoute::Additive;
        }
        return VulkanBlendRoute::CustomBlend;
    }
    if (batch.blend_logic_en) {
        const uint32_t lop = batch.blend_logic_op & 0xFu;
        if (lop == 0u)  return VulkanBlendRoute::LogicClear;
        if (lop == 5u)  return VulkanBlendRoute::LogicNoop;
        if (lop == 10u) return VulkanBlendRoute::LogicInv;
    }
    return VulkanBlendRoute::Opaque;
}

uint8_t Win32VulkanHost::compute_color_write_mask(const GXDrawBatch& batch) noexcept {
    return static_cast<uint8_t>(
        (batch.color_update ? 0x07u : 0x00u) |
        (batch.alpha_update ? 0x08u : 0x00u)
    );
}

uint32_t Win32VulkanHost::gx_zfunc_to_vk_compare_op(uint32_t z_func) noexcept {
    return z_func & 7u;
}

uint32_t Win32VulkanHost::gx_blend_factor_to_vk_color(uint32_t factor, bool is_src) noexcept {
    return static_cast<uint32_t>(gx_blend_to_vk_color(factor, is_src));
}

uint32_t Win32VulkanHost::gx_blend_factor_to_vk_alpha(uint32_t factor, bool is_src) noexcept {
    return static_cast<uint32_t>(gx_blend_to_vk_alpha(factor, is_src));
}

void Win32VulkanHost::pack_alpha_compare_constants(
    const GXAlphaCompareState& ac,
    uint32_t& out_enable,
    float& out_ref
) noexcept {
    pack_alpha_compare_ubo(ac, out_enable, out_ref);
}

bool Win32VulkanHost::is_cel_outline_pass(const GXDrawBatch& batch) noexcept {
    // Inverted-hull cel-shading outlines render 3D perspective geometry with GX_CULL_FRONT (1),
    // opaque or subtractive solid/passclr/tev_color ink shading (excluding alpha-blended VFX spheres).
    const bool solid_or_sub = (batch.blend_type == 0u) || batch.blend_subtract;
    return (batch.proj_type == 0u) &&
           (batch.cull_mode == 1u) &&
           batch.z_enable &&
           solid_or_sub &&
           (batch.tev_mode == 4u || batch.tev_mode == 7u || !batch.has_texture);
}

MaskedPillarboxViewport Win32VulkanHost::compute_surface_mask_viewport(
    PresentationSurfaceKind surface,
    AspectRatioMode mode,
    uint32_t target_w,
    uint32_t target_h
) noexcept {
    if (surface == PresentationSurfaceKind::PrerenderedFmvMovie ||
        surface == PresentationSurfaceKind::FixedAspectCard2D) {
        return compute_masked_4_3_viewport(target_w, target_h, kBase43AspectRatio);
    }
    MaskedPillarboxViewport out{};
    out.content_vp          = compute_output_viewport_rect(mode, target_w, target_h);
    out.has_pillarbox_masks = false;
    out.content_aspect      = ngc::resolve_target_aspect_ratio(mode);
    out.scissor[0]          = static_cast<uint32_t>((std::max)(0.0f, out.content_vp.x));
    out.scissor[1]          = static_cast<uint32_t>((std::max)(0.0f, out.content_vp.y));
    out.scissor[2]          = static_cast<uint32_t>((std::max)(1.0f, out.content_vp.width));
    out.scissor[3]          = static_cast<uint32_t>((std::max)(1.0f, out.content_vp.height));
    return out;
}

void Win32VulkanHost::register_efb_copy_target(uint32_t dest_vaddr) {
    if (dest_vaddr != 0u) {
        efb_copy_vaddrs_.insert(dest_vaddr);
    }
}

void Win32VulkanHost::invalidate_efb_copy_texture_cache(uint32_t dest_vaddr) {
    if (dest_vaddr != 0u) {
        efb_copy_vaddrs_.insert(dest_vaddr);
    }
    ++efb_copy_generation_;
    if (impl_ && impl_->device) {
        // Retire against the next successful submission, which orders after every earlier draw.
        auto& retire_slot = impl_->pending_retirement;
        for (auto it = impl_->efb_copy_gpu_cache.begin(); it != impl_->efb_copy_gpu_cache.end(); ) {
            if (!dest_vaddr || it->first == dest_vaddr) {
                impl_->erase_desc_cache_for_view(it->second.view, retire_slot);
                retire_slot.retired_textures.push_back(it->second);
                it = impl_->efb_copy_gpu_cache.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = impl_->tex_cache.begin(); it != impl_->tex_cache.end(); ) {
            const auto vit = impl_->tex_cache_vaddr.find(it->first);
            const uint32_t vaddr = (vit != impl_->tex_cache_vaddr.end()) ? vit->second : 0u;
            const bool match = (dest_vaddr != 0u)
                ? (vaddr == dest_vaddr)
                : (vaddr != 0u && efb_copy_vaddrs_.find(vaddr) != efb_copy_vaddrs_.end());
            if (match) {
                impl_->erase_desc_cache_for_view(it->second.view, retire_slot);
                impl_->tex_cache_bytes -= (std::min)(impl_->tex_cache_bytes, it->second.byte_size);
                retire_slot.retired_textures.push_back(it->second);
                if (vit != impl_->tex_cache_vaddr.end()) impl_->tex_cache_vaddr.erase(vit);
                it = impl_->tex_cache.erase(it);
                ++efb_copy_invalidations_;
            } else {
                ++it;
            }
        }
    } else if (dest_vaddr != 0u || !efb_copy_vaddrs_.empty()) {
        ++efb_copy_invalidations_;
    }
}

void Win32VulkanHost::shutdown() {
    if (impl_) {
#ifdef _WIN32
        finish_desktop_present();
        if (impl_->present_thread) {
            impl_->stop_present = true;
            SetEvent(impl_->present_request);
            WaitForSingleObject(impl_->present_thread, INFINITE);
            CloseHandle(impl_->present_thread);
        }
        if (impl_->present_request) CloseHandle(impl_->present_request);
        if (impl_->present_done) CloseHandle(impl_->present_done);
#endif
        if (impl_->device && impl_->vk.vkDeviceWaitIdle) {
            impl_->vk.vkDeviceWaitIdle(impl_->device);
        }
        destroy_offscreen_efb();
        destroy_swapchain_and_views();
        destroy_composite_target();

        if (impl_->device) {
            if (impl_->one_time_fence) impl_->vk.vkDestroyFence(impl_->device, impl_->one_time_fence, nullptr);
            impl_->reclaim_completed_frame(impl_->pending_retirement);
            for (auto& f : impl_->frames) {
                if (f.acquire_aborted && !impl_->device_lost) {
                    impl_->vk.vkWaitForFences(impl_->device, 1u, &f.acquire_fence, vk::VK_TRUE,
                                              impl_->sync_guard.config().fence_timeout_ns);
                }
                if (f.acquire_fence) impl_->vk.vkDestroyFence(impl_->device, f.acquire_fence, nullptr);
                impl_->reclaim_completed_frame(f);
                impl_->destroy_image(f.xfb.img, f.xfb.mem, f.xfb.view);
                impl_->destroy_buffer(f.scene.buffer, f.scene.memory, &f.scene.mapped);
                for (auto& block : f.uploads) impl_->destroy_buffer(block.buffer, block.memory, &block.mapped);
                impl_->destroy_buffer(f.dyn_vb, f.dyn_vb_mem, &f.dyn_vb_mapped);
                impl_->destroy_buffer(f.dyn_ib, f.dyn_ib_mem, &f.dyn_ib_mapped);
                impl_->destroy_buffer(f.fxaa_ubo, f.fxaa_ubo_mem, &f.fxaa_ubo_mapped);
                if (f.image_available_sem) impl_->vk.vkDestroySemaphore(impl_->device, f.image_available_sem, nullptr);
                if (f.in_flight_fence)     impl_->vk.vkDestroyFence(impl_->device, f.in_flight_fence, nullptr);
            }
            for (auto& kv : impl_->tex_cache)  impl_->destroy_image(kv.second.img, kv.second.mem, kv.second.view);
            for (auto& kv : impl_->efb_copy_gpu_cache) impl_->destroy_image(kv.second.img, kv.second.mem, kv.second.view);
            for (auto& kv : impl_->text_cache) impl_->destroy_image(kv.second.img, kv.second.mem, kv.second.view);
            impl_->tex_cache.clear();
            impl_->tex_cache_vaddr.clear();
            impl_->efb_copy_gpu_cache.clear();
            impl_->tex_cache_bytes = 0u;
            impl_->text_cache.clear();
            impl_->has_pending_xfb = false;
            impl_->frame_submitted = false;
            impl_->has_ever_submitted = false;
            impl_->destroy_image(impl_->default_white_tex.img, impl_->default_white_tex.mem, impl_->default_white_tex.view);

            for (auto& s : impl_->samplers) {
                if (s) { impl_->vk.vkDestroySampler(impl_->device, s, nullptr); s = nullptr; }
            }
            if (impl_->sampler_linear_clamp) impl_->vk.vkDestroySampler(impl_->device, impl_->sampler_linear_clamp, nullptr);
            impl_->destroy_buffer(impl_->readback_buf, impl_->readback_mem, &impl_->readback_mapped);
            impl_->readback_bytes = 0u;

            for (auto pool : impl_->gx_desc_pools) {
                if (pool.handle) impl_->vk.vkDestroyDescriptorPool(impl_->device, pool.handle, nullptr);
            }
            if (impl_->fxaa_desc_pool) impl_->vk.vkDestroyDescriptorPool(impl_->device, impl_->fxaa_desc_pool, nullptr);
            if (impl_->gx_pl)          impl_->vk.vkDestroyPipelineLayout(impl_->device, impl_->gx_pl, nullptr);
            if (impl_->gx_dsl)         impl_->vk.vkDestroyDescriptorSetLayout(impl_->device, impl_->gx_dsl, nullptr);
            if (impl_->fxaa_pl)        impl_->vk.vkDestroyPipelineLayout(impl_->device, impl_->fxaa_pl, nullptr);
            if (impl_->fxaa_dsl)       impl_->vk.vkDestroyDescriptorSetLayout(impl_->device, impl_->fxaa_dsl, nullptr);

            if (impl_->sm_gx_vs)   impl_->vk.vkDestroyShaderModule(impl_->device, impl_->sm_gx_vs, nullptr);
            if (impl_->sm_gx_fs)   impl_->vk.vkDestroyShaderModule(impl_->device, impl_->sm_gx_fs, nullptr);
            if (impl_->sm_fxaa_vs) impl_->vk.vkDestroyShaderModule(impl_->device, impl_->sm_fxaa_vs, nullptr);
            if (impl_->sm_blit_fs) impl_->vk.vkDestroyShaderModule(impl_->device, impl_->sm_blit_fs, nullptr);
            if (impl_->sm_fxaa_fs) impl_->vk.vkDestroyShaderModule(impl_->device, impl_->sm_fxaa_fs, nullptr);

            if (impl_->present_render_pass) impl_->vk.vkDestroyRenderPass(impl_->device, impl_->present_render_pass, nullptr);
            if (impl_->capture_render_pass) impl_->vk.vkDestroyRenderPass(impl_->device, impl_->capture_render_pass, nullptr);
            if (impl_->cmd_pool)            impl_->vk.vkDestroyCommandPool(impl_->device, impl_->cmd_pool, nullptr);
            impl_->vk.vkDestroyDevice(impl_->device, nullptr);
        }
        if (impl_->surface && impl_->instance && impl_->vk.vkDestroySurfaceKHR) {
            impl_->vk.vkDestroySurfaceKHR(impl_->instance, impl_->surface, nullptr);
        }
        if (impl_->instance && impl_->vk.vkDestroyInstance) {
            impl_->vk.vkDestroyInstance(impl_->instance, nullptr);
        }
        impl_->vk.unload();
        delete impl_;
        impl_ = nullptr;
    }
#ifdef _WIN32
    if (hwnd_) {
        DestroyWindow(static_cast<HWND>(hwnd_));
        hwnd_ = nullptr;
    }
#endif
    efb_copy_vaddrs_.clear();
    completed_output_frames_ = 0u;
    submitted_output_frames_ = 0u;
    last_present_ok_ = false;
    initialized_ = false;
}

bool Win32VulkanHost::initialize(std::string& err_msg, bool headless, bool hidden_window) {
#ifdef _WIN32
    shutdown();
    headless_        = headless;
    hidden_window_   = hidden_window;
    close_requested_ = false;
    impl_            = new Impl();
    impl_->trace_wsi = GetEnvironmentVariableA("VJ_PERF_TRACE", nullptr, 0u) > 0u;
    if (impl_->trace_wsi) {
        wchar_t path[32768]{};
        const auto n = GetEnvironmentVariableW(L"VJ_PERF_PRESENTS", path, 32768);
        if (n && n < 32768) {
            impl_->present_trace.open(std::filesystem::path(path));
            impl_->present_trace << "completed,wall_us,result,call_ms\n";
            impl_->present_trace_start = Impl::Clock::now();
        }
    }

    if (!impl_->vk.load_loader()) {
        err_msg = "vulkan-1.dll not found or missing core Vulkan entry points.";
        shutdown();
        return false;
    }

    if (headless_) {
        output_width_  = (std::max)(64u, cfg_.render_width);
        output_height_ = (std::max)(64u, cfg_.render_height);
    } else {
        uint32_t sc_w = cfg_.render_width;
        uint32_t sc_h = cfg_.render_height;
        HWND hwnd = create_vj_win32_window(
            cfg_, hidden_window, L"VJ_Vulkan_WndClass", VjVulkanWndProc, this, sc_w, sc_h);
        if (!hwnd) {
            err_msg = "Failed to create Win32 window for Vulkan 1.3.";
            shutdown();
            return false;
        }
        hwnd_          = hwnd;
        output_width_  = (std::max)(64u, sc_w);
        output_height_ = (std::max)(64u, sc_h);
    }

    vk::VkApplicationInfo app_info{};
    app_info.sType              = vk::VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName   = "Viewtiful Joe Revival WinPort";
    app_info.applicationVersion = 1u;
    app_info.pEngineName        = "NGC-WinPort";
    app_info.engineVersion      = 1u;
    app_info.apiVersion         = PN03_VK_API_VERSION_1_3;

    const char* inst_exts[] = {"VK_KHR_surface", "VK_KHR_win32_surface"};
    vk::VkInstanceCreateInfo ici{};
    ici.sType                   = vk::VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo        = &app_info;
    ici.enabledExtensionCount   = headless_ ? 0u : 2u;
    ici.ppEnabledExtensionNames = headless_ ? nullptr : inst_exts;

    vk::VkResult vr = impl_->vk.vkCreateInstance(&ici, nullptr, &impl_->instance);
    if (vr != vk::VK_SUCCESS || !impl_->instance) {
        app_info.apiVersion = PN03_VK_API_VERSION_1_0;
        vr = impl_->vk.vkCreateInstance(&ici, nullptr, &impl_->instance);
    }
    if (vr != vk::VK_SUCCESS || !impl_->instance) {
        err_msg = "vkCreateInstance failed.";
        shutdown();
        return false;
    }

    if (!headless_) {
        if (!impl_->vk.load_instance_procs(impl_->instance)) {
            err_msg = "Failed to load Vulkan KHR surface instance procs.";
            shutdown();
            return false;
        }
        vk::VkWin32SurfaceCreateInfoKHR sci{};
        sci.sType     = vk::VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
        sci.hinstance = GetModuleHandleW(nullptr);
        sci.hwnd      = static_cast<HWND>(hwnd_);
        if (impl_->vk.vkCreateWin32SurfaceKHR(impl_->instance, &sci, nullptr, &impl_->surface) != vk::VK_SUCCESS || !impl_->surface) {
            err_msg = "vkCreateWin32SurfaceKHR failed.";
            shutdown();
            return false;
        }
    }

    uint32_t dev_count = 0u;
    impl_->vk.vkEnumeratePhysicalDevices(impl_->instance, &dev_count, nullptr);
    if (dev_count == 0u) {
        err_msg = "No Vulkan physical devices available.";
        shutdown();
        return false;
    }
    std::vector<vk::VkPhysicalDevice> phys_devs(dev_count);
    impl_->vk.vkEnumeratePhysicalDevices(impl_->instance, &dev_count, phys_devs.data());

    int best_score = -1;
    for (auto pd : phys_devs) {
        uint32_t qf_count = 0u;
        impl_->vk.vkGetPhysicalDeviceQueueFamilyProperties(pd, &qf_count, nullptr);
        if (qf_count == 0u) continue;
        std::vector<vk::VkQueueFamilyProperties> qfs(qf_count);
        impl_->vk.vkGetPhysicalDeviceQueueFamilyProperties(pd, &qf_count, qfs.data());

        uint32_t chosen_qf = ~0u;
        for (uint32_t i = 0u; i < qf_count; ++i) {
            if ((qfs[i].queueFlags & vk::VK_QUEUE_GRAPHICS_BIT) == 0u) continue;
            if (!headless_) {
                vk::VkBool32 present_ok = vk::VK_FALSE;
                impl_->vk.vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, impl_->surface, &present_ok);
                if (!present_ok) continue;
            }
            chosen_qf = i;
            break;
        }
        if (chosen_qf == ~0u) continue;

        vk::VkPhysicalDevicePropertiesHeader props{};
        impl_->vk.vkGetPhysicalDeviceProperties(pd, &props);
        if (props.apiVersion < PN03_VK_API_VERSION_1_3) continue;
        const int score = (props.deviceType == 2u) ? 1000 : ((props.deviceType == 1u) ? 500 : 100);
        if (score > best_score) {
            best_score          = score;
            impl_->phys_dev     = pd;
            impl_->queue_family = chosen_qf;
            impl_->family_queue_count = qfs[chosen_qf].queueCount;
            adapter_name_       = props.deviceName;
            vk_api_version_     = props.apiVersion;
            impl_->hardware_accelerated = props.deviceType >= 1u && props.deviceType <= 3u;
        }
    }
    if (!impl_->phys_dev) {
        err_msg = "No suitable Vulkan graphics queue family found.";
        shutdown();
        return false;
    }

    impl_->vk.vkGetPhysicalDeviceMemoryProperties(impl_->phys_dev, &impl_->mem_props);
    vk::VkPhysicalDeviceFeatures avail_feats{};
    impl_->vk.vkGetPhysicalDeviceFeatures(impl_->phys_dev, &avail_feats);
    impl_->aniso_supported = (avail_feats.features[19] != vk::VK_FALSE); // samplerAnisotropy

    const float queue_priorities[] = {1.0f, 1.0f};
    vk::VkDeviceQueueCreateInfo qci{};
    qci.sType            = vk::VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = impl_->queue_family;
    qci.queueCount       = !headless_ && impl_->family_queue_count >= 2u ? 2u : 1u;
    qci.pQueuePriorities = queue_priorities;

    vk::VkPhysicalDeviceFeatures enable_feats{};
    impl_->logic_op_supported = avail_feats.features[8] != vk::VK_FALSE;
    enable_feats.features[8] = impl_->logic_op_supported ? vk::VK_TRUE : vk::VK_FALSE;
    enable_feats.features[19] = impl_->aniso_supported ? vk::VK_TRUE : vk::VK_FALSE;

    const char* dev_exts[] = {"VK_KHR_swapchain"};
    vk::VkDeviceCreateInfo dci{};
    dci.sType                   = vk::VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount    = 1u;
    dci.pQueueCreateInfos       = &qci;
    dci.enabledExtensionCount   = headless_ ? 0u : 1u;
    dci.ppEnabledExtensionNames = headless_ ? nullptr : dev_exts;
    dci.pEnabledFeatures        = &enable_feats;

    if (impl_->vk.vkCreateDevice(impl_->phys_dev, &dci, nullptr, &impl_->device) != vk::VK_SUCCESS || !impl_->device) {
        err_msg = "vkCreateDevice failed.";
        shutdown();
        return false;
    }

    const bool all_procs = impl_->vk.load_device_procs(impl_->device);
    if (!headless_ && !all_procs) {
        err_msg = "Failed to load Vulkan device swapchain procs.";
        shutdown();
        return false;
    }
    if (!impl_->vk.vkGetDeviceQueue || !impl_->vk.vkCreateGraphicsPipelines || !impl_->vk.vkQueueSubmit) {
        err_msg = "Missing core Vulkan device entry points.";
        shutdown();
        return false;
    }
    if (!impl_->vk.vkFreeDescriptorSets) {
        err_msg = "Missing Vulkan descriptor reclamation entry point.";
        shutdown();
        return false;
    }
    impl_->vk.vkGetDeviceQueue(impl_->device, impl_->queue_family, 0u, &impl_->graphics_queue);
    impl_->vk.vkGetDeviceQueue(impl_->device, impl_->queue_family, qci.queueCount - 1u, &impl_->present_queue);

    // Command pool & buffers
    vk::VkCommandPoolCreateInfo cpci{};
    cpci.sType            = vk::VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags            = vk::VK_COMMAND_POOL_CREATE_RESET_CB_BIT;
    cpci.queueFamilyIndex = impl_->queue_family;
    if (impl_->vk.vkCreateCommandPool(impl_->device, &cpci, nullptr, &impl_->cmd_pool) != vk::VK_SUCCESS) {
        err_msg = "vkCreateCommandPool failed.";
        shutdown();
        return false;
    }

    vk::VkCommandBufferAllocateInfo cbai{};
    cbai.sType              = vk::VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool        = impl_->cmd_pool;
    cbai.level              = 0u;
    cbai.commandBufferCount = 1u;
    if (impl_->vk.vkAllocateCommandBuffers(impl_->device, &cbai, &impl_->one_time_cmd) != vk::VK_SUCCESS || !impl_->one_time_cmd) {
        err_msg = "Failed to allocate Vulkan one-time command buffer.";
        shutdown();
        return false;
    }

    vk::VkFenceCreateInfo readback_fence_info{vk::VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0u};
    if (impl_->vk.vkCreateFence(impl_->device, &readback_fence_info, nullptr, &impl_->one_time_fence) != vk::VK_SUCCESS) {
        err_msg = "Failed to create Vulkan readback fence.";
        shutdown();
        return false;
    }

    for (uint32_t fi = 0; fi < kSubmissionSlots; ++fi) {
        auto& f = impl_->frames[fi];
        if (impl_->vk.vkAllocateCommandBuffers(impl_->device, &cbai, &f.cmd_buf) != vk::VK_SUCCESS || !f.cmd_buf) {
            err_msg = "Failed to allocate Vulkan per-frame command buffer.";
            shutdown();
            return false;
        }
        vk::VkFenceCreateInfo fci{};
        fci.sType = vk::VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fci.flags = vk::VK_FENCE_CREATE_SIGNALED_BIT;
        if (impl_->vk.vkCreateFence(impl_->device, &fci, nullptr, &f.in_flight_fence) != vk::VK_SUCCESS || !f.in_flight_fence) {
            err_msg = "Failed to create Vulkan per-frame fence.";
            shutdown();
            return false;
        }
        if (headless_ || fi >= kMaxFramesInFlight) continue;
        fci.flags = 0u;
        if (impl_->vk.vkCreateFence(impl_->device, &fci, nullptr, &f.acquire_fence) != vk::VK_SUCCESS) {
            err_msg = "Failed to create Vulkan acquire fence.";
            shutdown();
            return false;
        }
        vk::VkSemaphoreCreateInfo sci{};
        sci.sType = vk::VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        if (impl_->vk.vkCreateSemaphore(impl_->device, &sci, nullptr, &f.image_available_sem) != vk::VK_SUCCESS) {
            err_msg = "Failed to create Vulkan image-available semaphore.";
            shutdown();
            return false;
        }
    }

    // Create output target (headless offscreen or swapchain)
    if (headless_) {
        impl_->output_fmt  = vk::VK_FORMAT_R8G8B8A8_UNORM;
        impl_->output_bgra = false;
        if (!create_headless_output(err_msg)) {
            shutdown();
            return false;
        }
    } else {
        if (!create_swapchain_and_views(err_msg)) {
            shutdown();
            return false;
        }
    }

    if (!create_offscreen_efb_and_pipelines(err_msg)) {
        shutdown();
        return false;
    }

    active_ortho_bounds_ = compute_frame_symmetric_2d_ortho(cfg_.aspect_ratio, active_ortho_proj_);
    initialized_ = true;

    auto& lg = ngc::global_logger();
    if (lg.should_log(ngc::LogLevel::Info)) {
        lg.logf(ngc::LogLevel::Info, "gfx.vulkan",
                "Initialized Vulkan host (headless=%d, gpu=%s, out=%ux%u, efb=%ux%u, msaa=%ux)",
                headless_ ? 1 : 0, adapter_name_.c_str(), output_width_, output_height_,
                efb_width_, efb_height_, efb_msaa_samples_);
    }
    return true;
#else
    (void)headless; (void)hidden_window;
    err_msg = "Win32 Vulkan host requires Windows.";
    return false;
#endif
}

bool Win32VulkanHost::create_headless_output(std::string& err_msg) {
    vk::VkAttachmentDescription att{};
    att.format         = impl_->output_fmt;
    att.samples        = vk::VK_SAMPLE_COUNT_1_BIT;
    att.loadOp         = vk::VK_ATTACHMENT_LOAD_OP_CLEAR;
    att.storeOp        = vk::VK_ATTACHMENT_STORE_OP_STORE;
    att.stencilLoadOp  = vk::VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.stencilStoreOp = vk::VK_ATTACHMENT_STORE_OP_DONT_CARE;
    att.initialLayout  = vk::VK_IMAGE_LAYOUT_UNDEFINED;
    att.finalLayout    = vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;

    vk::VkAttachmentReference cref{0u, vk::VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    vk::VkSubpassDescription sub{};
    sub.colorAttachmentCount = 1u;
    sub.pColorAttachments    = &cref;

    vk::VkSubpassDependency dep{};
    dep.srcSubpass    = 0u;
    dep.dstSubpass    = vk::VK_SUBPASS_EXTERNAL;
    dep.srcStageMask  = vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT;
    dep.dstStageMask  = vk::VK_PIPELINE_STAGE_TRANSFER_BIT;
    dep.srcAccessMask = vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dep.dstAccessMask = kVkAccessTransferReadBit;

    vk::VkSubpassDependency deps[2] = {dep, {}};
    deps[1].srcSubpass = vk::VK_SUBPASS_EXTERNAL;
    deps[1].dstSubpass = 0u;
    deps[1].srcStageMask = vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT | vk::VK_PIPELINE_STAGE_TRANSFER_BIT;
    deps[1].dstStageMask = vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT;
    deps[1].srcAccessMask = vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | kVkAccessTransferReadBit;
    deps[1].dstAccessMask = vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

    vk::VkRenderPassCreateInfo rpci{};
    rpci.sType           = vk::VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rpci.attachmentCount = 1u;
    rpci.pAttachments    = &att;
    rpci.subpassCount    = 1u;
    rpci.pSubpasses      = &sub;
    rpci.dependencyCount = 2u;
    rpci.pDependencies   = deps;
    if (impl_->vk.vkCreateRenderPass(impl_->device, &rpci, nullptr, &impl_->capture_render_pass) != vk::VK_SUCCESS) {
        err_msg = "Failed to create headless Vulkan render pass.";
        return false;
    }

    return create_composite_target(output_width_, output_height_, err_msg);
}

bool Win32VulkanHost::create_composite_target(uint32_t width, uint32_t height, std::string& err_msg) {
    impl_->composite_w = width;
    impl_->composite_h = height;
    if (!impl_->create_image_2d(width, height, impl_->output_fmt, vk::VK_SAMPLE_COUNT_1_BIT,
                                vk::VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | vk::VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                vk::VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                impl_->composite_img, impl_->composite_mem)) {
        err_msg = "Failed to create Vulkan composite image.";
        return false;
    }
    impl_->composite_view = impl_->create_image_view_2d(impl_->composite_img, impl_->output_fmt, vk::VK_IMAGE_ASPECT_COLOR_BIT);
    if (!impl_->composite_view) {
        err_msg = "Failed to create Vulkan composite image view.";
        return false;
    }

    vk::VkFramebufferCreateInfo fbci{};
    fbci.sType           = vk::VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fbci.renderPass      = impl_->capture_render_pass;
    fbci.attachmentCount = 1u;
    fbci.pAttachments    = &impl_->composite_view;
    fbci.width           = width;
    fbci.height          = height;
    fbci.layers          = 1u;
    if (impl_->vk.vkCreateFramebuffer(impl_->device, &fbci, nullptr, &impl_->composite_fb) != vk::VK_SUCCESS) {
        err_msg = "Failed to create Vulkan composite framebuffer.";
        return false;
    }
    return true;
}

void Win32VulkanHost::destroy_composite_target() {
    if (!impl_ || !impl_->device) return;
    if (impl_->composite_fb) {
        impl_->vk.vkDestroyFramebuffer(impl_->device, impl_->composite_fb, nullptr);
        impl_->composite_fb = nullptr;
    }
    impl_->destroy_image(impl_->composite_img, impl_->composite_mem, impl_->composite_view);
}

bool Win32VulkanHost::create_swapchain_and_views(std::string& err_msg) {
    vk::VkSurfaceCapabilitiesKHR caps{};
    if (impl_->vk.vkGetPhysicalDeviceSurfaceCapabilitiesKHR(impl_->phys_dev, impl_->surface, &caps) != vk::VK_SUCCESS) {
        err_msg = "vkGetPhysicalDeviceSurfaceCapabilitiesKHR failed.";
        return false;
    }

    uint32_t fmt_count = 0u;
    impl_->vk.vkGetPhysicalDeviceSurfaceFormatsKHR(impl_->phys_dev, impl_->surface, &fmt_count, nullptr);
    std::vector<vk::VkSurfaceFormatKHR> fmts(fmt_count);
    if (fmt_count > 0u) {
        impl_->vk.vkGetPhysicalDeviceSurfaceFormatsKHR(impl_->phys_dev, impl_->surface, &fmt_count, fmts.data());
    }
    vk::VkSurfaceFormatKHR chosen{vk::VK_FORMAT_B8G8R8A8_UNORM, vk::VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    for (const auto& f : fmts) {
        if (f.format == vk::VK_FORMAT_B8G8R8A8_UNORM || f.format == vk::VK_FORMAT_R8G8B8A8_UNORM) {
            chosen = f;
            break;
        }
    }
    impl_->output_fmt  = chosen.format;
    impl_->output_bgra = (chosen.format == vk::VK_FORMAT_B8G8R8A8_UNORM);

    if (caps.maxImageExtent.width == 0u || caps.maxImageExtent.height == 0u) {
        err_msg = "Vulkan surface minimized (maxImageExtent is 0x0).";
        return false;
    }
    vk::VkExtent2D extent{output_width_, output_height_};
    if (caps.currentExtent.width != ~0u) {
        if (caps.currentExtent.width == 0u || caps.currentExtent.height == 0u) {
            err_msg = "Vulkan surface minimized (currentExtent is 0x0).";
            return false;
        }
        extent = caps.currentExtent;
    } else {
        extent.width  = std::clamp(extent.width,  (std::max)(1u, caps.minImageExtent.width),  caps.maxImageExtent.width);
        extent.height = std::clamp(extent.height, (std::max)(1u, caps.minImageExtent.height), caps.maxImageExtent.height);
    }
    output_width_  = (std::max)(1u, extent.width);
    output_height_ = (std::max)(1u, extent.height);

    uint32_t img_count = (std::max)(3u, caps.minImageCount);
    if (caps.maxImageCount > 0u && img_count > caps.maxImageCount) img_count = caps.maxImageCount;

    vk::VkSwapchainCreateInfoKHR sci{};
    sci.sType            = vk::VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    sci.surface          = impl_->surface;
    sci.minImageCount    = img_count;
    sci.imageFormat      = chosen.format;
    sci.imageColorSpace  = chosen.colorSpace;
    sci.imageExtent      = {output_width_, output_height_};
    sci.imageArrayLayers = 1u;
    sci.imageUsage       = vk::VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    uint32_t internal_w, internal_h;
    compute_efb_dimensions(cfg_, output_height_, internal_w, internal_h);
    vk::VkFormatProperties format_props{};
    impl_->vk.vkGetPhysicalDeviceFormatProperties(impl_->phys_dev, chosen.format, &format_props);
    constexpr vk::VkFlags linear_blit_features = 0x400u | 0x800u | 0x1000u; // BLIT_SRC, BLIT_DST, SAMPLED_IMAGE_FILTER_LINEAR
    const bool scale_at_present = output_height_ > internal_h &&
        (caps.supportedUsageFlags & vk::VK_IMAGE_USAGE_TRANSFER_DST_BIT) &&
        (format_props.optimalTilingFeatures & linear_blit_features) == linear_blit_features;
    if (scale_at_present) sci.imageUsage |= vk::VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sci.imageSharingMode = vk::VK_SHARING_MODE_EXCLUSIVE;
    sci.preTransform     = caps.currentTransform;
    sci.compositeAlpha   = vk::VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    std::vector<vk::VkPresentModeKHR> modes;
    {
        auto query = impl_->vk.vkGetPhysicalDeviceSurfacePresentModesKHR;
        uint32_t count = 0u;
        if (query(impl_->phys_dev, impl_->surface, &count, nullptr) == vk::VK_SUCCESS && count) {
            modes.resize(count);
            if (query(impl_->phys_dev, impl_->surface, &count, modes.data()) == vk::VK_SUCCESS)
                modes.resize(count);
            else
                modes.clear();
        }
    }
    sci.clipped = vk::VK_TRUE;
    for (;;) {
        sci.presentMode = vk::choose_present_mode(cfg_.vsync, modes);
        if (impl_->vk.vkCreateSwapchainKHR(impl_->device, &sci, nullptr, &impl_->swapchain) == vk::VK_SUCCESS) break;
        if (sci.presentMode == vk::VK_PRESENT_MODE_FIFO_KHR) {
            err_msg = "vkCreateSwapchainKHR failed.";
            return false;
        }
        std::erase(modes, sci.presentMode);
    }

    ngc::global_logger().logf(ngc::LogLevel::Info, "Vulkan",
        "Swapchain %ux%u present_mode=%u requested_images=%u internal_composite=%u",
        output_width_, output_height_, static_cast<unsigned>(sci.presentMode), img_count, scale_at_present ? 1u : 0u);
    if (!impl_->present_render_pass) {
        vk::VkAttachmentDescription att{};
        att.format         = impl_->output_fmt;
        att.samples        = vk::VK_SAMPLE_COUNT_1_BIT;
        att.loadOp         = vk::VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp        = vk::VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp  = vk::VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = vk::VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout  = vk::VK_IMAGE_LAYOUT_UNDEFINED;
        att.finalLayout    = vk::VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vk::VkAttachmentReference cref{0u, vk::VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        vk::VkSubpassDescription sub{};
        sub.colorAttachmentCount = 1u;
        sub.pColorAttachments    = &cref;
        vk::VkSubpassDependency present_dep{};
        present_dep.srcSubpass    = vk::VK_SUBPASS_EXTERNAL;
        present_dep.dstSubpass    = 0u;
        present_dep.srcStageMask  = vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT;
        present_dep.dstStageMask  = vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT;
        present_dep.srcAccessMask = 0u;
        present_dep.dstAccessMask = vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

        vk::VkRenderPassCreateInfo rpci{};
        rpci.sType           = vk::VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rpci.attachmentCount = 1u;
        rpci.pAttachments    = &att;
        rpci.subpassCount    = 1u;
        rpci.pSubpasses      = &sub;
        // The offscreen and direct render passes share pipelines. Order reuse of
        // the composite image after the previous frame's blit reads it.
        present_dep.srcStageMask |= vk::VK_PIPELINE_STAGE_TRANSFER_BIT;
        present_dep.srcAccessMask = kVkAccessTransferReadBit | vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        vk::VkSubpassDependency deps[2]{present_dep, {}};
        deps[1].srcSubpass = 0u;
        deps[1].dstSubpass = vk::VK_SUBPASS_EXTERNAL;
        deps[1].srcStageMask = vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT;
        deps[1].dstStageMask = vk::VK_PIPELINE_STAGE_TRANSFER_BIT;
        deps[1].srcAccessMask = vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        deps[1].dstAccessMask = kVkAccessTransferReadBit;
        rpci.dependencyCount = 2u;
        rpci.pDependencies = deps;
        if (impl_->vk.vkCreateRenderPass(impl_->device, &rpci, nullptr, &impl_->present_render_pass) != vk::VK_SUCCESS) {
            err_msg = "Failed to create Vulkan present render pass.";
            return false;
        }

        att.finalLayout = vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        if (impl_->vk.vkCreateRenderPass(impl_->device, &rpci, nullptr, &impl_->capture_render_pass) != vk::VK_SUCCESS) {
            err_msg = "Failed to create Vulkan capture render pass.";
            return false;
        }
    }

    if (scale_at_present) {
        const double scale = (std::min)(double(internal_w) / output_width_, double(internal_h) / output_height_);
        const auto width = (std::max)(1u, static_cast<uint32_t>(output_width_ * scale + 0.5));
        const auto height = (std::max)(1u, static_cast<uint32_t>(output_height_ * scale + 0.5));
        if (!create_composite_target(width, height, err_msg)) return false;
    }
    uint32_t sc_cnt = 0u;
    impl_->vk.vkGetSwapchainImagesKHR(impl_->device, impl_->swapchain, &sc_cnt, nullptr);
    impl_->swapchain_images.resize(sc_cnt);
    impl_->vk.vkGetSwapchainImagesKHR(impl_->device, impl_->swapchain, &sc_cnt, impl_->swapchain_images.data());
    impl_->swapchain_views.resize(sc_cnt, nullptr);
    impl_->swapchain_fbs.resize(sc_cnt, nullptr);
    impl_->render_finished_sems.resize(sc_cnt, nullptr);

    for (uint32_t i = 0u; i < sc_cnt; ++i) {
        impl_->swapchain_views[i] = impl_->create_image_view_2d(
            impl_->swapchain_images[i], impl_->output_fmt, vk::VK_IMAGE_ASPECT_COLOR_BIT);
        if (!impl_->swapchain_views[i]) {
            destroy_swapchain_and_views();
            err_msg = "Failed to create Vulkan swapchain image view.";
            return false;
        }
        vk::VkFramebufferCreateInfo fbci{};
        fbci.sType           = vk::VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbci.renderPass      = impl_->present_render_pass;
        fbci.attachmentCount = 1u;
        fbci.pAttachments    = &impl_->swapchain_views[i];
        fbci.width           = output_width_;
        fbci.height          = output_height_;
        fbci.layers          = 1u;
        if (impl_->vk.vkCreateFramebuffer(impl_->device, &fbci, nullptr, &impl_->swapchain_fbs[i]) != vk::VK_SUCCESS ||
            !impl_->swapchain_fbs[i]) {
            destroy_swapchain_and_views();
            err_msg = "Failed to create Vulkan swapchain framebuffer.";
            return false;
        }

        vk::VkSemaphoreCreateInfo semci{};
        semci.sType = vk::VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        if (impl_->vk.vkCreateSemaphore(impl_->device, &semci, nullptr, &impl_->render_finished_sems[i]) != vk::VK_SUCCESS ||
            !impl_->render_finished_sems[i]) {
            destroy_swapchain_and_views();
            err_msg = "Failed to create Vulkan render-finished semaphore.";
            return false;
        }
    }
    return true;
}

void Win32VulkanHost::destroy_swapchain_and_views() {
    if (!impl_ || !impl_->device) return;
    if (!headless_) destroy_composite_target();
    for (auto s : impl_->render_finished_sems) if (s) impl_->vk.vkDestroySemaphore(impl_->device, s, nullptr);
    for (auto fb : impl_->swapchain_fbs)       if (fb) impl_->vk.vkDestroyFramebuffer(impl_->device, fb, nullptr);
    for (auto v : impl_->swapchain_views)      if (v) impl_->vk.vkDestroyImageView(impl_->device, v, nullptr);
    impl_->render_finished_sems.clear();
    impl_->swapchain_fbs.clear();
    impl_->swapchain_views.clear();
    impl_->swapchain_images.clear();
    if (impl_->swapchain && impl_->vk.vkDestroySwapchainKHR) {
        impl_->vk.vkDestroySwapchainKHR(impl_->device, impl_->swapchain, nullptr);
        impl_->swapchain = nullptr;
    }
}

bool Win32VulkanHost::recreate_swapchain_for_resize(uint32_t width, uint32_t height) {
    finish_desktop_present();
    if (headless_ || !impl_ || !impl_->device || width == 0u || height == 0u) return false;
#ifdef _WIN32
    if (hwnd_ && IsIconic(static_cast<HWND>(hwnd_))) return false;
#endif
    if (impl_->frame_submitted || impl_->device_lost) return false;
    for (auto& slot : impl_->frames) {
        if (!slot.acquire_aborted) continue;
        const auto result = impl_->vk.vkWaitForFences(impl_->device, 1u, &slot.acquire_fence, vk::VK_TRUE,
                                                       impl_->sync_guard.config().fence_timeout_ns);
        if (result != vk::VK_SUCCESS) {
            impl_->device_lost = static_cast<int>(result) == -4;
            return false;
        }
        vk::VkSemaphoreCreateInfo info{vk::VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, nullptr, 0u};
        vk::VkSemaphore replacement = nullptr;
        if (impl_->vk.vkCreateSemaphore(impl_->device, &info, nullptr, &replacement) != vk::VK_SUCCESS) return false;
        impl_->vk.vkDestroySemaphore(impl_->device, slot.image_available_sem, nullptr);
        slot.image_available_sem = replacement;
        slot.acquire_aborted = false;
    }
    const auto idle = impl_->vk.vkDeviceWaitIdle(impl_->device);
    if (idle != vk::VK_SUCCESS) {
        impl_->device_lost = static_cast<int>(idle) == -4;
        return false;
    }
    destroy_swapchain_and_views();
    const uint32_t prev_w = output_width_;
    const uint32_t prev_h = output_height_;
    output_width_  = width;
    output_height_ = height;
    std::string err;
    if (!create_swapchain_and_views(err)) {
        output_width_  = prev_w;
        output_height_ = prev_h;
        return false;
    }
    impl_->sync_guard.on_swapchain_recreated(output_width_, output_height_);
    return true;
}

GpuHostDiagnostics Win32VulkanHost::gpu_diagnostics() const {
    GpuHostDiagnostics diag{};
    diag.adapter_name = adapter_name_;
    diag.msaa_samples = efb_msaa_samples_;
    diag.last_draw_batches = last_rendered_batches_;
    diag.last_triangles = last_rendered_triangles_;
    if (!impl_) return diag;
    diag.hardware_accelerated = impl_->hardware_accelerated;
    diag.cached_pipeline_states = 30u + impl_->gx_dyn_pipelines.size();
    diag.texture_hits = impl_->texture_hits;
    diag.texture_misses = impl_->texture_misses;
    diag.texture_cache_bytes = impl_->tex_cache_bytes;
    diag.descriptor_pools = impl_->gx_desc_pools.size();
    diag.descriptor_watermark_hits = impl_->sync_guard.telemetry().descriptor_pool_watermark_hits;
    return diag;
}

void Win32VulkanHost::handle_window_resize(uint32_t width, uint32_t height) {
    if (!initialized_ || headless_ || !impl_) return;
    if (width == 0u || height == 0u) {
        impl_->sync_guard.on_minimized();
        return;
    }
    if (width == output_width_ && height == output_height_ && !impl_->swapchain_dirty &&
        !impl_->sync_guard.is_minimized()) return;
    // Never recreate swapchain or call vkDeviceWaitIdle synchronously inside WM_SIZE WndProc.
    impl_->pending_resize_w = width;
    impl_->pending_resize_h = height;
    impl_->swapchain_dirty  = true;
    impl_->sync_guard.on_wm_size(width, height);
}

bool Win32VulkanHost::create_offscreen_efb_and_pipelines(std::string& err_msg) {
    compute_efb_dimensions(cfg_, output_height_, efb_width_, efb_height_);

    // Choose depth format
    const vk::VkFormat depth_cands[] = {vk::VK_FORMAT_D32_SFLOAT, vk::VK_FORMAT_D24_UNORM_S8_UINT, vk::VK_FORMAT_D32_SFLOAT_S8_UINT};
    for (auto df : depth_cands) {
        vk::VkFormatProperties fp{};
        impl_->vk.vkGetPhysicalDeviceFormatProperties(impl_->phys_dev, df, &fp);
        if ((fp.optimalTilingFeatures & vk::VK_FORMAT_FEATURE_DEPTH_STENCIL_ATT_BIT) != 0u) {
            impl_->depth_fmt    = df;
            impl_->depth_aspect = (df == vk::VK_FORMAT_D32_SFLOAT)
                ? vk::VK_IMAGE_ASPECT_DEPTH_BIT
                : (vk::VK_IMAGE_ASPECT_DEPTH_BIT | vk::VK_IMAGE_ASPECT_STENCIL_BIT);
            break;
        }
    }

    // Check supported MSAA sample count
    uint32_t chosen_msaa = 1u;
    const uint32_t req_msaa = resolve_requested_msaa(cfg_.msaa_mode);
    for (uint32_t s = req_msaa; s >= 1u; s >>= 1u) {
        vk::VkImageFormatProperties ifp{};
        if (impl_->vk.vkGetPhysicalDeviceImageFormatProperties(
                impl_->phys_dev, vk::VK_FORMAT_R8G8B8A8_UNORM, vk::VK_IMAGE_TYPE_2D,
                vk::VK_IMAGE_TILING_OPTIMAL, vk::VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 0u, &ifp) == vk::VK_SUCCESS &&
            (ifp.sampleCounts & sample_count_to_vk(s)) != 0u) {
            chosen_msaa = s;
            break;
        }
        if (s == 1u) break;
    }
    efb_msaa_samples_ = chosen_msaa;
    const vk::VkFlags vk_samples = sample_count_to_vk(chosen_msaa);

    // EFB render pass
    std::vector<vk::VkAttachmentDescription> atts;
    vk::VkAttachmentDescription color_att{};
    color_att.format         = vk::VK_FORMAT_R8G8B8A8_UNORM;
    color_att.samples        = vk_samples;
    color_att.loadOp         = vk::VK_ATTACHMENT_LOAD_OP_CLEAR;
    color_att.storeOp        = (chosen_msaa > 1u) ? vk::VK_ATTACHMENT_STORE_OP_DONT_CARE : vk::VK_ATTACHMENT_STORE_OP_STORE;
    color_att.stencilLoadOp  = vk::VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color_att.stencilStoreOp = vk::VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color_att.initialLayout  = vk::VK_IMAGE_LAYOUT_UNDEFINED;
    color_att.finalLayout    = (chosen_msaa > 1u) ? vk::VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    atts.push_back(color_att);

    vk::VkAttachmentDescription depth_att{};
    depth_att.format         = impl_->depth_fmt;
    depth_att.samples        = vk_samples;
    depth_att.loadOp         = vk::VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth_att.storeOp        = vk::VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth_att.stencilLoadOp  = vk::VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth_att.stencilStoreOp = vk::VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth_att.initialLayout  = vk::VK_IMAGE_LAYOUT_UNDEFINED;
    depth_att.finalLayout    = vk::VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    atts.push_back(depth_att);

    vk::VkAttachmentReference res_ref{2u, vk::VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    if (chosen_msaa > 1u) {
        vk::VkAttachmentDescription res_att{};
        res_att.format         = vk::VK_FORMAT_R8G8B8A8_UNORM;
        res_att.samples        = vk::VK_SAMPLE_COUNT_1_BIT;
        res_att.loadOp         = vk::VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        res_att.storeOp        = vk::VK_ATTACHMENT_STORE_OP_STORE;
        res_att.stencilLoadOp  = vk::VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        res_att.stencilStoreOp = vk::VK_ATTACHMENT_STORE_OP_DONT_CARE;
        res_att.initialLayout  = vk::VK_IMAGE_LAYOUT_UNDEFINED;
        res_att.finalLayout    = vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        atts.push_back(res_att);
    }

    vk::VkAttachmentReference col_ref{0u, vk::VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    vk::VkAttachmentReference dep_ref{1u, vk::VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    vk::VkSubpassDescription sub{};
    sub.colorAttachmentCount    = 1u;
    sub.pColorAttachments       = &col_ref;
    sub.pDepthStencilAttachment = &dep_ref;
    sub.pResolveAttachments     = (chosen_msaa > 1u) ? &res_ref : nullptr;

    vk::VkSubpassDependency dep{};
    dep.srcSubpass    = 0u;
    dep.dstSubpass    = vk::VK_SUBPASS_EXTERNAL;
    dep.srcStageMask  = vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT;
    dep.dstStageMask = vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | vk::VK_PIPELINE_STAGE_TRANSFER_BIT;
    dep.srcAccessMask = vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dep.dstAccessMask = vk::VK_ACCESS_SHADER_READ_BIT | kVkAccessTransferReadBit;

    // The same EFB and depth attachments are used by consecutively submitted frames.
    constexpr vk::VkFlags kLateFragmentTests = 0x00000200u;
    const auto draw_stages = vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT | vk::VK_PIPELINE_STAGE_EARLY_FRAG_BIT | kLateFragmentTests;
    vk::VkSubpassDependency deps[2] = {dep, {}};
    deps[1].srcSubpass = vk::VK_SUBPASS_EXTERNAL;
    deps[1].dstSubpass = 0u;
    deps[1].srcStageMask = draw_stages | vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | vk::VK_PIPELINE_STAGE_TRANSFER_BIT;
    deps[1].dstStageMask = draw_stages;
    deps[1].srcAccessMask = vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | vk::VK_ACCESS_DEPTH_STENCIL_ATT_WRITE_BIT |
                           vk::VK_ACCESS_SHADER_READ_BIT | kVkAccessTransferReadBit;
    deps[1].dstAccessMask = vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | vk::VK_ACCESS_DEPTH_STENCIL_ATT_WRITE_BIT;

    vk::VkRenderPassCreateInfo rpci{};
    rpci.sType           = vk::VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    rpci.attachmentCount = static_cast<uint32_t>(atts.size());
    rpci.pAttachments    = atts.data();
    rpci.subpassCount    = 1u;
    rpci.pSubpasses      = &sub;
    rpci.dependencyCount = 2u;
    rpci.pDependencies   = deps;
    if (impl_->vk.vkCreateRenderPass(impl_->device, &rpci, nullptr, &impl_->efb_render_pass) != vk::VK_SUCCESS) {
        err_msg = "Failed to create Vulkan EFB render pass.";
        return false;
    }

    // Create EFB images
    if (!impl_->create_image_2d(efb_width_, efb_height_, vk::VK_FORMAT_R8G8B8A8_UNORM, vk_samples,
                                vk::VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                ((chosen_msaa == 1u) ? (vk::VK_IMAGE_USAGE_SAMPLED_BIT | vk::VK_IMAGE_USAGE_TRANSFER_SRC_BIT) : 0u),
                                vk::VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, impl_->efb_msaa_img, impl_->efb_msaa_mem)) {
        err_msg = "Failed to create Vulkan EFB color image.";
        return false;
    }
    impl_->efb_msaa_view = impl_->create_image_view_2d(impl_->efb_msaa_img, vk::VK_FORMAT_R8G8B8A8_UNORM, vk::VK_IMAGE_ASPECT_COLOR_BIT);

    if (!impl_->create_image_2d(efb_width_, efb_height_, impl_->depth_fmt, vk_samples,
                                vk::VK_IMAGE_USAGE_DEPTH_STENCIL_ATT_BIT,
                                vk::VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, impl_->efb_depth_img, impl_->efb_depth_mem)) {
        err_msg = "Failed to create Vulkan EFB depth image.";
        return false;
    }
    impl_->efb_depth_view = impl_->create_image_view_2d(impl_->efb_depth_img, impl_->depth_fmt, vk::VK_IMAGE_ASPECT_DEPTH_BIT);

    std::vector<vk::VkImageView> fb_views = {impl_->efb_msaa_view, impl_->efb_depth_view};
    if (chosen_msaa > 1u) {
        if (!impl_->create_image_2d(efb_width_, efb_height_, vk::VK_FORMAT_R8G8B8A8_UNORM, vk::VK_SAMPLE_COUNT_1_BIT,
                                    vk::VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | vk::VK_IMAGE_USAGE_SAMPLED_BIT | vk::VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                                    vk::VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, impl_->efb_resolved_img, impl_->efb_resolved_mem)) {
            err_msg = "Failed to create Vulkan EFB resolve image.";
            return false;
        }
        impl_->efb_resolved_view = impl_->create_image_view_2d(impl_->efb_resolved_img, vk::VK_FORMAT_R8G8B8A8_UNORM, vk::VK_IMAGE_ASPECT_COLOR_BIT);
        fb_views.push_back(impl_->efb_resolved_view);
    }

    vk::VkFramebufferCreateInfo fbci{};
    fbci.sType           = vk::VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    fbci.renderPass      = impl_->efb_render_pass;
    fbci.attachmentCount = static_cast<uint32_t>(fb_views.size());
    fbci.pAttachments    = fb_views.data();
    fbci.width           = efb_width_;
    fbci.height          = efb_height_;
    fbci.layers          = 1u;
    if (impl_->vk.vkCreateFramebuffer(impl_->device, &fbci, nullptr, &impl_->efb_fb) != vk::VK_SUCCESS) {
        err_msg = "Failed to create Vulkan EFB framebuffer.";
        return false;
    }

    // Create SPIR-V shader modules from include/ngc_vulkan_shaders.hpp
    auto make_sm = [&](const uint32_t* code, size_t words, vk::VkShaderModule& out_sm) -> bool {
        vk::VkShaderModuleCreateInfo smci{};
        smci.sType    = vk::VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        smci.codeSize = words * sizeof(uint32_t);
        smci.pCode    = code;
        return impl_->vk.vkCreateShaderModule(impl_->device, &smci, nullptr, &out_sm) == vk::VK_SUCCESS && out_sm;
    };
    if (!make_sm(ngc::vk_shaders::kGxTevVertSpv, std::size(ngc::vk_shaders::kGxTevVertSpv), impl_->sm_gx_vs) ||
        !make_sm(ngc::vk_shaders::kGxTevFragSpv, std::size(ngc::vk_shaders::kGxTevFragSpv), impl_->sm_gx_fs) ||
        !make_sm(ngc::vk_shaders::kFxaaVertSpv,  std::size(ngc::vk_shaders::kFxaaVertSpv),  impl_->sm_fxaa_vs) ||
        !make_sm(ngc::vk_shaders::kBlitFragSpv,  std::size(ngc::vk_shaders::kBlitFragSpv),  impl_->sm_blit_fs) ||
        !make_sm(ngc::vk_shaders::kFxaaFragSpv,  std::size(ngc::vk_shaders::kFxaaFragSpv),  impl_->sm_fxaa_fs)) {
        err_msg = "Failed to create Vulkan SPIR-V shader modules.";
        return false;
    }

    // Descriptor set layouts & pipeline layouts
    vk::VkDescriptorSetLayoutBinding gx_b[3]{};
    gx_b[0] = {0u, vk::VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1u, vk::VK_SHADER_STAGE_VERTEX_BIT | vk::VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    gx_b[1] = {1u, vk::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, vk::VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    gx_b[2] = {2u, vk::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, vk::VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    vk::VkDescriptorSetLayoutCreateInfo gx_dslci{vk::VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0u, 3u, gx_b};
    impl_->vk.vkCreateDescriptorSetLayout(impl_->device, &gx_dslci, nullptr, &impl_->gx_dsl);
    vk::VkPipelineLayoutCreateInfo gx_plci{vk::VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0u, 1u, &impl_->gx_dsl, 0u, nullptr};
    impl_->vk.vkCreatePipelineLayout(impl_->device, &gx_plci, nullptr, &impl_->gx_pl);

    vk::VkDescriptorSetLayoutBinding fx_b[2]{};
    fx_b[0] = {0u, vk::VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1u, vk::VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    fx_b[1] = {1u, vk::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1u, vk::VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    vk::VkDescriptorSetLayoutCreateInfo fx_dslci{vk::VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0u, 2u, fx_b};
    impl_->vk.vkCreateDescriptorSetLayout(impl_->device, &fx_dslci, nullptr, &impl_->fxaa_dsl);
    vk::VkPipelineLayoutCreateInfo fx_plci{vk::VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0u, 1u, &impl_->fxaa_dsl, 0u, nullptr};
    impl_->vk.vkCreatePipelineLayout(impl_->device, &fx_plci, nullptr, &impl_->fxaa_pl);

    // Samplers & default white texture
    for (uint32_t ws = 0u; ws < 3u; ++ws) {
        for (uint32_t wt = 0u; wt < 3u; ++wt) {
            vk::VkSamplerCreateInfo sci{};
            sci.sType            = vk::VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
            sci.magFilter        = vk::VK_FILTER_LINEAR;
            sci.minFilter        = vk::VK_FILTER_LINEAR;
            sci.mipmapMode       = vk::VK_SAMPLER_MIPMAP_MODE_LINEAR;
            sci.addressModeU     = wrap_to_vk(ws);
            sci.addressModeV     = wrap_to_vk(wt);
            sci.addressModeW     = vk::VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            sci.anisotropyEnable = (impl_->aniso_supported && cfg_.anisotropic_filtering > 1u) ? vk::VK_TRUE : vk::VK_FALSE;
            sci.maxAnisotropy    = static_cast<float>(std::clamp(cfg_.anisotropic_filtering, 1u, 16u));
            sci.maxLod           = 1.0f;
            impl_->vk.vkCreateSampler(impl_->device, &sci, nullptr, &impl_->samplers[ws * 3u + wt]);
        }
    }
    vk::VkSamplerCreateInfo lsci{};
    lsci.sType        = vk::VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    lsci.magFilter    = vk::VK_FILTER_LINEAR;
    lsci.minFilter    = vk::VK_FILTER_LINEAR;
    lsci.mipmapMode   = vk::VK_SAMPLER_MIPMAP_MODE_LINEAR;
    lsci.addressModeU = vk::VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    lsci.addressModeV = vk::VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    lsci.addressModeW = vk::VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    lsci.maxLod       = 1.0f;
    impl_->vk.vkCreateSampler(impl_->device, &lsci, nullptr, &impl_->sampler_linear_clamp);

    const uint8_t white_px[4] = {255u, 255u, 255u, 255u};
    if (!impl_->queue_rgba8_upload(1u, 1u, white_px, impl_->default_white_tex,
                                  impl_->scratch_pending_uploads, impl_->frames[0])) {
        err_msg = "Failed to upload default white Vulkan texture.";
        return false;
    }

    if (!impl_->submit_one_time_commands([&](vk::VkCommandBuffer cmd) {
            impl_->record_pending_uploads(cmd, impl_->scratch_pending_uploads);
        })) {
        err_msg = "Failed to initialize the Vulkan default texture.";
        return false;
    }
    impl_->scratch_pending_uploads.clear();

    // Dynamic GX UBO buffer
    // FXAA descriptor pool & per-frame UBOs
    vk::VkDescriptorPoolSize fx_sizes[2] = {
        {vk::VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kMaxFramesInFlight},
        {vk::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxFramesInFlight}
    };
    vk::VkDescriptorPoolCreateInfo fdpci{vk::VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0u, kMaxFramesInFlight, 2u, fx_sizes};
    impl_->vk.vkCreateDescriptorPool(impl_->device, &fdpci, nullptr, &impl_->fxaa_desc_pool);

    vk::VkImageView sampled_efb_view = (chosen_msaa > 1u) ? impl_->efb_resolved_view : impl_->efb_msaa_view;
    for (auto& f : std::span(impl_->frames).first(kMaxFramesInFlight)) {
        if (!impl_->create_buffer(sizeof(FxaaConstantsCPU), vk::VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                                  vk::VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | vk::VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                  f.fxaa_ubo, f.fxaa_ubo_mem) ||
            impl_->vk.vkMapMemory(impl_->device, f.fxaa_ubo_mem, 0u, sizeof(FxaaConstantsCPU), 0u, &f.fxaa_ubo_mapped) != vk::VK_SUCCESS) {
            err_msg = "Failed to create Vulkan FXAA UBO.";
            return false;
        }
        vk::VkDescriptorSetAllocateInfo dsai{vk::VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, impl_->fxaa_desc_pool, 1u, &impl_->fxaa_dsl};
        impl_->vk.vkAllocateDescriptorSets(impl_->device, &dsai, &f.fxaa_desc_set);

        vk::VkDescriptorBufferInfo bi{f.fxaa_ubo, 0u, sizeof(FxaaConstantsCPU)};
        vk::VkDescriptorImageInfo  ii{impl_->sampler_linear_clamp, sampled_efb_view, vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        vk::VkWriteDescriptorSet ws[2]{};
        ws[0].sType = vk::VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; ws[0].dstSet = f.fxaa_desc_set; ws[0].dstBinding = 0u; ws[0].descriptorCount = 1u; ws[0].descriptorType = vk::VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; ws[0].pBufferInfo = &bi;
        ws[1].sType = vk::VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; ws[1].dstSet = f.fxaa_desc_set; ws[1].dstBinding = 1u; ws[1].descriptorCount = 1u; ws[1].descriptorType = vk::VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; ws[1].pImageInfo = &ii;
        impl_->vk.vkUpdateDescriptorSets(impl_->device, 2u, ws, 0u, nullptr);
    }

    impl_->cached_efb_samples = vk_samples;
    // Build GX graphics pipelines [cull 0..2][depth 0..2][blend 0..2]
    vk::VkVertexInputBindingDescription vbd{0u, sizeof(GXVertex), vk::VK_VERTEX_INPUT_RATE_VERTEX};
    vk::VkVertexInputAttributeDescription vad[3] = {
        {0u, 0u, vk::VK_FORMAT_R32G32B32_SFLOAT,    0u},
        {2u, 0u, vk::VK_FORMAT_R32G32B32A32_SFLOAT, 24u},
        {3u, 0u, vk::VK_FORMAT_R32G32_SFLOAT,       40u}
    };
    vk::VkPipelineVertexInputStateCreateInfo vis{};
    vis.sType                           = vk::VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vis.vertexBindingDescriptionCount   = 1u;
    vis.pVertexBindingDescriptions      = &vbd;
    vis.vertexAttributeDescriptionCount = 3u;
    vis.pVertexAttributeDescriptions    = vad;

    vk::VkPipelineInputAssemblyStateCreateInfo ias{};
    ias.sType    = vk::VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ias.topology = vk::VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    vk::VkPipelineViewportStateCreateInfo vps{};
    vps.sType         = vk::VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vps.viewportCount = 1u;
    vps.scissorCount  = 1u;

    vk::VkDynamicState dyn_states[2] = {vk::VK_DYNAMIC_STATE_VIEWPORT, vk::VK_DYNAMIC_STATE_SCISSOR};
    vk::VkPipelineDynamicStateCreateInfo dys{vk::VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, nullptr, 0u, 2u, dyn_states};

    vk::VkPipelineShaderStageCreateInfo gx_stages[2]{};
    gx_stages[0] = {vk::VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0u, vk::VK_SHADER_STAGE_VERTEX_BIT, impl_->sm_gx_vs, "main", nullptr};
    gx_stages[1] = {vk::VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0u, vk::VK_SHADER_STAGE_FRAGMENT_BIT, impl_->sm_gx_fs, "main", nullptr};

    const vk::VkFlags cull_modes[3] = {vk::VK_CULL_MODE_NONE, vk::VK_CULL_MODE_FRONT_BIT, vk::VK_CULL_MODE_BACK_BIT};
    for (uint32_t c = 0u; c < 3u; ++c) {
        for (uint32_t d = 0u; d < 3u; ++d) {
            for (uint32_t b = 0u; b < 3u; ++b) {
                vk::VkPipelineRasterizationStateCreateInfo rs{};
                rs.sType       = vk::VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
                rs.polygonMode = vk::VK_POLYGON_MODE_FILL;
                rs.cullMode    = cull_modes[c];
                rs.frontFace   = vk::VK_FRONT_FACE_COUNTER_CLOCKWISE; // GC GX hardware: screen-space CCW is front
                rs.lineWidth   = 1.0f;

                vk::VkPipelineMultisampleStateCreateInfo ms{};
                ms.sType                = vk::VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
                ms.rasterizationSamples = vk_samples;

                vk::VkPipelineDepthStencilStateCreateInfo ds{};
                ds.sType            = vk::VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
                ds.depthTestEnable  = (d > 0u) ? vk::VK_TRUE : vk::VK_FALSE;
                ds.depthWriteEnable = (d == 2u) ? vk::VK_TRUE : vk::VK_FALSE;
                ds.depthCompareOp   = vk::VK_COMPARE_OP_LESS_OR_EQUAL;

                vk::VkPipelineColorBlendAttachmentState cba{};
                cba.colorWriteMask      = vk::VK_COLOR_COMPONENT_ALL;
                cba.blendEnable         = (b > 0u) ? vk::VK_TRUE : vk::VK_FALSE;
                cba.srcColorBlendFactor = vk::VK_BLEND_FACTOR_SRC_ALPHA;
                cba.dstColorBlendFactor = (b == 2u) ? vk::VK_BLEND_FACTOR_ONE : vk::VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                cba.colorBlendOp        = vk::VK_BLEND_OP_ADD;
                cba.srcAlphaBlendFactor = vk::VK_BLEND_FACTOR_ONE;
                cba.dstAlphaBlendFactor = vk::VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
                cba.alphaBlendOp        = vk::VK_BLEND_OP_ADD;

                vk::VkPipelineColorBlendStateCreateInfo cb{};
                cb.sType           = vk::VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
                cb.attachmentCount = 1u;
                cb.pAttachments    = &cba;

                vk::VkGraphicsPipelineCreateInfo gpci{};
                gpci.sType               = vk::VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
                gpci.stageCount          = 2u;
                gpci.pStages             = gx_stages;
                gpci.pVertexInputState   = &vis;
                gpci.pInputAssemblyState = &ias;
                gpci.pViewportState      = &vps;
                gpci.pRasterizationState = &rs;
                gpci.pMultisampleState   = &ms;
                gpci.pDepthStencilState  = &ds;
                gpci.pColorBlendState    = &cb;
                gpci.pDynamicState       = &dys;
                gpci.layout              = impl_->gx_pl;
                gpci.renderPass          = impl_->efb_render_pass;
                if (impl_->vk.vkCreateGraphicsPipelines(impl_->device, nullptr, 1u, &gpci, nullptr, &impl_->gx_pipelines[c][d][b]) != vk::VK_SUCCESS) {
                    err_msg = "Failed to create Vulkan GX graphics pipeline.";
                    return false;
                }
            }
        }
    }

    // Output pass pipelines (compatible with both present_render_pass and capture_render_pass)
    vk::VkRenderPass out_rp = headless_ ? impl_->capture_render_pass : impl_->present_render_pass;
    {
        vk::VkPipelineRasterizationStateCreateInfo rs{};
        rs.sType = vk::VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
        rs.polygonMode = vk::VK_POLYGON_MODE_FILL;
        rs.cullMode = vk::VK_CULL_MODE_NONE;
        rs.frontFace = vk::VK_FRONT_FACE_CLOCKWISE;
        rs.lineWidth = 1.0f;

        vk::VkPipelineMultisampleStateCreateInfo ms{};
        ms.sType = vk::VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        ms.rasterizationSamples = vk::VK_SAMPLE_COUNT_1_BIT;

        vk::VkPipelineDepthStencilStateCreateInfo ds{};
        ds.sType = vk::VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;

        // Overlay pipeline
        vk::VkPipelineColorBlendAttachmentState cba_ov{};
        cba_ov.colorWriteMask      = vk::VK_COLOR_COMPONENT_ALL;
        cba_ov.blendEnable         = vk::VK_TRUE;
        cba_ov.srcColorBlendFactor = vk::VK_BLEND_FACTOR_SRC_ALPHA;
        cba_ov.dstColorBlendFactor = vk::VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba_ov.colorBlendOp        = vk::VK_BLEND_OP_ADD;
        cba_ov.srcAlphaBlendFactor = vk::VK_BLEND_FACTOR_ONE;
        cba_ov.dstAlphaBlendFactor = vk::VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        cba_ov.alphaBlendOp        = vk::VK_BLEND_OP_ADD;
        vk::VkPipelineColorBlendStateCreateInfo cb_ov{vk::VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, nullptr, 0u, vk::VK_FALSE, 0u, 1u, &cba_ov, {0,0,0,0}};

        vk::VkGraphicsPipelineCreateInfo gpci{};
        gpci.sType = vk::VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
        gpci.stageCount = 2u; gpci.pStages = gx_stages;
        gpci.pVertexInputState = &vis; gpci.pInputAssemblyState = &ias;
        gpci.pViewportState = &vps; gpci.pRasterizationState = &rs;
        gpci.pMultisampleState = &ms; gpci.pDepthStencilState = &ds;
        gpci.pColorBlendState = &cb_ov; gpci.pDynamicState = &dys;
        gpci.layout = impl_->gx_pl; gpci.renderPass = out_rp;
        if (impl_->vk.vkCreateGraphicsPipelines(impl_->device, nullptr, 1u, &gpci, nullptr, &impl_->overlay_pipeline) != vk::VK_SUCCESS) {
            err_msg = "Failed to create Vulkan overlay pipeline.";
            return false;
        }

        // FXAA & Blit pipelines (vertex-less fullscreen triangle)
        vk::VkPipelineVertexInputStateCreateInfo empty_vis{vk::VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nullptr, 0u, 0u, nullptr, 0u, nullptr};
        vk::VkPipelineColorBlendAttachmentState cba_op{};
        cba_op.colorWriteMask = vk::VK_COLOR_COMPONENT_ALL;
        vk::VkPipelineColorBlendStateCreateInfo cb_op{vk::VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, nullptr, 0u, vk::VK_FALSE, 0u, 1u, &cba_op, {0,0,0,0}};

        vk::VkPipelineShaderStageCreateInfo fx_stages[2]{};
        fx_stages[0] = {vk::VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0u, vk::VK_SHADER_STAGE_VERTEX_BIT, impl_->sm_fxaa_vs, "main", nullptr};
        fx_stages[1] = {vk::VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0u, vk::VK_SHADER_STAGE_FRAGMENT_BIT, impl_->sm_fxaa_fs, "main", nullptr};

        gpci.pStages = fx_stages; gpci.pVertexInputState = &empty_vis;
        gpci.pColorBlendState = &cb_op; gpci.layout = impl_->fxaa_pl;
        if (impl_->vk.vkCreateGraphicsPipelines(impl_->device, nullptr, 1u, &gpci, nullptr, &impl_->fxaa_pipeline) != vk::VK_SUCCESS) {
            err_msg = "Failed to create Vulkan FXAA pipeline.";
            return false;
        }
        fx_stages[1].module = impl_->sm_blit_fs;
        if (impl_->vk.vkCreateGraphicsPipelines(impl_->device, nullptr, 1u, &gpci, nullptr, &impl_->blit_pipeline) != vk::VK_SUCCESS) {
            err_msg = "Failed to create Vulkan Blit pipeline.";
            return false;
        }
    }
    return true;
}

void Win32VulkanHost::destroy_offscreen_efb() {
    if (!impl_ || !impl_->device) return;
    for (int c = 0; c < 3; ++c)
        for (int d = 0; d < 3; ++d)
            for (int b = 0; b < 3; ++b)
                if (impl_->gx_pipelines[c][d][b]) {
                    impl_->vk.vkDestroyPipeline(impl_->device, impl_->gx_pipelines[c][d][b], nullptr);
                    impl_->gx_pipelines[c][d][b] = nullptr;
                }
    for (auto& kv : impl_->gx_dyn_pipelines) {
        if (kv.second) impl_->vk.vkDestroyPipeline(impl_->device, kv.second, nullptr);
    }
    impl_->gx_dyn_pipelines.clear();
    if (impl_->overlay_pipeline) { impl_->vk.vkDestroyPipeline(impl_->device, impl_->overlay_pipeline, nullptr); impl_->overlay_pipeline = nullptr; }
    if (impl_->fxaa_pipeline)    { impl_->vk.vkDestroyPipeline(impl_->device, impl_->fxaa_pipeline, nullptr);    impl_->fxaa_pipeline = nullptr; }
    if (impl_->blit_pipeline)    { impl_->vk.vkDestroyPipeline(impl_->device, impl_->blit_pipeline, nullptr);    impl_->blit_pipeline = nullptr; }
    if (impl_->efb_fb)           { impl_->vk.vkDestroyFramebuffer(impl_->device, impl_->efb_fb, nullptr);        impl_->efb_fb = nullptr; }
    if (impl_->efb_render_pass)  { impl_->vk.vkDestroyRenderPass(impl_->device, impl_->efb_render_pass, nullptr); impl_->efb_render_pass = nullptr; }
    for (auto& kv : impl_->efb_copy_gpu_cache) {
        impl_->erase_desc_cache_for_view(kv.second.view, impl_->pending_retirement);
        impl_->destroy_image(kv.second.img, kv.second.mem, kv.second.view);
    }
    impl_->efb_copy_gpu_cache.clear();
    impl_->destroy_image(impl_->efb_resolved_img, impl_->efb_resolved_mem, impl_->efb_resolved_view);
    impl_->destroy_image(impl_->efb_depth_img, impl_->efb_depth_mem, impl_->efb_depth_view);
    impl_->destroy_image(impl_->efb_msaa_img, impl_->efb_msaa_mem, impl_->efb_msaa_view);
}

bool Win32VulkanHost::pump_messages() {
#ifdef _WIN32
    if (headless_) return !close_requested_;
    return pump_win32_window_messages(static_cast<HWND>(hwnd_), close_requested_);
#else
    return !close_requested_;
#endif
}

void Win32VulkanHost::begin_frame(float clear_r, float clear_g, float clear_b) {
    // Re-assert symmetric 2D ortho bounds on every frame
    active_ortho_bounds_         = compute_frame_symmetric_2d_ortho(cfg_.aspect_ratio, active_ortho_proj_);
    pending_clear_color_[0]      = clear_r;
    pending_clear_color_[1]      = clear_g;
    pending_clear_color_[2]      = clear_b;
    pending_clear_color_[3]      = 1.0f;
    render_attempted_this_frame_ = false;
    batches_rendered_this_frame_ = false;
    last_rendered_batches_       = 0u;
    last_rendered_triangles_     = 0u;
    if (impl_) {
        impl_->has_pending_xfb = false;
    }
}

bool Win32VulkanHost::submit_xfb_rgba8(uint32_t width, uint32_t height, const uint8_t* rgba8_pixels, bool display_as_43) {
    if (!initialized_ || !impl_ || !rgba8_pixels || width == 0u || height == 0u) return false;
    if (height > SIZE_MAX / 4u / width || impl_->device_lost) return false;
    const auto fi = impl_->frame_cursor % kMaxFramesInFlight;
    if (!impl_->prepare_slot(fi)) return false;
    auto& slot = impl_->frames[fi];
    if (slot.xfb.view && (slot.xfb.w != width || slot.xfb.h != height)) {
        impl_->erase_desc_cache_for_view(slot.xfb.view, slot);
        slot.retired_textures.push_back(slot.xfb);
        slot.xfb_upload.clear();
        slot.xfb = {};
    }
    if (!impl_->queue_rgba8_upload(width, height, rgba8_pixels, slot.xfb, slot.xfb_upload, slot)) return false;
    impl_->pending_xfb_w             = width;
    impl_->pending_xfb_h             = height;
    impl_->pending_xfb_display_as_43 = display_as_43;
    impl_->has_pending_xfb           = true;
    return true;
}

bool Win32VulkanHost::submit_xfb_yuy2(uint32_t width, uint32_t height, const uint8_t* yuy2_be,
                                      size_t src_byte_len, uint32_t src_stride_bytes, bool display_as_43) {
    if (!initialized_ || !impl_) return false;
    std::vector<uint8_t> rgba;
    if (!convert_gc_xfb_yuy2_to_rgba8(yuy2_be, src_byte_len, width, height, rgba, src_stride_bytes)) {
        return false;
    }
    return submit_xfb_rgba8(width, height, rgba.data(), display_as_43);
}

void Win32VulkanHost::render_frame(const GXFrameData& frame, const TextureDecodeFn& decode_fn) {
    render_attempted_this_frame_ = true;
    (void)render_frame_impl(frame, decode_fn, false);
}

bool Win32VulkanHost::render_efb_and_capture(const GXFrameData& frame, const TextureDecodeFn& decode_fn,
                                            uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba) {
    return render_frame_impl(frame, decode_fn, true, 0u) && capture_framebuffer_impl(out_w, out_h, out_rgba, true);
}

bool Win32VulkanHost::copy_efb_to_gpu_texture(const GXBoundTexture& target, const GXFrameData& frame,
                                              const TextureDecodeFn& decode_fn) {
    if (!target.data_vaddr || !initialized_ || !impl_ || !impl_->device || impl_->device_lost) return false;
    if (!render_frame_impl(frame, decode_fn, true, target.data_vaddr)) return false;
    auto& copy = impl_->efb_copy_gpu_cache.at(target.data_vaddr);
    copy.guest_width = target.width;
    copy.guest_height = target.height;
    copy.guest_format = target.format;
    efb_copy_vaddrs_.insert(target.data_vaddr);
    return true;
}

bool Win32VulkanHost::render_frame_impl(const GXFrameData& frame, const TextureDecodeFn& decode_fn, bool efb_only,
                                        uint32_t efb_copy_dst_vaddr) {
    if (!initialized_ || !impl_ || !impl_->device || impl_->device_lost) return false;
    const bool use_swapchain = !headless_ && !efb_only;
    if (!efb_only && impl_->frame_submitted) return false;
#ifdef _WIN32
    if (use_swapchain && hwnd_ && IsIconic(static_cast<HWND>(hwnd_))) return false;
#endif

    auto& cursor = efb_only ? impl_->copy_cursor : impl_->frame_cursor;
    const uint32_t fi = efb_only ? kMaxFramesInFlight + cursor % kCopySlots : cursor % kMaxFramesInFlight;
    FrameSlot& slot = impl_->frames[fi];
    if (!impl_->prepare_slot(fi)) return false;
    // A previous acquire/record failure may have left cache images awaiting
    // upload. Finish those transfers before another lane reuses their staging.
    if (!impl_->scratch_pending_uploads.empty()) {
        finish_desktop_present();
        if (!impl_->submit_one_time_commands([&](vk::VkCommandBuffer cmd) {
                impl_->record_pending_uploads(cmd, impl_->scratch_pending_uploads);
            })) return false;
        impl_->scratch_pending_uploads.clear();
    }
    ++impl_->cache_frame_tick;

    if (use_swapchain) {
        if (impl_->sync_guard.is_minimized()) return false;
        if (impl_->swapchain_dirty || !impl_->swapchain || impl_->sync_guard.needs_swapchain_recreate()) {
            const uint32_t rw = (impl_->pending_resize_w > 0u) ? impl_->pending_resize_w : output_width_;
            const uint32_t rh = (impl_->pending_resize_h > 0u) ? impl_->pending_resize_h : output_height_;
            impl_->swapchain_dirty = false;
            if (!recreate_swapchain_for_resize(rw, rh) || !impl_->swapchain) {
                impl_->swapchain_dirty = true;
                return false;
            }
        }
    }

    if (!efb_only) last_disp_gamma_ = frame.disp_copy_gamma;
    const float src_x = static_cast<float>(frame.disp_copy_src[0]);
    const float src_y = static_cast<float>(frame.disp_copy_src[1]);
    const float src_w = static_cast<float>((std::max)(16u, static_cast<uint32_t>(frame.disp_copy_src[2])));
    const float src_h = static_cast<float>((std::max)(16u, static_cast<uint32_t>(frame.disp_copy_src[3])));

    auto& pending_uploads  = impl_->scratch_pending_uploads;
    auto& all_verts        = impl_->scratch_all_verts;
    auto& all_indices      = impl_->scratch_all_indices;
    auto& prepared_batches = impl_->scratch_prepared_batches;
    all_verts.clear();
    all_indices.clear();
    prepared_batches.clear();
    using PreparedBatch = Impl::PreparedBatch;

    const size_t scene_slots = (std::min)(frame.draw_batches.size(), kMaxGxUboSlotsPerFrame - 2u) + 2u;
    if (!impl_->ensure_scene_buffer(slot, scene_slots)) return false;
    uint32_t ubo_slot_cursor = 0u;
    auto write_ubo = [&](const GXSceneConstantsCPU& cdata) -> uint32_t {
        const uint32_t byte_off = ubo_slot_cursor++ * static_cast<uint32_t>(kGxUboStride);
        std::memcpy(static_cast<uint8_t*>(slot.scene.mapped) + byte_off, &cdata, sizeof(cdata));
        return byte_off;
    };

    // If an XFB boot/test frame was submitted, upload it and emit a fullscreen quad batch first
    if (!efb_only && impl_->has_pending_xfb && !slot.xfb_upload.empty()) {
        const float xw = static_cast<float>(impl_->pending_xfb_w);
        const float xh = static_cast<float>(impl_->pending_xfb_h);
        const uint32_t vb = static_cast<uint32_t>(all_verts.size());
        const uint32_t ib = static_cast<uint32_t>(all_indices.size());
        all_verts.push_back({{0.0f, 0.0f, 0.0f}, {0,0,1}, {1,1,1,1}, {0.0f, 0.0f}});
        all_verts.push_back({{xw,   0.0f, 0.0f}, {0,0,1}, {1,1,1,1}, {1.0f, 0.0f}});
        all_verts.push_back({{xw,   xh,   0.0f}, {0,0,1}, {1,1,1,1}, {1.0f, 1.0f}});
        all_verts.push_back({{0.0f, xh,   0.0f}, {0,0,1}, {1,1,1,1}, {0.0f, 1.0f}});
        all_indices.insert(all_indices.end(), {vb+0u, vb+1u, vb+2u, vb+0u, vb+2u, vb+3u});

        GXSceneConstantsCPU cdata{};
        fill_ortho_rect(cdata.uProjection, 0.0f, 0.0f, xw, xh);
        cdata.uModelView[0][0] = cdata.uModelView[1][1] = cdata.uModelView[2][2] = cdata.uModelView[3][3] = 1.0f;
        cdata.uTevColor0[0] = cdata.uTevColor0[1] = cdata.uTevColor0[2] = cdata.uTevColor0[3] = 1.0f;
        cdata.uKonstColor[0] = cdata.uKonstColor[1] = cdata.uKonstColor[2] = cdata.uKonstColor[3] = 1.0f;
        cdata.uViewportSize[0] = static_cast<float>(efb_width_);
        cdata.uViewportSize[1] = static_cast<float>(efb_height_);
        cdata.uTevMode  = 3u; // Replace
        cdata.uTevScale = 1.0f;

        const HostViewportRect eb = compute_xfb_efb_rect(
            efb_width_, efb_height_, impl_->pending_xfb_w, impl_->pending_xfb_h, impl_->pending_xfb_display_as_43);
        PreparedBatch pb{};
        pb.pipe         = impl_->gx_pipelines[0][0][0];
        pb.desc         = impl_->get_or_alloc_gx_desc_set(slot, slot.xfb.view, impl_->sampler_linear_clamp,
                                                          impl_->default_white_tex.view, impl_->sampler_linear_clamp, 9u, 9u);
        pb.ubo_dyn_off  = write_ubo(cdata);
        pb.index_offset = ib;
        pb.index_count  = 6u;
        pb.vp           = {eb.x, eb.y + eb.height, eb.width, -eb.height, 0.0f, 1.0f};
        if (impl_->pending_xfb_display_as_43) {
            const int32_t sx0 = static_cast<int32_t>((std::max)(0.0f, eb.x));
            const int32_t sy0 = static_cast<int32_t>((std::max)(0.0f, eb.y));
            const uint32_t sw = static_cast<uint32_t>((std::min)(static_cast<float>(efb_width_), eb.x + eb.width + 0.5f)) - static_cast<uint32_t>(sx0);
            const uint32_t sh = static_cast<uint32_t>((std::min)(static_cast<float>(efb_height_), eb.y + eb.height + 0.5f)) - static_cast<uint32_t>(sy0);
            pb.sc = {{sx0, sy0}, {sw, sh}};
        } else {
            pb.sc = {{0, 0}, {efb_width_, efb_height_}};
        }
        if (pb.desc) prepared_batches.push_back(pb);
    }

    const bool direct_geometry = all_verts.empty() && (efb_only || frame.overlay_texts.empty());
    size_t direct_vertices = 0u, direct_indices = 0u;
    // Append GX 3D/2D frame geometry
    if (!frame.vertices.empty() && !frame.indices.empty() && !frame.draw_batches.empty()) {
        const uint32_t v_base = static_cast<uint32_t>(all_verts.size());
        const uint32_t i_base = static_cast<uint32_t>(all_indices.size());
        const size_t v_cnt = (std::min)(frame.vertices.size(), kHostMaxDynamicVertices - all_verts.size());
        const size_t i_cnt = (std::min)(frame.indices.size(), kHostMaxDynamicIndices - all_indices.size());
        if (direct_geometry) {
            direct_vertices = v_cnt;
            direct_indices = i_cnt;
        } else {
            all_verts.insert(all_verts.end(), frame.vertices.begin(), frame.vertices.begin() + static_cast<ptrdiff_t>(v_cnt));
            for (size_t k = 0u; k < i_cnt; ++k) all_indices.push_back(v_base + frame.indices[k]);
        }

        mark_film_bands(frame, v_cnt, i_cnt, src_x, src_y, src_w, src_h, impl_->film_tiles, impl_->film_batches);
        size_t blur_end = 0;
        for (size_t batch_index = 0; batch_index < frame.draw_batches.size(); ++batch_index) {
            const auto& batch = frame.draw_batches[batch_index];
            if (ubo_slot_cursor >= scene_slots - 1u) break;
            if (!gx_batch_indices_fit(batch, frame.indices.data(), i_cnt, v_cnt, v_cnt != frame.vertices.size()) ||
                batch.cull_mode == 3u || batch.alpha_compare.is_always_fail()) continue;
            bool bound_copy = false;
            const uint32_t ci = (batch.cull_mode <= 2u) ? batch.cull_mode : 0u;
            const uint32_t di = !batch.z_enable ? 0u : (batch.z_write ? 2u : 1u);

            const uint32_t sidx0 = ((batch.texture.wrap_s <= 2u) ? batch.texture.wrap_s : 1u) * 3u +
                                   ((batch.texture.wrap_t <= 2u) ? batch.texture.wrap_t : 1u);
            vk::VkImageView view0 = batch.has_texture
                ? impl_->get_or_create_gc_texture(batch.texture, batch.tlut, decode_fn, pending_uploads, slot, bound_copy)
                : impl_->default_white_tex.view;
            vk::VkImageView view1 = impl_->default_white_tex.view;
            uint32_t sidx1 = 4u;
            if (batch.has_stage1_tex) {
                sidx1 = ((batch.stage1_texture.wrap_s <= 2u) ? batch.stage1_texture.wrap_s : 1u) * 3u +
                        ((batch.stage1_texture.wrap_t <= 2u) ? batch.stage1_texture.wrap_t : 1u);
                view1 = impl_->get_or_create_gc_texture(batch.stage1_texture, batch.stage1_tlut, decode_fn, pending_uploads, slot, bound_copy);
            }

            // A cached copy has the aspect of the host EFB even when GX draws only
            // the letterbox interior. Viewport and scissor still clip the guest quad.
            const bool feedback = batch.proj_type == 1u && bound_copy;
            if (feedback && !impl_->logged_feedback) {
                impl_->logged_feedback = true;
                ngc::global_logger().logf(ngc::LogLevel::Info, "GX_COPY",
                    "Fullscreen feedback viewport %ux%u, guest %.0fx%.0f, first UV %.4f %.4f",
                    efb_width_, efb_height_, src_w, src_h, frame.vertices[frame.indices[batch.index_offset]].uv0[0],
                    frame.vertices[frame.indices[batch.index_offset]].uv0[1]);
            }
            if (feedback && cfg_.disable_copy_deflicker) {
                if (batch_index >= blur_end && has_four_offset_copy_taps(frame, batch_index, v_cnt, i_cnt,
                                                                         src_x, src_y, src_w, src_h))
                    blur_end = batch_index + 4u;
                if (batch_index < blur_end) continue;
            }
            const bool full_efb = feedback || impl_->film_batches[batch_index] || should_ortho_batch_fill_efb(
                batch, frame.vertices.data(), v_cnt, frame.indices.data(), i_cnt,
                src_x, src_y, src_w, src_h);
            const HostViewportRect eb = compute_2d_ortho_efb_bounds(efb_width_, efb_height_, full_efb);
            const float sx = eb.width / src_w;
            const float sy = eb.height / src_h;

            const auto cdata = make_gx_scene_constants(batch, src_x, src_y, src_w, src_h, efb_width_, efb_height_);

            const float vx = eb.x + (batch.viewport[0] - src_x) * sx;
            const float vy = eb.y + (batch.viewport[1] - src_y) * sy;
            const float vw = (batch.viewport[2] > 0.0f) ? (batch.viewport[2] * sx) : eb.width;
            const float vh = (batch.viewport[3] > 0.0f) ? (batch.viewport[3] * sy) : eb.height;

            float vp_min_z = std::clamp(batch.viewport[4], 0.0f, 1.0f);
            float vp_max_z = std::clamp(batch.viewport[5], vp_min_z, 1.0f);
            if (vp_max_z <= vp_min_z) { vp_min_z = 0.0f; vp_max_z = 1.0f; }

            const int32_t raw_sx = static_cast<int32_t>(batch.scissor[0]) - static_cast<int32_t>(frame.disp_copy_src[0]);
            const int32_t raw_sy = static_cast<int32_t>(batch.scissor[1]) - static_cast<int32_t>(frame.disp_copy_src[1]);
            const uint32_t raw_sw = (batch.scissor[2] > 0u) ? batch.scissor[2] : static_cast<uint32_t>(src_w);
            const uint32_t raw_sh = (batch.scissor[3] > 0u) ? batch.scissor[3] : static_cast<uint32_t>(src_h);
            const int32_t sc_left   = static_cast<int32_t>(std::clamp(eb.x + static_cast<float>(raw_sx) * sx, 0.0f, static_cast<float>(efb_width_)));
            const int32_t sc_top    = static_cast<int32_t>(std::clamp(eb.y + static_cast<float>(raw_sy) * sy, 0.0f, static_cast<float>(efb_height_)));
            const int32_t sc_right  = static_cast<int32_t>(std::clamp(eb.x + static_cast<float>(raw_sx + static_cast<int32_t>(raw_sw)) * sx + 0.5f, static_cast<float>(sc_left), static_cast<float>(efb_width_)));
            const int32_t sc_bottom = static_cast<int32_t>(std::clamp(eb.y + static_cast<float>(raw_sy + static_cast<int32_t>(raw_sh)) * sy + 0.5f, static_cast<float>(sc_top), static_cast<float>(efb_height_)));
            const uint32_t sc_w = static_cast<uint32_t>((std::max)(0, sc_right - sc_left));
            const uint32_t sc_h = static_cast<uint32_t>((std::max)(0, sc_bottom - sc_top));

            const vk::VkPipeline batch_pipe = impl_->get_or_create_gx_pipeline(ci, di, batch);
            PreparedBatch pb{};
            if (!batch_pipe) continue;
            pb.pipe         = batch_pipe;
            pb.desc         = impl_->get_or_alloc_gx_desc_set(slot, view0, impl_->samplers[sidx0], view1, impl_->samplers[sidx1], sidx0, sidx1);
            pb.ubo_dyn_off  = write_ubo(cdata);
            pb.index_offset = i_base + batch.index_offset;
            pb.index_count  = batch.index_count;
            pb.vp           = {vx, vy + vh, vw, -vh, vp_min_z, vp_max_z};
            pb.sc           = {{sc_left, sc_top}, {sc_w, sc_h}};
            if (pb.desc) prepared_batches.push_back(pb);
        }
    }

    // Prepare comic UTF-8 overlay text quads using shared clamp_overlay_text_rect for D3D11 parity.
    // DEC-022: pre-rendered 4:3 FMV/fixed-card frames isolate inside a centered 4:3 pillarbox viewport + scissor,
    // while live 3D gameplay expands across the full configured widescreen viewport.
    const bool is_masked_43_fmv =
        (active_surface_ == PresentationSurfaceKind::PrerenderedFmvMovie ||
         active_surface_ == PresentationSurfaceKind::FixedAspectCard2D) ||
        (impl_->has_pending_xfb && impl_->pending_xfb_display_as_43 && frame.draw_batches.empty());
    const PresentationSurfaceKind effective_surface = is_masked_43_fmv
        ? PresentationSurfaceKind::PrerenderedFmvMovie
        : active_surface_;
    const bool blit_to_swapchain = use_swapchain && impl_->composite_fb;
    const uint32_t pass_w = blit_to_swapchain ? impl_->composite_w : output_width_;
    const uint32_t pass_h = blit_to_swapchain ? impl_->composite_h : output_height_;
    const MaskedPillarboxViewport out_mask_vp = compute_surface_mask_viewport(
        effective_surface, cfg_.aspect_ratio, pass_w, pass_h);
    const HostViewportRect out_rect = out_mask_vp.content_vp;
    const vk::VkRect2D out_scissor = is_masked_43_fmv
        ? vk::VkRect2D{{static_cast<int32_t>(out_mask_vp.scissor[0]), static_cast<int32_t>(out_mask_vp.scissor[1])},
                       {out_mask_vp.scissor[2], out_mask_vp.scissor[3]}}
        : vk::VkRect2D{{0, 0}, {pass_w, pass_h}};
    auto& ov_items = impl_->scratch_ov_items;
    ov_items.clear();
    uint32_t ov_ubo_dyn_off = 0u;
    if (!efb_only && !frame.overlay_texts.empty()) {
        GXSceneConstantsCPU ov_cb{};
        fill_centered_43_overlay_ortho_rect(ov_cb.uProjection, src_x, src_y, src_w, src_h, out_rect.width, out_rect.height);
        ov_cb.uModelView[0][0] = ov_cb.uModelView[1][1] = ov_cb.uModelView[2][2] = ov_cb.uModelView[3][3] = 1.0f;
        ov_cb.uTevColor0[0] = ov_cb.uTevColor0[1] = ov_cb.uTevColor0[2] = ov_cb.uTevColor0[3] = 1.0f;
        ov_cb.uKonstColor[0] = ov_cb.uKonstColor[1] = ov_cb.uKonstColor[2] = ov_cb.uKonstColor[3] = 1.0f;
        ov_cb.uViewportSize[0] = out_rect.width;
        ov_cb.uViewportSize[1] = out_rect.height;
        ov_cb.uTevMode  = 0u;
        ov_cb.uTevScale = 1.0f;
        ov_ubo_dyn_off  = write_ubo(ov_cb);

        auto push_ov_quad = [&](vk::VkDescriptorSet ds, float x, float y, float w, float h, float r, float g, float b, float a) {
            if (all_verts.size() + 4u > kHostMaxDynamicVertices || all_indices.size() + 6u > kHostMaxDynamicIndices) return;
            const uint32_t vb = static_cast<uint32_t>(all_verts.size());
            const uint32_t ib = static_cast<uint32_t>(all_indices.size());
            all_verts.push_back({{x,     y,     0.1f}, {0,0,1}, {r,g,b,a}, {0.0f, 0.0f}});
            all_verts.push_back({{x + w, y,     0.1f}, {0,0,1}, {r,g,b,a}, {1.0f, 0.0f}});
            all_verts.push_back({{x + w, y + h, 0.1f}, {0,0,1}, {r,g,b,a}, {1.0f, 1.0f}});
            all_verts.push_back({{x,     y + h, 0.1f}, {0,0,1}, {r,g,b,a}, {0.0f, 1.0f}});
            all_indices.insert(all_indices.end(), {vb+0u, vb+1u, vb+2u, vb+0u, vb+2u, vb+3u});
            ov_items.push_back({ds, ib});
        };

        for (const auto& item : frame.overlay_texts) {
            int tw = 0, th = 0;
            vk::VkImageView tv = impl_->get_or_create_text_texture(item.text, tw, th, pending_uploads, slot);
            if (!tv || tw <= 0 || th <= 0) continue;
            vk::VkDescriptorSet ds = impl_->get_or_alloc_gx_desc_set(slot, 
                tv, impl_->sampler_linear_clamp, impl_->default_white_tex.view, impl_->sampler_linear_clamp, 9u, 9u);
            if (!ds) continue;
            const float w = static_cast<float>(tw) * item.scale;
            const float h = static_cast<float>(th) * item.scale;
            const ClampedTextPlacement cl = clamp_overlay_text_rect(item.x, item.y, w, h, src_x, src_y, src_w, src_h);
            const float r = ((item.rgba >> 24u) & 0xFFu) / 255.0f;
            const float g = ((item.rgba >> 16u) & 0xFFu) / 255.0f;
            const float b = ((item.rgba >> 8u)  & 0xFFu) / 255.0f;
            const float a = (item.rgba & 0xFFu) / 255.0f;
            if (impl_->default_white_tex.view) {
                vk::VkDescriptorSet bg_ds = impl_->get_or_alloc_gx_desc_set(slot, 
                    impl_->default_white_tex.view, impl_->sampler_linear_clamp,
                    impl_->default_white_tex.view, impl_->sampler_linear_clamp, 9u, 9u);
                if (bg_ds) {
                    const float pad_x = 14.0f;
                    const float pad_y = 12.0f;
                    const float bx = (std::max)(src_x, cl.x - pad_x);
                    const float by = (std::max)(src_y, cl.y - pad_y);
                    const float br = (std::min)(src_x + src_w, cl.x + cl.w + pad_x);
                    const float bb = (std::min)(src_y + src_h, cl.y + cl.h + pad_y);
                    push_ov_quad(bg_ds, bx, by, (std::max)(1.0f, br - bx), (std::max)(1.0f, bb - by), 0.04f, 0.05f, 0.09f, a * 0.90f);
                }
            }
            push_ov_quad(ds, cl.x + 1.5f, cl.y + 1.5f, cl.w, cl.h, 0.0f, 0.0f, 0.0f, a * 0.85f);
            push_ov_quad(ds, cl.x, cl.y, cl.w, cl.h, r, g, b, a);
        }
    }

    const size_t vb_bytes = (direct_geometry ? direct_vertices : all_verts.size()) * sizeof(GXVertex);
    const size_t ib_bytes = (direct_geometry ? direct_indices : all_indices.size()) * sizeof(uint32_t);
    if (vb_bytes && ib_bytes) {
        if (!impl_->ensure_frame_dyn_buffers(slot, vb_bytes, ib_bytes)) {
            return false;
        }
        std::memcpy(slot.dyn_vb_mapped, direct_geometry ? frame.vertices.data() : all_verts.data(), vb_bytes);
        std::memcpy(slot.dyn_ib_mapped, direct_geometry ? frame.indices.data() : all_indices.data(), ib_bytes);
    }

    if (!efb_only) {
        FxaaConstantsCPU fc{};
        fc.uInvScreenSize[0] = 1.0f / static_cast<float>((std::max)(1u, efb_width_));
        fc.uInvScreenSize[1] = 1.0f / static_cast<float>((std::max)(1u, efb_height_));
        fc.uSubpixQuality    = fxaa_subpix_quality();
        fc.uEdgeThreshold    = fxaa_edge_threshold();
        fc.uBrightness       = std::clamp(cfg_.brightness, 0.50f, 2.00f);
        fc.uGamma            = resolve_disp_gamma_value(last_disp_gamma_);
        std::memcpy(slot.fxaa_ubo_mapped, &fc, sizeof(fc));
    }

    // Record command buffer
    vk::VkCommandBuffer cmd = slot.cmd_buf;
    vk::VkCommandBufferBeginInfo cbbi{vk::VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, vk::VK_COMMAND_BUFFER_USAGE_ONE_TIME_BIT, nullptr};
    if (impl_->vk.vkResetCommandBuffer(cmd, 0u) != vk::VK_SUCCESS ||
        impl_->vk.vkBeginCommandBuffer(cmd, &cbbi) != vk::VK_SUCCESS) return false;

    uint32_t img_idx = 0u;
    if (use_swapchain) {
        finish_desktop_present();
        if (impl_->device_lost || impl_->swapchain_dirty) return false;
        if (impl_->vk.vkResetFences(impl_->device, 1u, &slot.acquire_fence) != vk::VK_SUCCESS ||
            !impl_->sync_guard.begin_acquire(fi)) {
            return false;
        }
        const auto acquire_start = impl_->trace_start();
        const vk::VkResult acq = impl_->vk.vkAcquireNextImageKHR(
            impl_->device, impl_->swapchain, impl_->sync_guard.config().acquire_timeout_ns,
            slot.image_available_sem, slot.acquire_fence, &img_idx);
        if (impl_->trace_wsi) impl_->acquire_time += Impl::Clock::now() - acquire_start;
        VjV11AcquireStatus acq_status = VjV11AcquireStatus::Timeout;
        if (acq == vk::VK_SUCCESS) {
            acq_status = VjV11AcquireStatus::Success;
        } else if (acq == vk::VK_SUBOPTIMAL_KHR) {
            acq_status = VjV11AcquireStatus::Suboptimal;
            impl_->swapchain_dirty = true;
        } else if (acq == vk::VK_ERROR_OUT_OF_DATE_KHR) {
            acq_status = VjV11AcquireStatus::OutOfDate;
            impl_->swapchain_dirty = true;
        } else if (static_cast<int>(acq) == -4) {
            impl_->device_lost = true;
            acq_status = VjV11AcquireStatus::DeviceLost;
            impl_->swapchain_dirty = true;
        }
        if (!impl_->sync_guard.complete_acquire(acq_status, img_idx)) {
            if (acq != vk::VK_ERROR_OUT_OF_DATE_KHR) {
                ngc::global_logger().logf(ngc::LogLevel::Warn, "gfx.vulkan", "vkAcquireNextImageKHR returned %d; skipping frame.", static_cast<int>(acq));
            }
            return false;
        }
    }

    auto abort_submission = [&](vk::VkResult result) {
        impl_->device_lost = static_cast<int>(result) == -4;
        if (use_swapchain) {
            slot.acquire_aborted = true;
            impl_->sync_guard.abort_acquired_frame();
        }
        return false;
    };

    if (!pending_uploads.empty()) {
        impl_->record_pending_uploads(cmd, pending_uploads);
    }

    if (!efb_only && impl_->has_pending_xfb)
        impl_->record_pending_uploads(cmd, slot.xfb_upload);

    // Pass 1: EFB
    vk::VkClearValue efb_clears[2]{};
    for (size_t channel = 0u; channel < 4u; ++channel) {
        efb_clears[0].color.float32[channel] = (efb_only || render_attempted_this_frame_)
            ? static_cast<float>(frame.clear_rgba[channel]) / 255.0f
            : pending_clear_color_[channel];
    }
    efb_clears[1].depthStencil     = {1.0f, 0u};

    vk::VkRenderPassBeginInfo efb_rpbi{};
    efb_rpbi.sType           = vk::VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    efb_rpbi.renderPass      = impl_->efb_render_pass;
    efb_rpbi.framebuffer     = impl_->efb_fb;
    efb_rpbi.renderArea      = {{0, 0}, {efb_width_, efb_height_}};
    efb_rpbi.clearValueCount = 2u;
    efb_rpbi.pClearValues    = efb_clears;
    impl_->vk.vkCmdBeginRenderPass(cmd, &efb_rpbi, vk::VK_SUBPASS_CONTENTS_INLINE);

    if (!prepared_batches.empty()) {
        const vk::VkDeviceSize vb_off = 0u;
        impl_->vk.vkCmdBindVertexBuffers(cmd, 0u, 1u, &slot.dyn_vb, &vb_off);
        impl_->vk.vkCmdBindIndexBuffer(cmd, slot.dyn_ib, 0u, vk::VK_INDEX_TYPE_UINT32);
        const PreparedBatch* previous = nullptr;
        for (const auto& pb : prepared_batches) {
            if (!previous || previous->pipe != pb.pipe) impl_->vk.vkCmdBindPipeline(cmd, 0u, pb.pipe);
            if (!previous || std::memcmp(&previous->vp, &pb.vp, sizeof(pb.vp)) != 0)
                impl_->vk.vkCmdSetViewport(cmd, 0u, 1u, &pb.vp);
            if (!previous || std::memcmp(&previous->sc, &pb.sc, sizeof(pb.sc)) != 0)
                impl_->vk.vkCmdSetScissor(cmd, 0u, 1u, &pb.sc);
            previous = &pb;
            impl_->vk.vkCmdBindDescriptorSets(cmd, 0u, impl_->gx_pl, 0u, 1u, &pb.desc, 1u, &pb.ubo_dyn_off);
            impl_->vk.vkCmdDrawIndexed(cmd, pb.index_count, 1u, pb.index_offset, 0, 0u);
        }
    }
    impl_->vk.vkCmdEndRenderPass(cmd);

    // GPU-resident EFB-to-Texture copy (0 CPU readback, 0 tile encode/decode, pipelined in same command buffer)
    CachedTexture* recorded_copy = nullptr;
    if (efb_only && efb_copy_dst_vaddr != 0u) {
        vk::VkImage src_img = impl_->efb_resolved_img
            ? impl_->efb_resolved_img
            : ((impl_->cached_efb_samples == vk::VK_SAMPLE_COUNT_1_BIT) ? impl_->efb_msaa_img : nullptr);
        if (src_img && efb_width_ > 0u && efb_height_ > 0u) {
            CachedTexture& dst = impl_->efb_copy_gpu_cache[efb_copy_dst_vaddr];
            if (!dst.view || dst.w != efb_width_ || dst.h != efb_height_) {
                if (dst.img) {
                    impl_->erase_desc_cache_for_view(dst.view, slot);
                    slot.retired_textures.push_back(dst);
                    dst = {};
                }
                if (impl_->create_image_2d(
                        efb_width_, efb_height_, vk::VK_FORMAT_R8G8B8A8_UNORM, vk::VK_SAMPLE_COUNT_1_BIT,
                        vk::VK_IMAGE_USAGE_TRANSFER_DST_BIT | vk::VK_IMAGE_USAGE_SAMPLED_BIT,
                        vk::VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, dst.img, dst.mem)) {
                    dst.view = impl_->create_image_view_2d(dst.img, vk::VK_FORMAT_R8G8B8A8_UNORM, vk::VK_IMAGE_ASPECT_COLOR_BIT);
                    dst.w = efb_width_;
                    dst.h = efb_height_;
                    dst.byte_size = static_cast<size_t>(efb_width_) * static_cast<size_t>(efb_height_) * 4u;
                    dst.last_used_frame = ++impl_->texture_use_tick;
                }
            }
            if (dst.img && dst.view) {
                recorded_copy = &dst;
                impl_->cmd_barrier_image(cmd, src_img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                                         vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                         vk::VK_ACCESS_SHADER_READ_BIT, kVkAccessTransferReadBit,
                                         vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, vk::VK_PIPELINE_STAGE_TRANSFER_BIT);
                impl_->cmd_barrier_image(cmd, dst.img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                                         dst.copy_ready ? vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : vk::VK_IMAGE_LAYOUT_UNDEFINED,
                                         vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                         dst.copy_ready ? vk::VK_ACCESS_SHADER_READ_BIT : 0u, vk::VK_ACCESS_TRANSFER_WRITE_BIT,
                                         dst.copy_ready ? vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : vk::VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                         vk::VK_PIPELINE_STAGE_TRANSFER_BIT);
                vk::VkImageCopy region{};
                region.srcSubresource.aspectMask = vk::VK_IMAGE_ASPECT_COLOR_BIT;
                region.srcSubresource.layerCount = 1u;
                region.dstSubresource.aspectMask = vk::VK_IMAGE_ASPECT_COLOR_BIT;
                region.dstSubresource.layerCount = 1u;
                region.extent                    = {efb_width_, efb_height_, 1u};
                impl_->vk.vkCmdCopyImage(cmd, src_img, vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                         dst.img, vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1u, &region);
                impl_->cmd_barrier_image(cmd, src_img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                                         vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                         kVkAccessTransferReadBit, vk::VK_ACCESS_SHADER_READ_BIT,
                                         vk::VK_PIPELINE_STAGE_TRANSFER_BIT, vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
                impl_->cmd_barrier_image(cmd, dst.img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                                         vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                         vk::VK_ACCESS_TRANSFER_WRITE_BIT, vk::VK_ACCESS_SHADER_READ_BIT,
                                         vk::VK_PIPELINE_STAGE_TRANSFER_BIT, vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            }
        }
    }

    // Pass 2: FXAA/Blit + Overlays onto output (headless image or swapchain)
    if (!efb_only) {
        vk::VkClearValue sc_clear{};
        sc_clear.color.float32[3] = 1.0f;
        vk::VkRenderPassBeginInfo sc_rpbi{};
        sc_rpbi.sType           = vk::VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        sc_rpbi.renderPass      = (headless_ || blit_to_swapchain) ? impl_->capture_render_pass : impl_->present_render_pass;
        sc_rpbi.framebuffer     = (headless_ || blit_to_swapchain) ? impl_->composite_fb : impl_->swapchain_fbs[img_idx];
        sc_rpbi.renderArea      = {{0, 0}, {pass_w, pass_h}};
        sc_rpbi.clearValueCount = 1u;
        sc_rpbi.pClearValues    = &sc_clear;
        impl_->vk.vkCmdBeginRenderPass(cmd, &sc_rpbi, vk::VK_SUBPASS_CONTENTS_INLINE);

        vk::VkViewport out_vp{out_rect.x, out_rect.y + out_rect.height, out_rect.width, -out_rect.height, 0.0f, 1.0f};
        impl_->vk.vkCmdSetViewport(cmd, 0u, 1u, &out_vp);
        impl_->vk.vkCmdSetScissor(cmd, 0u, 1u, &out_scissor);

        const bool use_fxaa = (cfg_.enable_fxaa || cfg_.msaa_mode == AntiAliasingMode::FXAA);
        impl_->vk.vkCmdBindPipeline(cmd, 0u, use_fxaa ? impl_->fxaa_pipeline : impl_->blit_pipeline);
        impl_->vk.vkCmdBindDescriptorSets(cmd, 0u, impl_->fxaa_pl, 0u, 1u, &slot.fxaa_desc_set, 0u, nullptr);
        impl_->vk.vkCmdDraw(cmd, 3u, 1u, 0u, 0u);

        if (!ov_items.empty()) {
            const vk::VkDeviceSize vb_off = 0u;
            impl_->vk.vkCmdBindPipeline(cmd, 0u, impl_->overlay_pipeline);
            impl_->vk.vkCmdBindVertexBuffers(cmd, 0u, 1u, &slot.dyn_vb, &vb_off);
            impl_->vk.vkCmdBindIndexBuffer(cmd, slot.dyn_ib, 0u, vk::VK_INDEX_TYPE_UINT32);
            for (const auto& oi : ov_items) {
                impl_->vk.vkCmdBindDescriptorSets(cmd, 0u, impl_->gx_pl, 0u, 1u, &oi.desc_set, 1u, &ov_ubo_dyn_off);
                impl_->vk.vkCmdDrawIndexed(cmd, 6u, 1u, oi.idx_off, 0, 0u);
            }
        }
        impl_->vk.vkCmdEndRenderPass(cmd);
    }
    if (blit_to_swapchain) {
        const auto image = impl_->swapchain_images[img_idx];
        impl_->cmd_barrier_image(cmd, image, vk::VK_IMAGE_ASPECT_COLOR_BIT, vk::VK_IMAGE_LAYOUT_UNDEFINED,
            vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0u, vk::VK_ACCESS_TRANSFER_WRITE_BIT,
            vk::VK_PIPELINE_STAGE_TRANSFER_BIT, vk::VK_PIPELINE_STAGE_TRANSFER_BIT);
        vk::VkImageBlit region{};
        region.srcSubresource = {vk::VK_IMAGE_ASPECT_COLOR_BIT, 0u, 0u, 1u};
        region.dstSubresource = region.srcSubresource;
        region.srcOffsets[1] = {static_cast<int32_t>(pass_w), static_cast<int32_t>(pass_h), 1};
        region.dstOffsets[1] = {static_cast<int32_t>(output_width_), static_cast<int32_t>(output_height_), 1};
        impl_->vk.vkCmdBlitImage(cmd, impl_->composite_img, vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            image, vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1u, &region, vk::VK_FILTER_LINEAR);
        impl_->cmd_barrier_image(cmd, image, vk::VK_IMAGE_ASPECT_COLOR_BIT, vk::VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            vk::VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, vk::VK_ACCESS_TRANSFER_WRITE_BIT, 0u,
            vk::VK_PIPELINE_STAGE_TRANSFER_BIT, vk::VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    }
    const auto end_result = impl_->vk.vkEndCommandBuffer(cmd);
    if (end_result != vk::VK_SUCCESS) return abort_submission(end_result);

    const auto reset_result = impl_->vk.vkResetFences(impl_->device, 1u, &slot.in_flight_fence);
    if (reset_result != vk::VK_SUCCESS) return abort_submission(reset_result);
    const vk::VkFlags wait_stage = blit_to_swapchain ? vk::VK_PIPELINE_STAGE_TRANSFER_BIT : vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT;
    vk::VkSemaphore sig_sem = nullptr;
    vk::VkSubmitInfo si{};
    si.sType              = vk::VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1u;
    si.pCommandBuffers    = &cmd;
    if (use_swapchain) {
        sig_sem = impl_->render_finished_sems[img_idx];
        si.waitSemaphoreCount   = 1u;
        si.pWaitSemaphores      = &slot.image_available_sem;
        si.pWaitDstStageMask    = &wait_stage;
        si.signalSemaphoreCount = 1u;
        si.pSignalSemaphores    = &sig_sem;
    }
    if (impl_->present_queue == impl_->graphics_queue) finish_desktop_present();
    const vk::VkResult sub_res = impl_->vk.vkQueueSubmit(impl_->graphics_queue, 1u, &si, slot.in_flight_fence);
    if (sub_res != vk::VK_SUCCESS) {
        ngc::global_logger().logf(ngc::LogLevel::Error, "gfx.vulkan", "vkQueueSubmit failed with VkResult=%d", static_cast<int>(sub_res));
        return abort_submission(sub_res);
    }
    slot.fence_pending = true;
    if (!efb_only) slot.xfb_upload.clear();
    if (recorded_copy) recorded_copy->copy_ready = true;
    pending_uploads.clear();
    auto& retired = impl_->pending_retirement;
    slot.retired_descriptors.insert(slot.retired_descriptors.end(), retired.retired_descriptors.begin(), retired.retired_descriptors.end());
    slot.retired_textures.insert(slot.retired_textures.end(), retired.retired_textures.begin(), retired.retired_textures.end());
    retired.retired_descriptors.clear();
    retired.retired_textures.clear();
    if (use_swapchain) (void)impl_->sync_guard.mark_submitted(fi);

    last_rendered_batches_ = prepared_batches.size();
    last_rendered_triangles_ = 0u;
    for (const auto& batch : prepared_batches) last_rendered_triangles_ += batch.index_count / 3u;
    impl_->last_submitted_slot = fi;
    impl_->has_efb_submission = true;
    if (!efb_only) {
        impl_->active_swapchain_image = img_idx;
        impl_->frame_submitted = true;
        impl_->has_ever_submitted = true;
        impl_->has_pending_xfb = false;
        batches_rendered_this_frame_ = true;
    }
    ++cursor;
    return !efb_copy_dst_vaddr || recorded_copy != nullptr;
}

void Win32VulkanHost::submit_empty_clear_frame_if_needed() {
    if (render_attempted_this_frame_ || batches_rendered_this_frame_) return;
    GXFrameData empty{};
    (void)render_frame_impl(empty, {}, false);
}

void Win32VulkanHost::enable_desktop_present() {
#ifdef _WIN32
    if (!impl_ || !initialized_ || headless_ || !cfg_.vsync || impl_->present_request) return;
    impl_->present_request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    impl_->present_done = CreateEventW(nullptr, TRUE, TRUE, nullptr);
    if (impl_->present_request && impl_->present_done)
        impl_->present_thread = CreateThread(nullptr, 0, Impl::run_present, impl_, 0, nullptr);
    ngc::global_logger().logf(ngc::LogLevel::Info, "WSI", "Desktop present worker=%u independent_queue=%u",
        impl_->present_thread ? 1u : 0u, impl_->present_queue != impl_->graphics_queue ? 1u : 0u);
#endif
}

uint64_t Win32VulkanHost::completed_output_frames() const noexcept {
#ifdef _WIN32
    if (impl_ && impl_->present_pending && WaitForSingleObject(impl_->present_done, 0) == WAIT_OBJECT_0) {
        const auto result = impl_->job.result;
        if (result == vk::VK_SUCCESS || result == vk::VK_SUBOPTIMAL_KHR) return completed_output_frames_ + 1u;
    }
#endif
    return completed_output_frames_;
}

bool Win32VulkanHost::can_reuse_output(uint64_t submission) const noexcept {
    if (!submission || submission != submitted_output_frames_) return false;
#ifdef _WIN32
    if (impl_ && impl_->present_pending) {
        if (WaitForSingleObject(impl_->present_done, 0) != WAIT_OBJECT_0) return true;
        return impl_->job.result == vk::VK_SUCCESS || impl_->job.result == vk::VK_SUBOPTIMAL_KHR;
    }
#endif
    return last_present_ok_;
}

void Win32VulkanHost::finish_desktop_present() {
#ifdef _WIN32
    if (!impl_ || !impl_->present_pending) return;
    // WSI can send a synchronous Win32 message to the owner of the window.
    // Dispatch sent messages while waiting, leaving posted application input in the queue.
    while (MsgWaitForMultipleObjectsEx(1, &impl_->present_done, INFINITE, QS_SENDMESSAGE, 0) == WAIT_OBJECT_0 + 1) {
        MSG msg{};
        PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    impl_->present_pending = false;
    impl_->present_ended = impl_->job.ended;
    record_present_result(impl_->job.result, impl_->job.elapsed_ms);
#endif
}

void Win32VulkanHost::end_frame_and_present() {
    if (!initialized_ || !impl_) return;
    if (!impl_->frame_submitted) {
        submit_empty_clear_frame_if_needed();
    }
    if (!impl_->frame_submitted) return;
    if (headless_ || !impl_->swapchain) {
        impl_->frame_submitted = false;
        ++completed_output_frames_;
        ++submitted_output_frames_;
        last_present_ok_ = true;
        return;
    }
    vk::VkSemaphore wait_sem = impl_->render_finished_sems[impl_->active_swapchain_image];
    impl_->frame_submitted = false;
#ifdef _WIN32
    if (impl_->present_thread) {
        // The previous job was collected before acquiring this swapchain image.
        ResetEvent(impl_->present_done);
        impl_->job = {impl_->swapchain, wait_sem, impl_->active_swapchain_image};
        impl_->present_pending = true;
        SetEvent(impl_->present_request);
        ++submitted_output_frames_;
        return;
    }
#endif
    vk::VkPresentInfoKHR pi{};
    pi.sType              = vk::VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1u;
    pi.pWaitSemaphores    = &wait_sem;
    pi.swapchainCount     = 1u;
    pi.pSwapchains        = &impl_->swapchain;
    pi.pImageIndices      = &impl_->active_swapchain_image;
    const auto present_start = impl_->trace_start();
    const vk::VkResult pr = impl_->vk.vkQueuePresentKHR(impl_->graphics_queue, &pi);
    if (impl_->trace_wsi) impl_->present_ended = Impl::Clock::now();
    const double elapsed_ms = impl_->trace_wsi
        ? std::chrono::duration<double, std::milli>(impl_->present_ended - present_start).count() : 0.0;
    record_present_result(pr, elapsed_ms);
    submitted_output_frames_ = completed_output_frames_;
}

void Win32VulkanHost::record_present_result(int32_t pr, double elapsed_ms) {
    if (impl_->trace_wsi) {
        impl_->present_time += std::chrono::duration<double, std::milli>(elapsed_ms);
        if (++impl_->timed_presents == 120u) {
            ngc::global_logger().logf(ngc::LogLevel::Info, "WSI", "120 presents, ms/present: slot_wait=%.3f acquire=%.3f present=%.3f",
                impl_->fence_time.count() / 120.0, impl_->acquire_time.count() / 120.0, impl_->present_time.count() / 120.0);
            impl_->fence_time = impl_->acquire_time = impl_->present_time = {};
            impl_->timed_presents = 0u;
        }
    }
    VjV11AcquireStatus pr_status = VjV11AcquireStatus::Success;
    if (pr == vk::VK_ERROR_OUT_OF_DATE_KHR) {
        pr_status = VjV11AcquireStatus::OutOfDate;
        impl_->swapchain_dirty = true;
    } else if (pr == vk::VK_SUBOPTIMAL_KHR) {
        pr_status = VjV11AcquireStatus::Suboptimal;
        impl_->swapchain_dirty = true;
    } else if (pr != vk::VK_SUCCESS) {
        impl_->device_lost = static_cast<int>(pr) == -4;
        pr_status = impl_->device_lost ? VjV11AcquireStatus::DeviceLost : VjV11AcquireStatus::OutOfDate;
        impl_->swapchain_dirty = true;
    }
    last_present_ok_ = impl_->sync_guard.complete_present(pr_status);
    if (last_present_ok_) ++completed_output_frames_;
    if (impl_->present_trace.is_open()) {
        const auto us = std::chrono::duration_cast<std::chrono::microseconds>(impl_->present_ended - impl_->present_trace_start).count();
        impl_->present_trace << completed_output_frames_ << ',' << us << ',' << pr << ',' << elapsed_ms << '\n';
    }
}

bool Win32VulkanHost::capture_framebuffer_rgba8(uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba) {
    return capture_framebuffer_impl(out_w, out_h, out_rgba, false);
}

bool Win32VulkanHost::capture_framebuffer_impl(uint32_t& out_w, uint32_t& out_h,
                                               std::vector<uint8_t>& out_rgba, bool efb_only) {
    finish_desktop_present();
    if (!initialized_ || !impl_ || !impl_->device || impl_->device_lost || output_width_ == 0u || output_height_ == 0u) return false;
    if (!efb_only && !impl_->has_ever_submitted) {
        submit_empty_clear_frame_if_needed();
    }
    if (efb_only ? !impl_->has_efb_submission : !impl_->has_ever_submitted) return false;

    // Wait on the last submitted frame's fence (finite timeout) instead of vkQueueWaitIdle,
    // which can deadlock on AMD Windows WSI right after vkQueuePresentKHR.
    {
        auto& last_slot = impl_->frames[impl_->last_submitted_slot];
        if (last_slot.fence_pending) {
            constexpr uint64_t kCapFenceTimeoutNs = 2000000000ULL;
            if (impl_->vk.vkWaitForFences(impl_->device, 1u, &last_slot.in_flight_fence, vk::VK_TRUE, kCapFenceTimeoutNs) != vk::VK_SUCCESS) {
                return false;
            }
        }
    }

    const bool use_composite_img = (!efb_only && headless_ && impl_->composite_img != nullptr);
    const uint32_t cap_w = use_composite_img ? output_width_  : efb_width_;
    const uint32_t cap_h = use_composite_img ? output_height_ : efb_height_;
    if (cap_w == 0u || cap_h == 0u) return false;

    if (!impl_->wait_for_one_time_commands()) return false;
    const size_t pitch = static_cast<size_t>(cap_w) * 4u;
    const size_t bytes = pitch * static_cast<size_t>(cap_h);
    if (!impl_->readback_buf || !impl_->readback_mapped || impl_->readback_bytes < bytes) {
        impl_->destroy_buffer(impl_->readback_buf, impl_->readback_mem, &impl_->readback_mapped);
        impl_->readback_bytes = 0u;
        const bool created_cached = impl_->create_buffer(
            bytes,
            vk::VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            vk::VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | kVkMemoryPropertyHostCachedBit | vk::VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            impl_->readback_buf,
            impl_->readback_mem);
        if (!created_cached &&
            !impl_->create_buffer(bytes, vk::VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                  vk::VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | vk::VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                  impl_->readback_buf, impl_->readback_mem)) {
            return false;
        }
        if (impl_->vk.vkMapMemory(impl_->device, impl_->readback_mem, 0u, bytes, 0u, &impl_->readback_mapped) != vk::VK_SUCCESS ||
            !impl_->readback_mapped) {
            impl_->destroy_buffer(impl_->readback_buf, impl_->readback_mem, &impl_->readback_mapped);
            return false;
        }
        impl_->readback_bytes = bytes;
    }
    vk::VkBuffer readback_buf = impl_->readback_buf;

    bool cmd_ok = false;
    bool src_is_bgra = false;
    if (use_composite_img) {
        src_is_bgra = impl_->output_bgra;
        cmd_ok = impl_->submit_one_time_commands([&](vk::VkCommandBuffer cmd) {
            impl_->cmd_barrier_image(cmd, impl_->composite_img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                                     vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                     vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, kVkAccessTransferReadBit,
                                     vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT, vk::VK_PIPELINE_STAGE_TRANSFER_BIT);
            vk::VkBufferImageCopy region{};
            region.imageSubresource.aspectMask = vk::VK_IMAGE_ASPECT_COLOR_BIT;
            region.imageSubresource.layerCount = 1u;
            region.imageExtent                 = {cap_w, cap_h, 1u};
            impl_->vk.vkCmdCopyImageToBuffer(cmd, impl_->composite_img, vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                             readback_buf, 1u, &region);
        });
    } else {
        // Windowed mode: copy directly from our owned single-sample R8G8B8A8_UNORM resolved EFB image.
        // Never call vkCmdCopyImageToBuffer on a multisampled image (samples > 1).
        vk::VkImage src_img = impl_->efb_resolved_img
            ? impl_->efb_resolved_img
            : ((impl_->cached_efb_samples == vk::VK_SAMPLE_COUNT_1_BIT) ? impl_->efb_msaa_img : nullptr);
        if (src_img) {
            src_is_bgra = false;
            cmd_ok = impl_->submit_one_time_commands([&](vk::VkCommandBuffer cmd) {
                impl_->cmd_barrier_image(cmd, src_img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                                         vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                         vk::VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | vk::VK_ACCESS_SHADER_READ_BIT,
                                         kVkAccessTransferReadBit,
                                         vk::VK_PIPELINE_STAGE_COLOR_ATT_OUT_BIT | vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                         vk::VK_PIPELINE_STAGE_TRANSFER_BIT);
                vk::VkBufferImageCopy region{};
                region.imageSubresource.aspectMask = vk::VK_IMAGE_ASPECT_COLOR_BIT;
                region.imageSubresource.layerCount = 1u;
                region.imageExtent                 = {cap_w, cap_h, 1u};
                impl_->vk.vkCmdCopyImageToBuffer(cmd, src_img, vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                                                 readback_buf, 1u, &region);
                impl_->cmd_barrier_image(cmd, src_img, vk::VK_IMAGE_ASPECT_COLOR_BIT,
                                         vk::VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk::VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                                         kVkAccessTransferReadBit, vk::VK_ACCESS_SHADER_READ_BIT,
                                         vk::VK_PIPELINE_STAGE_TRANSFER_BIT, vk::VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
            });
        }
    }

    bool ok = false;
    if (cmd_ok && impl_->readback_mapped) {
        out_w = cap_w;
        out_h = cap_h;
        out_rgba.resize(bytes);
        const auto* src = static_cast<const uint8_t*>(impl_->readback_mapped);
        if (src_is_bgra) {
            for (size_t i = 0u; i < bytes; i += 4u) {
                out_rgba[i + 0u] = src[i + 2u];
                out_rgba[i + 1u] = src[i + 1u];
                out_rgba[i + 2u] = src[i + 0u];
                out_rgba[i + 3u] = src[i + 3u];
            }
        } else {
            std::memcpy(out_rgba.data(), src, bytes);
        }
        ok = true;
    }
    return ok;
}

bool Win32VulkanHost::dump_framebuffer_bmp(const std::string& path) {
    uint32_t w = 0u, h = 0u;
    std::vector<uint8_t> rgba;
    if (!capture_framebuffer_rgba8(w, h, rgba)) return false;
    return write_bmp24_from_rgba8(path, w, h, rgba.data(), static_cast<size_t>(w) * 4u, false);
}

bool Win32VulkanHost::dump_framebuffer_png(const std::string& path) {
    uint32_t w = 0u, h = 0u;
    std::vector<uint8_t> rgba;
    if (!capture_framebuffer_rgba8(w, h, rgba)) return false;
    return write_png24_from_rgba8(path, w, h, rgba.data(), static_cast<size_t>(w) * 4u, false);
}

} // namespace vj
