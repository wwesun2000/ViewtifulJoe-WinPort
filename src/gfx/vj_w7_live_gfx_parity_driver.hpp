#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Wave 7 Live Vulkan 1.3 <-> D3D11 Hardware Parity &
// VFX Widescreen Frame Driver
// Unifies vj::Win32VulkanHost, vj::Win32D3D11Host, VjProdDualBackendOrchestrator,
// VjProdGxFifoHardwarePipeline, and VjProdWidescreenFxCompositor across Vulkan
// and D3D11 backends with 4:3 / 16:9 / 21:9 true widescreen and DEC-022 4:3 FMV
// pillarbox isolation.
// Standalone C++20 (/std:c++20 /W4 /utf-8 clean), zero Win32 headers, zero
// over-alignment (no C4324 warnings).
// ============================================================================

#include "vj_gx_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vj {
class Win32VulkanHost;
class Win32D3D11Host;
} // namespace vj

namespace vj::gfx {

class VjProdDualBackendOrchestrator;
class VjProdGxFifoHardwarePipeline;
class VjProdWidescreenFxCompositor;

// VFX bitmask flags (accepts both compact 0x01/0x02/0x04 and ProdWs 0x8000/0x10000/0x20000 bits)
inline constexpr uint32_t kW7GfxVfxNone = 0x00u;
inline constexpr uint32_t kW7GfxVfxSlow = 0x01u;
inline constexpr uint32_t kW7GfxVfxMach = 0x02u;
inline constexpr uint32_t kW7GfxVfxZoom = 0x04u;

enum class W7GfxBackendKind : uint8_t {
    Vulkan13   = 0u,
    Direct3D11 = 1u
};

enum class W7GfxAspectMode : uint8_t {
    Classic43     = 0u,
    Widescreen169 = 1u,
    Ultrawide219  = 2u
};

enum class W7GfxSurfaceKind : uint8_t {
    Live3DGameplay      = 0u,
    RealtimeCutscene3D  = 1u,
    PrerenderedFmvMovie = 2u,
    FixedAspectCard2D   = 3u
};

struct W7GfxOrthoBounds {
    float left   = 0.0f;
    float right  = 640.0f;
    float top    = 0.0f;
    float bottom = 480.0f;
    bool  symmetric_around_320 = true;
};

struct W7GfxRect {
    uint32_t x      = 0u;
    uint32_t y      = 0u;
    uint32_t width  = 640u;
    uint32_t height = 480u;
};

struct W7GfxViewportPlan {
    W7GfxRect active_rect{};
    W7GfxRect scissor_rect{};
    W7GfxRect left_pillarbox{};
    W7GfxRect right_pillarbox{};
    float     target_aspect        = 16.0f / 9.0f;
    bool      pillarbox_locked_43  = false;
    bool      sprocket_clamped     = false;
    uint32_t  sprocket_top_px      = 0u;
    uint32_t  sprocket_bottom_px   = 0u;
};

struct W7GfxCelOutlineParams {
    uint32_t clamped_scale        = 1u;
    float    base_thickness_px    = 1.5f;
    float    scaled_thickness_px  = 1.5f;
    float    sobel_step_u         = 1.5f / 640.0f;
    float    sobel_step_v         = 1.5f / 480.0f;
    float    depth_bias_constant  = -8.0f;
    float    depth_bias_slope     = -0.5f;
};

struct W7GfxDriverConfig {
    W7GfxBackendKind primary_backend   = W7GfxBackendKind::Vulkan13;
    W7GfxAspectMode  aspect_mode       = W7GfxAspectMode::Widescreen169;
    uint32_t         output_width      = 1280u;
    uint32_t         output_height     = 720u;
    uint32_t         internal_scale    = 2u;   // clamped to [1..6]
    uint32_t         msaa_samples      = 1u;
    float            base_cel_ink_px   = 1.5f;
    bool             headless          = true;
    bool             allow_fallback    = true;
};

struct W7GfxFramePacket {
    uint64_t          frame_index    = 0ull;
    W7GfxSurfaceKind  surface_kind   = W7GfxSurfaceKind::Live3DGameplay;
    uint32_t          vfx_bitmask    = kW7GfxVfxNone;
    float             slow_intensity = 1.0f;
    float             zoom_intensity = 1.0f;
    vj::GXFrameData   gx_frame{};
    bool              has_xfb_rgba8  = false;
    bool              has_xfb_yuy2   = false;
    uint32_t          xfb_width      = 640u;
    uint32_t          xfb_height     = 480u;
    std::vector<uint8_t> xfb_bytes{};
};

struct W7GfxBackendTrack {
    W7GfxBackendKind                       kind                  = W7GfxBackendKind::Vulkan13;
    bool                                   initialized           = false;
    bool                                   headless              = true;
    uint32_t                               output_width          = 0u;
    uint32_t                               output_height         = 0u;
    uint32_t                               efb_width             = 0u;
    uint32_t                               efb_height            = 0u;
    uint64_t                               frames_rendered       = 0ull;
    uint64_t                               last_rgba8_fnv1a      = 0ull;
    uint64_t                               efb_invalidations     = 0ull;
    uint64_t                               efb_generation        = 0ull;
    std::unordered_set<uint32_t>           efb_copy_targets{};
    std::unordered_map<uint32_t, uint64_t> efb_target_gen{};
    W7GfxOrthoBounds                       ortho_bounds{};
    W7GfxViewportPlan                      viewport_plan{};
    W7GfxCelOutlineParams                  cel_outline{};
    std::vector<uint8_t>                   offscreen_rgba8{};
};

struct W7GfxFrameResult {
    bool                  ok                = false;
    W7GfxBackendKind      active_backend    = W7GfxBackendKind::Vulkan13;
    uint64_t              frame_index       = 0ull;
    uint64_t              rgba8_fnv1a       = 0ull;
    W7GfxOrthoBounds      ortho_bounds{};
    W7GfxViewportPlan     viewport_plan{};
    W7GfxCelOutlineParams cel_outline{};
    std::string           diagnostic{};
};

struct W7GfxParityComparison {
    bool     both_initialized        = false;
    bool     viewport_parity         = false;
    bool     ortho_parity            = false;
    bool     scissor_parity          = false;
    bool     cel_outline_parity      = false;
    bool     efb_invalidation_parity = false;
    bool     rgba8_exact_match       = false;
    bool     within_tolerance        = false;
    bool     all_passed              = false;
    uint32_t width                   = 0u;
    uint32_t height                  = 0u;
    size_t   total_pixels            = 0u;
    size_t   mismatched_pixels       = 0u;
    uint8_t  max_channel_delta       = 0u;
    uint64_t vulkan_fnv1a            = 0ull;
    uint64_t d3d11_fnv1a             = 0ull;
    std::string summary{};
};

struct W7GfxHostBindings {
    vj::Win32VulkanHost*           vulkan_host      = nullptr;
    vj::Win32D3D11Host*            d3d11_host       = nullptr;
    VjProdDualBackendOrchestrator* dual_orchestrator = nullptr;
    VjProdGxFifoHardwarePipeline*  fifo_pipeline    = nullptr;
    VjProdWidescreenFxCompositor*  fx_compositor    = nullptr;
};

class VjW7LiveGfxParityDriver {
public:
    static constexpr uint32_t kMinInternalScale = 1u;
    static constexpr uint32_t kMaxInternalScale = 6u;
    static constexpr float    kBaseAspect43     = 4.0f / 3.0f;

