#pragma once

// ============================================================================
// Viewtiful Joe WinPort -- Host Direct3D 11 CPU-Side Pass Helper Library
// 1:1 parity helpers alongside Win32D3D11Host & Win32VulkanHost:
//   - Rasterizer / Blend / Depth state descriptor interning (VjD3d11StateBlockPool)
//   - GXCopyTex EFB copy SRV invalidation matching Vulkan generation semantics
//   - Sobel cel-outline scale compensation (1x..6x) via VjCelAaCompositor
//   - Dual-backend present latency & jitter tracking via VjPresentLatencyMonitor
// Standalone C++20, zero <d3d11.h> / <windows.h> dependency.
// ============================================================================

#include "gfx/vj_cel_aa_compositor.hpp"
#include "gfx/vj_d3d11_state_block_pool.hpp"
#include "gfx/vj_gx_types.hpp"
#include "gfx/vj_present_latency_monitor.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace vj::gfx {

enum class HostD3d11BlendRoute : uint8_t {
    Opaque        = 0u,
    AlphaStandard = 1u,
    Additive      = 2u,
    Subtract      = 3u,
    LogicClear    = 4u,
    LogicNoop     = 5u,
    LogicInv      = 6u,
    CustomBlend   = 7u
};

struct HostD3d11StateInternResult {
    D3d11SbHandle      handle{};
    D3d11SbPipelineKey canonical_key{};
    uint32_t           blend_state_key = 0u;
    uint32_t           depth_state_key = 0u;
    HostD3d11BlendRoute blend_route    = HostD3d11BlendRoute::Opaque;
    bool               cel_outline     = false;
};

class VjHostD3d11PassLibrary {
public:
    explicit VjHostD3d11PassLibrary(
        size_t state_pool_capacity = VjD3d11StateBlockPool::kDefaultCapacity,
        PresentMonitorConfig latency_cfg = {},
        PresentClockSource clock = {}
    );

    void reset() noexcept;

    // ---- 1:1 State-Key & Blend Routing Parity with Win32D3D11Host / Vulkan ----
    [[nodiscard]] static uint32_t make_blend_state_key(const vj::GXDrawBatch& batch) noexcept;
    [[nodiscard]] static uint32_t make_depth_state_key(const vj::GXDrawBatch& batch) noexcept;
    [[nodiscard]] static HostD3d11BlendRoute classify_blend_route(const vj::GXDrawBatch& batch) noexcept;
    [[nodiscard]] static uint8_t compute_color_write_mask(const vj::GXDrawBatch& batch) noexcept;
    static void pack_alpha_compare_constants(
        const vj::GXAlphaCompareState& ac,
        uint32_t& out_enable,
        float& out_ref
    ) noexcept;
    [[nodiscard]] static bool is_cel_outline_pass(const vj::GXDrawBatch& batch) noexcept;

    static constexpr float fxaa_subpix_quality() noexcept { return 0.25f; }
    static constexpr float fxaa_edge_threshold() noexcept { return 0.166f; }
    static constexpr float cel_outline_depth_bias_constant() noexcept { return -8.0f; }
    static constexpr float cel_outline_depth_bias_slope() noexcept { return -0.5f; }

    // ---- State Block Interning (GXDrawBatch -> D3d11SbPipelineKey -> Handle) ----
    [[nodiscard]] static D3d11SbPipelineKey build_state_block_key(
        const vj::GXDrawBatch& batch,
        bool multisample = false
    ) noexcept;
    [[nodiscard]] HostD3d11StateInternResult intern_draw_batch_state(
        const vj::GXDrawBatch& batch,
        bool multisample = false
    );
    [[nodiscard]] const D3d11SbPipelineKey* find_interned_state(uint32_t block_id) const noexcept;
    [[nodiscard]] D3d11SbPoolStats state_pool_stats() const noexcept { return state_pool_.stats(); }

    // ---- EFB Copy SRV Invalidation Matching Vulkan Generation Semantics ----
    void register_efb_copy_target(uint32_t dest_vaddr);
    void invalidate_efb_copy_srv_cache(uint32_t dest_vaddr = 0u);
    [[nodiscard]] uint64_t efb_copy_invalidation_count() const noexcept { return efb_copy_invalidations_; }
    [[nodiscard]] uint64_t efb_copy_generation() const noexcept { return efb_copy_generation_; }
    [[nodiscard]] uint64_t efb_srv_generation(uint32_t dest_vaddr) const noexcept;
    [[nodiscard]] bool is_efb_copy_target(uint32_t dest_vaddr) const noexcept;
    [[nodiscard]] size_t registered_efb_copy_target_count() const noexcept { return efb_copy_vaddrs_.size(); }

    // ---- Sobel Cel-Outline Scale Compensation (1x..6x) ----
    void configure_cel_aa(const CelAaConfig& cfg) noexcept;
    [[nodiscard]] CelAaRenderPlan build_cel_aa_plan() const;
    [[nodiscard]] static float compute_compensated_ink_px(float base_ink_1x, uint32_t scale) noexcept;

    // ---- Present Latency & Jitter Tracking ----
    void configure_latency_monitor(const PresentMonitorConfig& cfg);
    PresentStepResult end_frame_and_pace(double present_wait_ms = 0.0);
    PresentLatencySample record_frame_time_ms(double frame_time_ms, double present_wait_ms = 0.0);
    [[nodiscard]] PresentLatencyHistogram build_latency_histogram() const;
    [[nodiscard]] std::string export_latency_json() const;

private:
    VjD3d11StateBlockPool                  state_pool_;
    VjCelAaCompositor                      cel_aa_{};
    VjPresentLatencyMonitor                latency_monitor_;
    uint64_t                               efb_copy_invalidations_ = 0ull;
    uint64_t                               efb_copy_generation_    = 0ull;
    std::unordered_set<uint32_t>           efb_copy_vaddrs_{};
    std::unordered_map<uint32_t, uint64_t> efb_srv_gen_{};
};

} // namespace vj::gfx
