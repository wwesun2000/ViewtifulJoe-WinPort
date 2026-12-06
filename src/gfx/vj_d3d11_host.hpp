#pragma once

#include "vj_config.hpp"
#include "vj_gx_types.hpp"
#include "vj_host_common.hpp"
#include "vj_l10n.hpp"
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vj {

// Direct3D 11 rendering backend for Viewtiful Joe Revival (GVFJ08).
// Supports windowed/fullscreen swapchain presentation AND pure headless offscreen rendering,
// 1x..6x EFB scaling + MSAA + FXAA 3.11, symmetric 2D ortho bounds, edge-clamped comic UTF-8
// overlays, DEC-022 3D true widescreen vs 4:3 FMV/fixed-card pillarbox mask isolation,
// cel-shading outline rasterizer bias, GXCopyTex EFB cache invalidation, and BMP/PNG/RGBA8 capture.
class Win32D3D11Host {
public:
    explicit Win32D3D11Host(RuntimeConfig& cfg) : cfg_(cfg) {}
    ~Win32D3D11Host();

    Win32D3D11Host(const Win32D3D11Host&) = delete;
    Win32D3D11Host& operator=(const Win32D3D11Host&) = delete;

    // Initializes D3D11 device + offscreen EFB/FXAA pipeline.
    // When headless=true, creates a pure offscreen output target without a Win32 window or swapchain.
    bool initialize(std::string& err_msg, bool headless = false, bool hidden_window = false);
    void shutdown();

    bool pump_messages();

    // Begins a new frame and re-asserts symmetric 2D ortho bounds for the active aspect ratio
    void begin_frame(float clear_r = 0.03f, float clear_g = 0.05f, float clear_b = 0.09f);

    // DEC-022 presentation surface selection:
    //   Live3DGameplay / RealtimeCutscene3D -> true widescreen output (no 4:3 cropping)
    //   PrerenderedFmvMovie / FixedAspectCard2D -> centered 4:3 viewport with black pillarbox mask + scissor
    void set_presentation_surface(PresentationSurfaceKind surface) noexcept { active_surface_ = surface; }
    PresentationSurfaceKind presentation_surface() const noexcept { return active_surface_; }

    // GXCopyTex EFB readback texture cache invalidation hook.
    // When dest_vaddr != 0, evicts cached GPU SRVs sourced from that guest address;
    // when dest_vaddr == 0, evicts all EFB-copy-registered SRVs.
    void register_efb_copy_target(uint32_t dest_vaddr);
    void invalidate_efb_copy_texture_cache(uint32_t dest_vaddr = 0u);
    uint64_t efb_copy_invalidation_count() const noexcept { return efb_copy_invalidations_; }
    uint64_t efb_copy_generation() const noexcept { return efb_copy_generation_; }
    bool     is_efb_copy_target(uint32_t dest_vaddr) const noexcept {
        return dest_vaddr != 0u && efb_copy_vaddrs_.find(dest_vaddr) != efb_copy_vaddrs_.end();
    }
    size_t   registered_efb_copy_target_count() const noexcept { return efb_copy_vaddrs_.size(); }

    // Uploads and renders a 640x480 (or arbitrary) RGBA8 / GameCube YUY2 XFB boot/test frame into EFB
    bool submit_xfb_rgba8(uint32_t width, uint32_t height, const uint8_t* rgba8_pixels, bool display_as_43 = true);
    bool submit_xfb_yuy2(uint32_t width, uint32_t height, const uint8_t* yuy2_be, size_t src_byte_len,
                         uint32_t src_stride_bytes = 0u, bool display_as_43 = true);

    // Renders GX 3D/2D batches into EFB, resolves + FXAA/Blit to output target, composites UTF-8 overlays
    void render_frame(const GXFrameData& frame, const TextureDecodeFn& decode_fn = {});

    // Finalizes and presents (no-op present in headless mode; never calls ID3D11DeviceContext::Flush)
    void end_frame_and_present();
    bool render_efb_and_capture(const GXFrameData& frame, const TextureDecodeFn& decode_fn,
                                uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba);
    GpuHostDiagnostics gpu_diagnostics() const;
    bool last_present_occluded() const noexcept { return last_present_occluded_; }
    bool window_present_observed() const noexcept { return window_present_observed_; }
    uint64_t completed_output_frames() const noexcept { return completed_output_frames_; }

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
    const ngc::OrthoBounds& active_ortho_bounds() const noexcept { return active_ortho_bounds_; }
    void     handle_window_resize(uint32_t width, uint32_t height);

    // Platform-independent D3D11 state-key & DEC-022 viewport helpers (testable without GPU)
    enum class D3D11BlendRoute : uint8_t {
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
    static D3D11BlendRoute classify_blend_route(const GXDrawBatch& batch) noexcept;
    static uint8_t  compute_color_write_mask(const GXDrawBatch& batch) noexcept;
    static uint32_t make_depth_state_key(const GXDrawBatch& batch) noexcept;
    static void     pack_alpha_compare_constants(const GXAlphaCompareState& ac, uint32_t& out_enable, float& out_ref) noexcept;
    static bool     is_cel_outline_pass(const GXDrawBatch& batch) noexcept;
    static MaskedPillarboxViewport compute_surface_mask_viewport(
        PresentationSurfaceKind surface,
        AspectRatioMode mode,
        uint32_t target_w,
        uint32_t target_h
    ) noexcept;

    static const char* gx_tev_hlsl_source() noexcept;
    static const char* fxaa_post_hlsl_source() noexcept;
    static constexpr float fxaa_subpix_quality() noexcept { return 0.25f; }
    static constexpr float fxaa_edge_threshold() noexcept { return 0.166f; }

private:
    bool render_frame_impl(const GXFrameData& frame, const TextureDecodeFn& decode_fn, bool efb_only);
    bool capture_framebuffer_impl(uint32_t& out_w, uint32_t& out_h, std::vector<uint8_t>& out_rgba, bool efb_only);
    uint64_t completed_output_frames_ = 0u;
    std::string adapter_name_;
    bool hardware_accelerated_ = false;
    uint64_t gpu_texture_hits_ = 0u;
    uint64_t gpu_texture_misses_ = 0u;
    RuntimeConfig& cfg_;
    bool     initialized_                 = false;
    bool     headless_                    = false;
    bool     close_requested_             = false;
    bool     frame_open_                  = false;
    bool     frame_failed_                = false;
    bool     last_present_occluded_       = false;
    bool     window_present_observed_      = false;
    bool     frame_resolved_              = false;
    bool     xfb_submitted_this_frame_    = false;
    PresentationSurfaceKind active_surface_ = PresentationSurfaceKind::Live3DGameplay;
    size_t   last_rendered_batches_       = 0u;
    size_t   last_rendered_triangles_     = 0u;
    uint32_t efb_width_                   = 1920u;
    uint32_t efb_height_                  = 1080u;
    uint32_t efb_msaa_samples_            = 1u;
    uint32_t output_width_                = 1920u;
    uint32_t output_height_               = 1080u;
    uint32_t last_disp_gamma_             = 0u;
    uint64_t efb_copy_invalidations_      = 0ull;
    uint64_t efb_copy_generation_         = 0ull;
    std::unordered_set<uint32_t> efb_copy_vaddrs_;
    ngc::OrthoBounds active_ortho_bounds_{};
    float    active_ortho_proj_[4][4]{};

#ifdef _WIN32
    bool create_offscreen_efb_and_fxaa(std::string& err_msg);
    bool create_pipeline_resources(std::string& err_msg);
    bool apply_pending_window_resize();
    void resolve_efb();
    void resolve_and_postprocess_to_output();
    bool stream_geometry(const GXVertex* vertices, size_t vertex_count, const uint32_t* indices, size_t index_count);
    void render_overlay_texts_to_output(const GXFrameData& frame);
    void* get_or_create_texture_srv(const GXBoundTexture& tex, const GXTlutSlot& tlut, const TextureDecodeFn& decode_fn);
    void* get_or_create_text_srv(const std::string& utf8_text, int& out_w, int& out_h);

    uint32_t pending_resize_w_ = 0u;
    uint32_t pending_resize_h_ = 0u;
    bool resize_pending_ = false;
    void* hwnd_                 = nullptr;
    void* d3d_device_           = nullptr;
    void* d3d_context_          = nullptr;
    void* swap_chain_           = nullptr;
    void* output_tex_           = nullptr; // Used in headless mode
    void* output_rtv_           = nullptr;
    void* efb_color_tex_        = nullptr;
    void* efb_depth_tex_        = nullptr;
    void* efb_resolved_tex_     = nullptr;
    void* efb_resolved_srv_     = nullptr;
    void* readback_staging_tex_ = nullptr;
    uint32_t readback_staging_w_ = 0u;
    uint32_t readback_staging_h_ = 0u;
    void* msaa_rtv_             = nullptr;
    void* msaa_dsv_             = nullptr;

    void* vs_                   = nullptr;
    void* ps_                   = nullptr;
    void* fxaa_vs_              = nullptr;
    void* fxaa_ps_              = nullptr;
    void* blit_ps_              = nullptr;
    void* fxaa_cb_              = nullptr;
    void* input_layout_         = nullptr;
    void* dynamic_vb_           = nullptr;
    void* dynamic_ib_           = nullptr;
    size_t   dynamic_vb_bytes_ = 0u;
    size_t   dynamic_ib_bytes_ = 0u;
    void*    d3d_logic_device_ = nullptr;
    void*    d3d_context1_ = nullptr;
    void*    scene_stream_ = nullptr;
    size_t   scene_stream_bytes_ = 0u;
    void* scene_cb_             = nullptr;
    void* default_white_srv_    = nullptr;
    void* xfb_tex_              = nullptr;
    void* xfb_srv_              = nullptr;
    uint32_t xfb_tex_w_         = 0u;
    uint32_t xfb_tex_h_         = 0u;

    void* sampler_aniso_        = nullptr;
    void* sampler_linear_clamp_ = nullptr;
    void* samplers_[9]{};
    void* blend_opaque_         = nullptr;
    void* blend_alpha_          = nullptr;
    void* blend_additive_       = nullptr;
    void* dss_depth_rw_         = nullptr;
    void* dss_depth_ro_         = nullptr;
    void* dss_depth_none_       = nullptr;
    void* rs_cull_none_         = nullptr;
    void* rs_cull_front_        = nullptr;
    void* rs_cull_front_outline_= nullptr;
    void* rs_cull_back_         = nullptr;
    void* rs_fullscreen_        = nullptr;
    void* rs_fullscreen_scissor_= nullptr;

    struct CachedSrv {
        void* view;
        uint64_t last_use;
        uint32_t vaddr;
        size_t bytes;
    };
    std::unordered_map<uint64_t, CachedSrv> tex_srv_cache_;
    size_t tex_srv_bytes_ = 0u;
    std::unordered_map<std::string, void*>               text_srv_cache_;
    std::unordered_map<std::string, uint64_t>            text_srv_lru_;
    std::unordered_map<std::string, std::pair<int, int>> text_size_cache_;
    uint64_t cache_lru_tick_ = 0u;
#endif
};

} // namespace vj
