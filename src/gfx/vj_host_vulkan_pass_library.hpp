#pragma once

// ============================================================================
// Viewtiful Joe WinPort -- Host Vulkan 1.3 CPU-Side Pass Helper Library
// Extracted & extended alongside Win32VulkanHost (1:1 parity):
//   - Dynamic pipeline key & blend route classification
//   - GXCopyTex EFB copy invalidation & generation tracking
//   - UBO ring buffer alignment & slice allocation math
//   - Cel-shading outline depth bias & CCW front-face constants
//   - L10n overlay quad vertex/index builder
//   - VkPipelineCache atomic I/O, GX vertex format cache, & PNG/BMP export
// Standalone C++20, zero Vulkan SDK / <windows.h> dependency.
// ============================================================================

#include "gfx/vj_gx_types.hpp"
#include "gfx/vj_gx_vertex_fmt_cache.hpp"
#include "gfx/vj_screenshot_png_bmp_writer.hpp"
#include "gfx/vj_vulkan_pipeline_cache_io.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace vj::gfx {

enum class HostVkBlendRoute : uint8_t {
    Opaque        = 0u,
    AlphaStandard = 1u,
    Additive      = 2u,
    Subtract      = 3u,
    LogicClear    = 4u,
    LogicNoop     = 5u,
    LogicInv      = 6u,
    CustomBlend   = 7u
};

struct HostVkUboRingConfig {
    uint64_t ring_capacity_bytes       = 256u * 1024u;
    uint64_t min_uniform_offset_align  = 256u;
};

struct HostVkUboSlice {
    uint64_t offset_bytes = 0ull;
    uint64_t aligned_size = 0ull;
    bool     wrapped      = false;
    bool     valid        = false;
};

struct HostVkL10nQuadPacket {
    std::array<vj::GXVertex, 4u> vertices{};
    std::array<uint32_t, 6u>     indices{0u, 1u, 2u, 0u, 2u, 3u};
    float                        clamped_x = 0.0f;
    float                        clamped_y = 0.0f;
    float                        width     = 0.0f;
    float                        height    = 0.0f;
};

class VjHostVulkanPassLibrary {
public:
    explicit VjHostVulkanPassLibrary(HostVkUboRingConfig ring_cfg = {}) noexcept;

    void reset() noexcept;

    // ---- Dynamic pipeline key & GX -> Vulkan 1.3 state routing (1:1 parity with Win32VulkanHost) ----
    [[nodiscard]] static uint32_t make_blend_state_key(const vj::GXDrawBatch& batch) noexcept;
    [[nodiscard]] static uint64_t make_pipeline_key(
        uint32_t cull_idx,
        uint32_t depth_idx,
        const vj::GXDrawBatch& batch
    ) noexcept;
    [[nodiscard]] static bool can_use_prebuilt_pipeline(const vj::GXDrawBatch& batch) noexcept;
    [[nodiscard]] static HostVkBlendRoute classify_blend_route(const vj::GXDrawBatch& batch) noexcept;
    [[nodiscard]] static uint8_t compute_color_write_mask(const vj::GXDrawBatch& batch) noexcept;
    [[nodiscard]] static uint32_t gx_zfunc_to_vk_compare_op(uint32_t z_func) noexcept;
    [[nodiscard]] static uint32_t gx_blend_factor_to_vk_color(uint32_t factor, bool is_src) noexcept;
    [[nodiscard]] static uint32_t gx_blend_factor_to_vk_alpha(uint32_t factor, bool is_src) noexcept;
    static void pack_alpha_compare_constants(
        const vj::GXAlphaCompareState& ac,
        uint32_t& out_enable,
        float& out_ref
    ) noexcept;
    [[nodiscard]] static bool is_cel_outline_pass(const vj::GXDrawBatch& batch) noexcept;