    VjW7LiveGfxParityDriver() noexcept = default;
    ~VjW7LiveGfxParityDriver();

    VjW7LiveGfxParityDriver(const VjW7LiveGfxParityDriver&) = delete;
    VjW7LiveGfxParityDriver& operator=(const VjW7LiveGfxParityDriver&) = delete;

    void set_host_bindings(const W7GfxHostBindings& bindings) noexcept;

    bool initialize(const W7GfxDriverConfig& cfg, std::string& out_diag);
    bool initialize_dual_headless(const W7GfxDriverConfig& cfg, std::string& out_diag);
    void shutdown() noexcept;

    void set_aspect_mode(W7GfxAspectMode mode) noexcept;
    void set_internal_scale(uint32_t scale) noexcept;

    // GXCopyTex EFB cache tracking & invalidation parity across Vulkan 1.3 and D3D11
    void register_efb_copy_target(uint32_t dest_vaddr);
    void invalidate_efb_copy_cache(uint32_t dest_vaddr = 0u);

    // Submits GXFrameData + optional RGBA8/YUY2 XFB frame to the active backend
    W7GfxFrameResult submit_frame(const W7GfxFramePacket& packet);

    // Executes both Vulkan 1.3 and D3D11 headless tracks on the same packet and compares parity
    W7GfxParityComparison compare_headless_backends(
        const W7GfxFramePacket& packet,
        uint8_t max_allowed_channel_delta = 0u
    );

