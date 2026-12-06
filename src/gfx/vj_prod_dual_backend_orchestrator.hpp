#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vj::gfx {

enum class DualBackendKind : uint8_t {
    Vulkan13   = 0u,
    Direct3D11 = 1u
};

enum class DualAspectLock : uint8_t {
    Classic43     = 0u,
    Widescreen169 = 1u,
    Ultrawide219  = 2u
};

enum class DualSurfaceMode : uint8_t {
    Live3DGameplay     = 0u,
    RealtimeCutscene3D = 1u,
    PrerenderedFmv43   = 2u,
    FixedCard2D43      = 3u
};

struct DualViewportRect {
    float    x                  = 0.0f;
    float    y                  = 0.0f;
    float    width              = 640.0f;
    float    height             = 480.0f;
    uint32_t scissor_x          = 0u;
    uint32_t scissor_y          = 0u;
    uint32_t scissor_w          = 640u;
    uint32_t scissor_h          = 480u;
    float    content_aspect     = 4.0f / 3.0f;
    bool     has_pillarbox_mask = false;
};

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
struct alignas(64) DualSceneUboPayload {
    std::array<float, 4> clear_rgba{0.04f, 0.06f, 0.12f, 1.0f};
    float                target_aspect_ratio       = 16.0f / 9.0f;
    float                cel_outline_depth_bias    = -8.0f;
    float                cel_outline_slope_bias    = -0.5f;
    float                fxaa_subpix_quality       = 0.25f;
    float                fxaa_edge_threshold       = 0.166f;
    uint32_t             internal_scale            = 2u;
    uint32_t             msaa_samples              = 1u;
    uint32_t             ccw_front_face_locked     = 1u;
    uint64_t             frame_index               = 0ull;
    uint64_t             efb_generation            = 0ull;
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif

struct DualUboRingState {
    uint64_t capacity_bytes = 256ull * 1024ull;
    uint64_t alignment      = 256ull;
    uint64_t cursor_bytes   = 0ull;
    uint64_t wrap_count     = 0ull;
    uint64_t last_offset    = 0ull;
    uint64_t last_size      = 0ull;
    uint64_t last_hash      = 0ull;
};

struct DualBackendTrackState {
    DualBackendKind                        backend                = DualBackendKind::Vulkan13;
    bool                                   headless_ready         = false;
    uint32_t                               output_width           = 1280u;
    uint32_t                               output_height          = 720u;
    uint32_t                               efb_width              = 1280u;
    uint32_t                               efb_height             = 720u;
    uint64_t                               frames_submitted       = 0ull;
    uint64_t                               efb_copy_invalidations = 0ull;
    uint64_t                               efb_copy_generation    = 0ull;
    std::unordered_set<uint32_t>           efb_copy_vaddrs{};
    std::unordered_map<uint32_t, uint64_t> efb_vaddr_gen{};
    DualUboRingState                       ubo_ring{};
    DualViewportRect                       active_viewport{};
    uint64_t                               last_frame_fnv1a       = 0ull;
};

struct DualOrchestratorConfig {
    uint32_t       output_width       = 64u;
    uint32_t       output_height      = 36u;
    uint32_t       internal_scale     = 2u;
    uint32_t       msaa_samples       = 1u;
    DualAspectLock aspect_lock        = DualAspectLock::Widescreen169;
    uint64_t       ubo_ring_capacity  = 256ull * 1024ull;
    uint64_t       ubo_alignment      = 256ull;
    bool           require_active_icd = false;
};

struct DualGoldenDiffReport {
    uint32_t width               = 0u;
    uint32_t height              = 0u;
    size_t   total_pixels        = 0u;
    size_t   mismatched_pixels   = 0u;
    uint8_t  max_channel_delta   = 0u;
    double   mean_abs_error      = 0.0;
    uint64_t vulkan_fnv1a        = 0ull;
    uint64_t d3d11_fnv1a         = 0ull;
    bool     exact_match         = false;
    bool     within_tolerance    = false;
};

struct DualParityAudit {
    bool     viewport_parity        = false;
    bool     ubo_hash_parity        = false;
    bool     ubo_offset_parity      = false;
    bool     efb_generation_parity  = false;
    bool     efb_invalidation_parity = false;
    bool     efb_target_set_parity  = false;
    bool     golden_rgba8_parity    = false;
    bool     all_passed             = false;
    uint64_t frame_index            = 0ull;
};

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324) // Embedded upload payload retains its required 64-byte alignment.
#endif
class VjProdDualBackendOrchestrator {
public:
    static constexpr float kBase43Aspect          = 4.0f / 3.0f;
    static constexpr float kCelDepthBiasConstant  = -8.0f;
    static constexpr float kCelDepthBiasSlope     = -0.5f;
    static constexpr float kFxaaSubpixQuality     = 0.25f;
    static constexpr float kFxaaEdgeThreshold     = 0.166f;
    static constexpr bool  kPreservesCcwFrontFace = true;

