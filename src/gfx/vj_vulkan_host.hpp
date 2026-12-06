#pragma once

#include "vj_config.hpp"
#include "vj_gx_types.hpp"
#include "vj_host_common.hpp"
#include "vj_l10n.hpp"
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace vj {

// Real-time Win32 Vulkan 1.3 rendering backend for Viewtiful Joe Revival (GVFJ08).
// Uses standalone include/ngc_vulkan_minimal.hpp + include/ngc_vulkan_shaders.hpp
// (zero external Vulkan SDK required). Supports windowed/fullscreen swapchain AND
// pure headless offscreen rendering, 1x..6x EFB + MSAA + FXAA 3.11, symmetric 2D ortho
// bounds, edge-clamped comic UTF-8 overlays, DEC-022 3D true widescreen vs 4:3 FMV/fixed-card
// pillarbox mask isolation, cel-shading outline depth bias with CCW front-face lock,
// GXCopyTex EFB cache invalidation, 640x480 XFB presentation, and BMP/PNG/RGBA8 capture.
class Win32VulkanHost {
public:
    explicit Win32VulkanHost(RuntimeConfig& cfg);
    ~Win32VulkanHost();

    Win32VulkanHost(const Win32VulkanHost&) = delete;
    Win32VulkanHost& operator=(const Win32VulkanHost&) = delete;

    // Initializes Vulkan 1.3 instance/device/pipelines.
    // When headless=true, renders to an offscreen RGBA8 target without a Win32 window or swapchain.
    bool initialize(std::string& err_msg, bool headless = false, bool hidden_window = false);
    void shutdown();

    bool pump_messages();

    // Begins a new frame and re-asserts symmetric 2D ortho bounds for the active aspect ratio
    void begin_frame(float clear_r = 0.04f, float clear_g = 0.06f, float clear_b = 0.12f);

    // DEC-022 presentation surface selection:
    //   Live3DGameplay / RealtimeCutscene3D -> true widescreen output (no 4:3 cropping)
    //   PrerenderedFmvMovie / FixedAspectCard2D -> centered 4:3 viewport with black pillarbox mask + scissor
    void set_presentation_surface(PresentationSurfaceKind surface) noexcept { active_surface_ = surface; }
    PresentationSurfaceKind presentation_surface() const noexcept { return active_surface_; }

    // GXCopyTex EFB readback texture cache invalidation hook (parity with Win32D3D11Host).
    // When dest_vaddr != 0, auto-registers and evicts cached Vulkan textures/descriptors at that guest address;
    // when dest_vaddr == 0, evicts all EFB-copy-registered textures/descriptors.
    void register_efb_copy_target(uint32_t dest_vaddr);
    void invalidate_efb_copy_texture_cache(uint32_t dest_vaddr = 0u);
    uint64_t efb_copy_invalidation_count() const noexcept { return efb_copy_invalidations_; }
    uint64_t efb_copy_generation() const noexcept { return efb_copy_generation_; }
    bool     is_efb_copy_target(uint32_t dest_vaddr) const noexcept {
        return dest_vaddr != 0u && efb_copy_vaddrs_.find(dest_vaddr) != efb_copy_vaddrs_.end();
    }
    size_t   registered_efb_copy_target_count() const noexcept { return efb_copy_vaddrs_.size(); }

    // Uploads a 640x480 (or arbitrary) RGBA8 / GameCube YUY2 XFB boot/test frame to be presented on this frame
    bool submit_xfb_rgba8(uint32_t width, uint32_t height, const uint8_t* rgba8_pixels, bool display_as_43 = true);
    bool submit_xfb_yuy2(uint32_t width, uint32_t height, const uint8_t* yuy2_be, size_t src_byte_len,
                         uint32_t src_stride_bytes = 0u, bool display_as_43 = true);

    // Renders GX 3D/2D batches (or pending XFB) into EFB, runs FXAA/Blit + comic UTF-8 overlays
    void render_frame(const GXFrameData& frame, const TextureDecodeFn& decode_fn = {});

    // Presents the swapchain image (no-op present in headless mode)
    void end_frame_and_present();
    bool render_efb_and_capture(const GXFrameData& frame, const TextureDecodeFn& decode_fn,
                                uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba);
    // GPU-resident EFB-to-Texture copy (zero CPU readback, zero tile encode/decode).
    // Renders pending EFB batches and copies the resolved EFB directly into a VRAM VkImage keyed by dest_vaddr.
    bool copy_efb_to_gpu_texture(const GXBoundTexture& target, const GXFrameData& frame, const TextureDecodeFn& decode_fn);
    GpuHostDiagnostics gpu_diagnostics() const;
    void enable_desktop_present();
    uint64_t submitted_output_frames() const noexcept { return submitted_output_frames_; }
    bool can_reuse_output(uint64_t submission) const noexcept;
    uint64_t completed_output_frames() const noexcept;

    // Captures current output framebuffer as RGBA8, 24-bit BMP, or 24-bit PNG (for --mcp-stdio screenshots)
    bool capture_framebuffer_rgba8(uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba);
    bool dump_framebuffer_bmp(const std::string& path);
    bool dump_framebuffer_png(const std::string& path);

    bool     is_initialized() const noexcept { return initialized_; }
    bool     is_headless() const noexcept { return headless_; }
    bool     is_close_requested() const noexcept { return close_requested_; }
    void     mark_close_requested() noexcept { close_requested_ = true; }
    size_t   last_rendered_batch_count() const noexcept { return last_rendered_batches_; }
    size_t   last_rendered_triangle_count() const noexcept { return last_rendered_triangles_; }
    uint32_t efb_width() const noexcept { return efb_width_; }
    uint32_t efb_height() const noexcept { return efb_height_; }
    uint32_t output_width() const noexcept { return output_width_; }
    uint32_t output_height() const noexcept { return output_height_; }
    uint32_t active_msaa_samples() const noexcept { return efb_msaa_samples_; }
    const std::string& adapter_name() const noexcept { return adapter_name_; }
    uint32_t vulkan_api_version() const noexcept { return vk_api_version_; }
    const ngc::OrthoBounds& active_ortho_bounds() const noexcept { return active_ortho_bounds_; }
    void     handle_window_resize(uint32_t width, uint32_t height);

    // Platform-independent Vulkan 1.3 dynamic pipeline key, blend-route & DEC-022 viewport helpers
    // (1:1 parity with Win32D3D11Host; testable offline without GPU/Vulkan SDK)
    enum class VulkanBlendRoute : uint8_t {
        Opaque        = 0u,
        AlphaStandard = 1u,
        Additive      = 2u,
        Subtract      = 3u,
        LogicClear    = 4u,
        LogicNoop     = 5u,
        LogicInv      = 6u,
        CustomBlend   = 7u
    };

    static uint32_t make_blend_state_key(const GXDrawBatch& batch) noexcept;
    static uint64_t make_pipeline_key(uint32_t cull_idx, uint32_t depth_idx, const GXDrawBatch& batch) noexcept;
    static bool     can_use_prebuilt_pipeline(const GXDrawBatch& batch) noexcept;
    static VulkanBlendRoute classify_blend_route(const GXDrawBatch& batch) noexcept;
    static uint8_t  compute_color_write_mask(const GXDrawBatch& batch) noexcept;
    static uint32_t gx_zfunc_to_vk_compare_op(uint32_t z_func) noexcept;
    static uint32_t gx_blend_factor_to_vk_color(uint32_t factor, bool is_src) noexcept;
    static uint32_t gx_blend_factor_to_vk_alpha(uint32_t factor, bool is_src) noexcept;
    static void     pack_alpha_compare_constants(const GXAlphaCompareState& ac, uint32_t& out_enable, float& out_ref) noexcept;
    static bool     is_cel_outline_pass(const GXDrawBatch& batch) noexcept;
    static MaskedPillarboxViewport compute_surface_mask_viewport(
        PresentationSurfaceKind surface,
        AspectRatioMode mode,
        uint32_t target_w,
        uint32_t target_h
    ) noexcept;

    static constexpr float cel_outline_depth_bias_constant() noexcept { return -8.0f; }
    static constexpr float cel_outline_depth_bias_slope() noexcept { return -0.5f; }
    static constexpr bool  preserves_ccw_front_face() noexcept { return true; }
    static constexpr float fxaa_subpix_quality() noexcept { return 0.25f; }
    static constexpr float fxaa_edge_threshold() noexcept { return 0.166f; }

private:
    bool render_frame_impl(const GXFrameData& frame, const TextureDecodeFn& decode_fn, bool efb_only,
                           uint32_t efb_copy_dst_vaddr = 0u);
    bool capture_framebuffer_impl(uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba, bool efb_only);
    uint64_t completed_output_frames_ = 0u;
    uint64_t submitted_output_frames_ = 0u;
    bool last_present_ok_ = false;
    void finish_desktop_present();
    void record_present_result(int32_t result, double elapsed_ms);
    RuntimeConfig& cfg_;
    bool     initialized_                 = false;
    bool     headless_                    = false;
    bool     hidden_window_               = false;
    bool     close_requested_             = false;
    bool     render_attempted_this_frame_ = false;
    bool     batches_rendered_this_frame_ = false;
    PresentationSurfaceKind active_surface_ = PresentationSurfaceKind::Live3DGameplay;
    size_t   last_rendered_batches_       = 0u;
    size_t   last_rendered_triangles_     = 0u;
    float    pending_clear_color_[4]      = {0.04f, 0.06f, 0.12f, 1.0f};
    std::string adapter_name_{};
    uint32_t vk_api_version_              = 0u;

    void*    hwnd_             = nullptr;
    uint32_t output_width_     = 1280u;
    uint32_t output_height_    = 720u;
    uint32_t efb_width_        = 640u;
    uint32_t efb_height_       = 480u;
    uint32_t efb_msaa_samples_ = 1u;
    uint32_t last_disp_gamma_  = 0u;
    uint64_t efb_copy_invalidations_ = 0ull;
    uint64_t efb_copy_generation_    = 0ull;
    std::unordered_set<uint32_t> efb_copy_vaddrs_;
    ngc::OrthoBounds active_ortho_bounds_{};
    float    active_ortho_proj_[4][4]{};

    struct Impl;
    Impl* impl_ = nullptr;

    bool create_swapchain_and_views(std::string& err_msg);
    void destroy_swapchain_and_views();
    bool create_headless_output(std::string& err_msg);
    bool create_composite_target(uint32_t width, uint32_t height, std::string& err_msg);
    void destroy_composite_target();
    bool create_offscreen_efb_and_pipelines(std::string& err_msg);
    void destroy_offscreen_efb();
    bool recreate_swapchain_for_resize(uint32_t width, uint32_t height);
    void submit_empty_clear_frame_if_needed();
};

} // namespace vj