    // Deterministic static math & conversion helpers
    [[nodiscard]] static constexpr float aspect_ratio_for(W7GfxAspectMode mode) noexcept {
        if (mode == W7GfxAspectMode::Classic43) {
            return 4.0f / 3.0f;
        }
        if (mode == W7GfxAspectMode::Ultrawide219) {
            return 21.0f / 9.0f;
        }
        return 16.0f / 9.0f;
    }

    [[nodiscard]] static uint32_t normalize_vfx_bitmask(uint32_t raw_mask) noexcept;
    [[nodiscard]] static W7GfxOrthoBounds compute_symmetric_2d_ortho(W7GfxAspectMode mode) noexcept;
    [[nodiscard]] static W7GfxViewportPlan compute_viewport_and_scissor(
        W7GfxSurfaceKind surface,
        W7GfxAspectMode mode,
        uint32_t output_w,
        uint32_t output_h,
        uint32_t vfx_bitmask,
        float slow_intensity
    ) noexcept;
    [[nodiscard]] static W7GfxCelOutlineParams compute_cel_outline_params(
        uint32_t internal_scale,
        float base_ink_px
    ) noexcept;
    [[nodiscard]] static bool convert_yuy2_be_to_rgba8(
        uint32_t width,
        uint32_t height,
        std::span<const uint8_t> yuy2_bytes,
        std::vector<uint8_t>& out_rgba8
    );
    [[nodiscard]] static uint64_t compute_fnv1a64(std::span<const uint8_t> bytes) noexcept;

    [[nodiscard]] bool is_initialized() const noexcept { return initialized_; }
    [[nodiscard]] W7GfxBackendKind active_backend() const noexcept { return active_backend_; }
    [[nodiscard]] const W7GfxDriverConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] const W7GfxBackendTrack& vulkan_track() const noexcept { return vk_track_; }
    [[nodiscard]] const W7GfxBackendTrack& d3d11_track() const noexcept { return d3d11_track_; }

private:
    void init_track(W7GfxBackendTrack& track, W7GfxBackendKind kind) noexcept;
    void render_track_offscreen(W7GfxBackendTrack& track, const W7GfxFramePacket& packet);
    void register_efb_on_track(W7GfxBackendTrack& track, uint32_t dest_vaddr);
    void invalidate_efb_on_track(W7GfxBackendTrack& track, uint32_t dest_vaddr);

    W7GfxDriverConfig cfg_{};
    W7GfxHostBindings bindings_{};
    W7GfxBackendKind  active_backend_ = W7GfxBackendKind::Vulkan13;
    bool              initialized_    = false;

    W7GfxBackendTrack vk_track_{};
    W7GfxBackendTrack d3d11_track_{};
};

} // namespace vj::gfx
