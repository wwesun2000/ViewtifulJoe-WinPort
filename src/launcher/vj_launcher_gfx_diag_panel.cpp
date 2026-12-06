#include "vj_launcher_gfx_diag_panel.hpp"

#include <algorithm>

namespace vj::launcher {

uint32_t VjLauncherGfxDiagPanel::clamp_efb_scale(uint32_t scale) noexcept {
    if (scale < kMinEfbScale) {
        return kMinEfbScale;
    }
    if (scale > kMaxEfbScale) {
        return kMaxEfbScale;
    }
    return scale;
}

uint32_t VjLauncherGfxDiagPanel::normalize_msaa_samples(uint32_t samples) noexcept {
    if (samples >= 8u) {
        return 8u;
    }
    if (samples >= 4u) {
        return 4u;
    }
    if (samples >= 2u) {
        return 2u;
    }
    return 1u;
}

uint64_t VjLauncherGfxDiagPanel::bytes_to_mib_ceil(uint64_t bytes) noexcept {
    constexpr uint64_t kMib = 1024ull * 1024ull;
    if (bytes == 0ull) {
        return 0ull;
    }
    return (bytes + kMib - 1ull) / kMib;
}

GfxDiagVramEstimate VjLauncherGfxDiagPanel::estimate_vram_usage(
    const GfxDiagVramWorkload& workload) noexcept {
    GfxDiagVramEstimate est{};
    est.clamped_efb_scale = clamp_efb_scale(workload.efb_scale);
    est.clamped_msaa_samples = normalize_msaa_samples(workload.msaa_samples);
    est.render_width = kBaseEfbWidth * est.clamped_efb_scale;
    est.render_height = kBaseEfbHeight * est.clamped_efb_scale;

    const uint64_t pixels = static_cast<uint64_t>(est.render_width) *
                            static_cast<uint64_t>(est.render_height);
    const uint64_t color_bpp = workload.hdr_10bit_target ? 8ull : 4ull; // RGBA16F vs RGBA8
    const uint64_t depth_bpp = 4ull;                                    // D24S8 / D32F
    const uint64_t msaa = static_cast<uint64_t>(est.clamped_msaa_samples);

    // EFB multisample color + depth + resolve + cel-outline/motion-blur auxiliary targets (2x resolve)
    const uint64_t efb_msaa_bytes = pixels * (color_bpp + depth_bpp) * msaa +
                                    pixels * color_bpp * 2ull;
    est.efb_and_msaa_mib = bytes_to_mib_ceil(efb_msaa_bytes);

    // Swapchain buffers (2 or 3) + screentone/tonemap/upscale intermediate passes (2 buffers)
    const uint64_t swap_count = workload.triple_buffer_swapchain ? 3ull : 2ull;
    const uint64_t postfx_bytes = pixels * color_bpp * (swap_count + 2ull);
    est.swapchain_and_postfx_mib = bytes_to_mib_ceil(postfx_bytes);

    // Optional HD texture replacement pack residency budget
    est.hd_pack_mib = workload.hd_texture_pack_enabled ? workload.hd_texture_pack_mib : 0ull;

    // Base shader pipeline cache, vertex/uniform rings, and driver allocation overhead
    est.driver_overhead_mib = 128ull + static_cast<uint64_t>(est.clamped_efb_scale) * 16ull;

    est.total_estimated_mib = est.efb_and_msaa_mib +
                              est.swapchain_and_postfx_mib +
                              est.hd_pack_mib +
                              est.driver_overhead_mib;
    return est;
}

int32_t VjLauncherGfxDiagPanel::score_adapter(const GfxDiagAdapterInfo& info,
                                              const GfxDiagVramEstimate& est,
                                              bool prefer_vulkan) noexcept {
    int32_t score = 0;
    if (info.supports_vulkan_13) {
        score += prefer_vulkan ? 400 : 150;
    }
    if (info.supports_d3d11_fl11) {
        score += prefer_vulkan ? 150 : 350;
    }
    if (!info.supports_vulkan_13 && !info.supports_d3d11_fl11) {
        score -= 1000;
    }
    if (info.is_discrete_gpu) {
        score += 200;
    }
    if (info.dedicated_vram_mib >= est.total_estimated_mib) {
        score += 120;
    }
    const uint64_t safe_budget = (info.dedicated_vram_mib * 85ull) / 100ull;
    if (est.total_estimated_mib <= safe_budget) {
        score += 80;
    }
    if (info.supports_hdr10) {
        score += 20;
    }
    return score;
}

void VjLauncherGfxDiagPanel::set_adapters(std::vector<GfxDiagAdapterInfo> adapters) {
    adapters_ = std::move(adapters);
    selected_index_ = recommended_adapter_index();
}

bool VjLauncherGfxDiagPanel::select_adapter(std::size_t index) noexcept {
    if (index >= adapters_.size()) {
        return false;
    }
    selected_index_ = index;
    return true;
}

std::size_t VjLauncherGfxDiagPanel::recommended_adapter_index() const noexcept {
    if (adapters_.empty()) {
        return 0u;
    }
    const GfxDiagVramEstimate est = estimate_vram_usage(workload_);
    std::size_t best_idx = 0u;
    int32_t best_score = score_adapter(adapters_[0u], est, prefer_vulkan_);
    for (std::size_t i = 1u; i < adapters_.size(); ++i) {
        const int32_t s = score_adapter(adapters_[i], est, prefer_vulkan_);
        if (s > best_score) {
            best_score = s;
            best_idx = i;
        }
    }
    return best_idx;
}

std::vector<GfxDiagAdapterRow> VjLauncherGfxDiagPanel::build_table_rows() const {
    std::vector<GfxDiagAdapterRow> rows;
    rows.reserve(adapters_.size());

    for (std::size_t i = 0u; i < adapters_.size(); ++i) {
        const auto& info = adapters_[i];

        // Cap effective MSAA to adapter's reported max_msaa_samples
        GfxDiagVramWorkload effective_w = workload_;
        const uint32_t adapter_max_msaa = normalize_msaa_samples(
            (info.max_msaa_samples == 0u) ? 1u : info.max_msaa_samples);
        effective_w.msaa_samples = std::min<uint32_t>(
            normalize_msaa_samples(workload_.msaa_samples), adapter_max_msaa);
        const GfxDiagVramEstimate est = estimate_vram_usage(effective_w);

        GfxDiagAdapterRow row{};
        row.adapter_index = info.adapter_index;
        row.adapter_name = info.adapter_name;
        row.vendor_name = info.vendor_name;
        row.dedicated_vram_mib = info.dedicated_vram_mib;
        row.estimated_vram_mib = est.total_estimated_mib;
        row.effective_msaa = est.clamped_msaa_samples;
        row.selected = (i == selected_index_);

        row.vulkan_badge_text = info.supports_vulkan_13 ? "Vulkan 1.3 READY" : "Vulkan 1.3 UNAVAILABLE";
        row.d3d11_badge_text = info.supports_d3d11_fl11 ? "D3D11 FL11_0 READY" : "D3D11 UNSUPPORTED";

        // 85 percent dedicated VRAM threshold keeps headroom for OS desktop compositor
        const uint64_t safe_budget = (info.dedicated_vram_mib * 85ull) / 100ull;
        row.vram_headroom_ok = (est.total_estimated_mib <= safe_budget);

        if (prefer_vulkan_) {
            if (info.supports_vulkan_13) {
                row.selected_backend = GfxDiagBackendKind::Vulkan13;
                row.fallback_triggered = false;
                row.fallback_label = "Vulkan 1.3 Primary";
                row.badge = row.vram_headroom_ok
                    ? GfxDiagReadinessBadge::Ready
                    : GfxDiagReadinessBadge::WarningLowVram;
            } else if (info.supports_d3d11_fl11) {
                row.selected_backend = GfxDiagBackendKind::Direct3D11;
                row.fallback_triggered = true;
                row.fallback_label = "Auto Fallback: Vulkan 1.3 -> D3D11";
                row.badge = row.vram_headroom_ok
                    ? GfxDiagReadinessBadge::Fallback
                    : GfxDiagReadinessBadge::WarningLowVram;
            } else {
                row.selected_backend = GfxDiagBackendKind::SoftwareFallback;
                row.fallback_triggered = true;
                row.fallback_label = "Unsupported GPU (No Vulkan 1.3 / D3D11)";
                row.badge = GfxDiagReadinessBadge::Unsupported;
            }
        } else {
            if (info.supports_d3d11_fl11) {
                row.selected_backend = GfxDiagBackendKind::Direct3D11;
                row.fallback_triggered = false;
                row.fallback_label = "D3D11 Primary";
                row.badge = row.vram_headroom_ok
                    ? GfxDiagReadinessBadge::Ready
                    : GfxDiagReadinessBadge::WarningLowVram;
            } else if (info.supports_vulkan_13) {
                row.selected_backend = GfxDiagBackendKind::Vulkan13;
                row.fallback_triggered = true;
                row.fallback_label = "Auto Fallback: D3D11 -> Vulkan 1.3";
                row.badge = row.vram_headroom_ok
                    ? GfxDiagReadinessBadge::Fallback
                    : GfxDiagReadinessBadge::WarningLowVram;
            } else {
                row.selected_backend = GfxDiagBackendKind::SoftwareFallback;
                row.fallback_triggered = true;
                row.fallback_label = "Unsupported GPU (No D3D11 / Vulkan 1.3)";
                row.badge = GfxDiagReadinessBadge::Unsupported;
            }
        }

        rows.push_back(std::move(row));
    }

    return rows;
}

} // namespace vj::launcher