    // ---- Cel-shading & FXAA constants (parity with Win32VulkanHost) ----
    static constexpr float cel_outline_depth_bias_constant() noexcept { return -8.0f; }
    static constexpr float cel_outline_depth_bias_slope() noexcept { return -0.5f; }
    static constexpr bool  preserves_ccw_front_face() noexcept { return true; }
    static constexpr float fxaa_subpix_quality() noexcept { return 0.25f; }
    static constexpr float fxaa_edge_threshold() noexcept { return 0.166f; }

    // ---- EFB copy invalidation & generation tracking ----
    void register_efb_copy_target(uint32_t dest_vaddr);
    void invalidate_efb_copy_texture_cache(uint32_t dest_vaddr = 0u);
    [[nodiscard]] uint64_t efb_copy_invalidation_count() const noexcept { return efb_copy_invalidations_; }
    [[nodiscard]] uint64_t efb_copy_generation() const noexcept { return efb_copy_generation_; }
    [[nodiscard]] uint64_t efb_target_generation(uint32_t dest_vaddr) const noexcept;
    [[nodiscard]] bool is_efb_copy_target(uint32_t dest_vaddr) const noexcept;
    [[nodiscard]] size_t registered_efb_copy_target_count() const noexcept { return efb_copy_vaddrs_.size(); }

    // ---- UBO ring buffer alignment & slice staging math ----
    [[nodiscard]] static uint64_t align_up(uint64_t value, uint64_t alignment) noexcept;
    void configure_ubo_ring(HostVkUboRingConfig cfg) noexcept;
    void reset_ubo_ring() noexcept;
    [[nodiscard]] HostVkUboSlice allocate_ubo_slice(uint64_t byte_size) noexcept;
    [[nodiscard]] uint64_t ubo_ring_cursor() const noexcept { return ubo_cursor_; }
    [[nodiscard]] uint64_t ubo_ring_wraps() const noexcept { return ubo_wraps_; }

    // ---- L10n overlay quad builder (edge-clamped 2D comic overlay) ----
    [[nodiscard]] static HostVkL10nQuadPacket build_l10n_overlay_quad(
        float x,
        float y,
        float width,
        float height,
        float viewport_w,
        float viewport_h,
        uint32_t rgba8 = 0xFFFFFFFFu
    ) noexcept;

    // ---- Vertex layout interning, VkPipelineCache I/O, and lossless PNG/BMP export ----
    [[nodiscard]] const VtxFmtCompiledDecl& intern_vertex_layout(const VtxFmtLayoutKey& key);
    [[nodiscard]] VtxFmtCacheStats vertex_cache_stats() const noexcept { return vtx_cache_.stats(); }

    static bool save_pipeline_cache(
        const std::filesystem::path& path,
        const VkPipeCacheDeviceIdentity& identity,
        std::span<const uint8_t> driver_payload,
        std::string& out_err
    );
    [[nodiscard]] static VkPipeCacheLoadResult load_pipeline_cache(
        const std::filesystem::path& path,
        const VkPipeCacheDeviceIdentity& expected_device
    );

    static bool export_screenshot_png(
        const std::filesystem::path& path,
        uint32_t width,
        uint32_t height,
        ShotWriterPixelFormat fmt,
        std::span<const uint8_t> pixels,
        std::string& out_err
    );
    static bool export_screenshot_bmp(
        const std::filesystem::path& path,
        uint32_t width,
        uint32_t height,
        ShotWriterPixelFormat fmt,
        ShotWriterBmpDepth depth,
        std::span<const uint8_t> pixels,
        std::string& out_err
    );

private:
    HostVkUboRingConfig                  ring_cfg_{};
    uint64_t                             ubo_cursor_             = 0ull;
    uint64_t                             ubo_wraps_              = 0ull;
    uint64_t                             efb_copy_invalidations_ = 0ull;
    uint64_t                             efb_copy_generation_    = 0ull;
    std::unordered_set<uint32_t>         efb_copy_vaddrs_{};
    std::unordered_map<uint32_t, uint64_t> efb_vaddr_gen_{};
    VjGxVertexFmtCache                   vtx_cache_{};
};

} // namespace vj::gfx