    VjProdDualBackendOrchestrator() noexcept;
    ~VjProdDualBackendOrchestrator() = default;

    void configure(const DualOrchestratorConfig& cfg) noexcept;
    bool initialize_headless(std::string& out_info) noexcept;
    void reset() noexcept;

    void set_aspect_lock(DualAspectLock lock) noexcept;
    void set_surface_mode(DualSurfaceMode mode) noexcept;
    void set_output_resolution(uint32_t width, uint32_t height) noexcept;

    // Synchronized EFB copy target registration & invalidation across Vulkan 1.3 and D3D11
    void register_efb_copy_target(uint32_t dest_vaddr);
    void invalidate_efb_copy(uint32_t dest_vaddr = 0u);
    [[nodiscard]] bool check_efb_symmetry() const noexcept;
    [[nodiscard]] uint64_t efb_target_generation(DualBackendKind backend, uint32_t dest_vaddr) const noexcept;

    // Synchronizes scene UBO into both backend ring buffers and submits a deterministic headless frame
    bool submit_synchronized_frame(
        const std::array<float, 4>& clear_rgba,
        uint8_t max_allowed_channel_delta = 0u
    );

    [[nodiscard]] DualParityAudit evaluate_parity(uint8_t max_allowed_channel_delta = 0u) const noexcept;

    // Static deterministic helpers
    [[nodiscard]] static constexpr float aspect_ratio_for(DualAspectLock lock) noexcept {
        if (lock == DualAspectLock::Classic43) {
            return 4.0f / 3.0f;
        }
        if (lock == DualAspectLock::Ultrawide219) {
            return 21.0f / 9.0f;
        }
        return 16.0f / 9.0f;
    }

    [[nodiscard]] static uint64_t align_up(uint64_t value, uint64_t alignment) noexcept;
    [[nodiscard]] static uint64_t compute_fnv1a64(std::span<const uint8_t> bytes) noexcept;
    [[nodiscard]] static DualViewportRect compute_surface_viewport(
        DualSurfaceMode surface,
        DualAspectLock aspect_lock,
        uint32_t target_w,
        uint32_t target_h
    ) noexcept;

    [[nodiscard]] static DualGoldenDiffReport compare_rgba8_frames(
        uint32_t width,
        uint32_t height,
        std::span<const uint8_t> vulkan_rgba8,
        std::span<const uint8_t> d3d11_rgba8,
        uint8_t max_allowed_channel_delta = 0u
    ) noexcept;

    // Template bridge for live Win32VulkanHost + Win32D3D11Host EFB parity forwarding
    template <typename VkHostT, typename D3dHostT>
    void forward_efb_invalidation_to_hosts(VkHostT& vk_host, D3dHostT& d3d_host, uint32_t dest_vaddr = 0u) {
        invalidate_efb_copy(dest_vaddr);
        vk_host.invalidate_efb_copy_texture_cache(dest_vaddr);
        d3d_host.invalidate_efb_copy_texture_cache(dest_vaddr);
    }

    [[nodiscard]] const DualOrchestratorConfig& config() const noexcept { return cfg_; }
    [[nodiscard]] DualSurfaceMode surface_mode() const noexcept { return surface_mode_; }
    [[nodiscard]] const DualBackendTrackState& vulkan_state() const noexcept { return vk_state_; }
    [[nodiscard]] const DualBackendTrackState& d3d11_state() const noexcept { return d3d11_state_; }
    [[nodiscard]] const DualSceneUboPayload& last_ubo() const noexcept { return last_ubo_; }
    [[nodiscard]] const std::vector<uint8_t>& vulkan_rgba8() const noexcept { return vk_rgba8_; }
    [[nodiscard]] const std::vector<uint8_t>& d3d11_rgba8() const noexcept { return d3d11_rgba8_; }
    [[nodiscard]] const DualGoldenDiffReport& last_golden_diff() const noexcept { return last_diff_; }

private:
    static void stage_ubo_slice(DualUboRingState& ring, const DualSceneUboPayload& ubo) noexcept;
    static void render_headless_rgba8(
        const DualBackendTrackState& track,
        const DualSceneUboPayload& ubo,
        std::vector<uint8_t>& out_rgba8
    );

    DualOrchestratorConfig cfg_{};
    DualSurfaceMode        surface_mode_ = DualSurfaceMode::Live3DGameplay;
    DualBackendTrackState  vk_state_{};
    DualBackendTrackState  d3d11_state_{};
    DualSceneUboPayload    last_ubo_{};
    std::vector<uint8_t>   vk_rgba8_{};
    std::vector<uint8_t>   d3d11_rgba8_{};
    DualGoldenDiffReport   last_diff_{};
    uint64_t               frame_counter_ = 0ull;
};
#ifdef _MSC_VER
#pragma warning(pop)
#endif

} // namespace vj::gfx
