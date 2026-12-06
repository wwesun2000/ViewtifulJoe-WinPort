#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Static Launcher GPU Adapter, Vulkan/D3D11 & VRAM
// Capability Diagnostic Panel (DEC-004 Strictly Static Zero-Motion Model)
// Zero Win32 headers, zero timers, zero animations, pure C++20 headless model.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace vj::launcher {

enum class GfxDiagBackendKind : uint8_t {
    Vulkan13         = 0u,
    Direct3D11       = 1u,
    SoftwareFallback = 2u
};

enum class GfxDiagReadinessBadge : uint8_t {
    Ready          = 0u,
    Fallback       = 1u,
    WarningLowVram = 2u,
    Unsupported    = 3u
};

struct GfxDiagAdapterInfo {
    uint32_t    adapter_index        = 0u;
    std::string adapter_name{};
    std::string vendor_name{};
    uint64_t    dedicated_vram_mib   = 2048ull;
    uint64_t    shared_vram_mib      = 2048ull;
    bool        supports_vulkan_13   = true;
    bool        supports_d3d11_fl11  = true;
    bool        supports_hdr10       = false;
    bool        is_discrete_gpu      = true;
    uint32_t    max_msaa_samples     = 8u;
};

struct GfxDiagVramWorkload {
    uint32_t efb_scale               = 2u;    // Clamped to 1..6 (base 640x528)
    uint32_t msaa_samples            = 4u;    // Normalized to 1, 2, 4, or 8
    bool     hd_texture_pack_enabled = false;
    uint64_t hd_texture_pack_mib     = 512ull;
    bool     hdr_10bit_target        = false;
    bool     triple_buffer_swapchain = true;
};

struct GfxDiagVramEstimate {
    uint32_t clamped_efb_scale        = 1u;
    uint32_t clamped_msaa_samples     = 1u;
    uint32_t render_width             = 640u;
    uint32_t render_height            = 528u;
    uint64_t efb_and_msaa_mib         = 0ull;
    uint64_t swapchain_and_postfx_mib = 0ull;
    uint64_t hd_pack_mib              = 0ull;
    uint64_t driver_overhead_mib      = 0ull;
    uint64_t total_estimated_mib      = 0ull;
};

struct GfxDiagAdapterRow {
    uint32_t              adapter_index       = 0u;
    std::string           adapter_name{};
    std::string           vendor_name{};
    GfxDiagBackendKind    selected_backend    = GfxDiagBackendKind::Vulkan13;
    GfxDiagReadinessBadge badge               = GfxDiagReadinessBadge::Ready;
    std::string           vulkan_badge_text{};
    std::string           d3d11_badge_text{};
    std::string           fallback_label{};
    uint64_t              dedicated_vram_mib  = 0ull;
    uint64_t              estimated_vram_mib  = 0ull;
    uint32_t              effective_msaa      = 1u;
    bool                  vram_headroom_ok    = true;
    bool                  fallback_triggered  = false;
    bool                  selected            = false;
};

struct GfxDiagStaticCompliance {
    bool zero_motion_static_only = true;
    bool uses_timers             = false;
    bool uses_animations         = false;
    bool uses_win32_headers      = false;
};

class VjLauncherGfxDiagPanel {
public:
    static constexpr uint32_t kMinEfbScale     = 1u;
    static constexpr uint32_t kMaxEfbScale     = 6u;
    static constexpr uint32_t kBaseEfbWidth    = 640u;
    static constexpr uint32_t kBaseEfbHeight   = 528u;

    VjLauncherGfxDiagPanel() = default;

    // Populates detected static adapter entries (resets selection to recommended adapter).
    void set_adapters(std::vector<GfxDiagAdapterInfo> adapters);

    // Selects an adapter index (clamped when non-empty).
    bool select_adapter(std::size_t index) noexcept;

    // Configures preferred API (Vulkan 1.3 preferred by default, falls back to D3D11).
    void set_prefer_vulkan(bool prefer_vulkan) noexcept { prefer_vulkan_ = prefer_vulkan; }
    [[nodiscard]] bool prefer_vulkan() const noexcept { return prefer_vulkan_; }

    // Configures EFB resolution multiplier (1x..6x), MSAA, and HD texture pack workload.
    void set_workload(const GfxDiagVramWorkload& workload) noexcept { workload_ = workload; }
    [[nodiscard]] const GfxDiagVramWorkload& workload() const noexcept { return workload_; }

    // Clamps EFB scale to [1, 6] and normalizes MSAA samples to {1, 2, 4, 8}.
    [[nodiscard]] static uint32_t clamp_efb_scale(uint32_t scale) noexcept;
    [[nodiscard]] static uint32_t normalize_msaa_samples(uint32_t samples) noexcept;

    // Deterministic VRAM usage estimator across 1x..6x EFB + MSAA + HD texture packs.
    [[nodiscard]] static GfxDiagVramEstimate estimate_vram_usage(
        const GfxDiagVramWorkload& workload) noexcept;

    // Evaluates all adapters into static launcher table rows with readiness & fallback badges.
    [[nodiscard]] std::vector<GfxDiagAdapterRow> build_table_rows() const;

    // Picks the highest-scoring adapter index (0 if empty).
    [[nodiscard]] std::size_t recommended_adapter_index() const noexcept;

    [[nodiscard]] std::size_t adapter_count() const noexcept { return adapters_.size(); }
    [[nodiscard]] std::size_t selected_adapter_index() const noexcept { return selected_index_; }

    // DEC-004 static-only compliance descriptor.
    [[nodiscard]] static constexpr GfxDiagStaticCompliance static_compliance() noexcept {
        return GfxDiagStaticCompliance{true, false, false, false};
    }

private:
    static uint64_t bytes_to_mib_ceil(uint64_t bytes) noexcept;
    static int32_t score_adapter(const GfxDiagAdapterInfo& info,
                                 const GfxDiagVramEstimate& est,
                                 bool prefer_vulkan) noexcept;

    std::vector<GfxDiagAdapterInfo> adapters_{};
    GfxDiagVramWorkload             workload_{};
    std::size_t                     selected_index_ = 0u;
    bool                            prefer_vulkan_  = true;
};

} // namespace vj::launcher
