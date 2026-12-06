#include "vj_launcher_gfx_diag_panel.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
    }
}

#define CHECK(x) check((x), #x, __LINE__)

} // namespace

int main() {
    using namespace vj::launcher;

    // 1. DEC-004 zero-motion static compliance verification
    constexpr auto comp = VjLauncherGfxDiagPanel::static_compliance();
    CHECK(comp.zero_motion_static_only);
    CHECK(!comp.uses_timers);
    CHECK(!comp.uses_animations);
    CHECK(!comp.uses_win32_headers);

    // 2. EFB scale clamping (1x..6x) and MSAA normalization ({1, 2, 4, 8})
    CHECK(VjLauncherGfxDiagPanel::clamp_efb_scale(0u) == 1u);
    CHECK(VjLauncherGfxDiagPanel::clamp_efb_scale(1u) == 1u);
    CHECK(VjLauncherGfxDiagPanel::clamp_efb_scale(4u) == 4u);
    CHECK(VjLauncherGfxDiagPanel::clamp_efb_scale(9u) == 6u);

    CHECK(VjLauncherGfxDiagPanel::normalize_msaa_samples(0u) == 1u);
    CHECK(VjLauncherGfxDiagPanel::normalize_msaa_samples(3u) == 2u);
    CHECK(VjLauncherGfxDiagPanel::normalize_msaa_samples(6u) == 4u);
    CHECK(VjLauncherGfxDiagPanel::normalize_msaa_samples(16u) == 8u);

    // 3. Monotonic VRAM math across 1x..6x EFB + MSAA + HD texture pack
    uint64_t prev_vram = 0ull;
    for (uint32_t scale = 1u; scale <= 6u; ++scale) {
        GfxDiagVramWorkload w{};
        w.efb_scale = scale;
        w.msaa_samples = 4u;
        w.hd_texture_pack_enabled = false;
        const auto est = VjLauncherGfxDiagPanel::estimate_vram_usage(w);
        CHECK(est.clamped_efb_scale == scale);
        CHECK(est.render_width == 640u * scale);
        CHECK(est.render_height == 528u * scale);
        CHECK(est.total_estimated_mib > prev_vram);
        prev_vram = est.total_estimated_mib;
    }

    // MSAA 1x < 4x < 8x at 4x EFB
    GfxDiagVramWorkload w_m1{4u, 1u, false, 512ull, false, true};
    GfxDiagVramWorkload w_m4{4u, 4u, false, 512ull, false, true};
    GfxDiagVramWorkload w_m8{4u, 8u, false, 512ull, false, true};
    const auto e_m1 = VjLauncherGfxDiagPanel::estimate_vram_usage(w_m1);
    const auto e_m4 = VjLauncherGfxDiagPanel::estimate_vram_usage(w_m4);
    const auto e_m8 = VjLauncherGfxDiagPanel::estimate_vram_usage(w_m8);
    CHECK(e_m1.efb_and_msaa_mib < e_m4.efb_and_msaa_mib);
    CHECK(e_m4.efb_and_msaa_mib < e_m8.efb_and_msaa_mib);

    // HD texture pack adds exact configured MiB
    GfxDiagVramWorkload w_hd = w_m4;
    w_hd.hd_texture_pack_enabled = true;
    w_hd.hd_texture_pack_mib = 1024ull;
    const auto e_hd = VjLauncherGfxDiagPanel::estimate_vram_usage(w_hd);
    CHECK(e_hd.hd_pack_mib == 1024ull);
    CHECK(e_hd.total_estimated_mib == e_m4.total_estimated_mib + 1024ull);

    // 4. Adapter table rows: Vulkan 1.3 primary, Vulkan->D3D11 fallback, low-VRAM warning, unsupported
    VjLauncherGfxDiagPanel panel;
    panel.set_prefer_vulkan(true);
    panel.set_workload(GfxDiagVramWorkload{4u, 4u, true, 1024ull, false, true});

    std::vector<GfxDiagAdapterInfo> adapters = {
        {0u, "Integrated Graphics",    "Intel",  1024ull, 4096ull, false, true,  false, false, 4u},
        {1u, "GeForce RTX 4070",       "NVIDIA", 12288ull, 8192ull, true,  true,  true,  true,  8u},
        {2u, "Legacy DX11 Discrete",   "AMD",    4096ull, 4096ull, false, true,  false, true,  4u},
        {3u, "Basic Display Adapter",  "MS",     256ull,  512ull,  false, false, false, false, 1u}
    };
    panel.set_adapters(adapters);

    // Recommended adapter should automatically pick RTX 4070 (index 1)
    CHECK(panel.recommended_adapter_index() == 1u);
    CHECK(panel.selected_adapter_index() == 1u);

    const auto rows = panel.build_table_rows();
    CHECK(rows.size() == 4u);

    // Row 0: Integrated GPU without Vulkan 1.3 + low VRAM (1024 MiB < estimate)
    CHECK(rows[0u].selected_backend == GfxDiagBackendKind::Direct3D11);
    CHECK(rows[0u].fallback_triggered);
    CHECK(rows[0u].fallback_label.find("Vulkan 1.3 -> D3D11") != std::string::npos);
    CHECK(!rows[0u].vram_headroom_ok);
    CHECK(rows[0u].badge == GfxDiagReadinessBadge::WarningLowVram);

    // Row 1: RTX 4070 -> Vulkan 1.3 Primary Ready
    CHECK(rows[1u].selected_backend == GfxDiagBackendKind::Vulkan13);
    CHECK(!rows[1u].fallback_triggered);
    CHECK(rows[1u].badge == GfxDiagReadinessBadge::Ready);
    CHECK(rows[1u].vram_headroom_ok);
    CHECK(rows[1u].selected);
    CHECK(rows[1u].vulkan_badge_text == "Vulkan 1.3 READY");

    // Row 2: Legacy DX11 Discrete (4096 MiB) -> Vulkan->D3D11 Fallback with sufficient VRAM
    CHECK(rows[2u].selected_backend == GfxDiagBackendKind::Direct3D11);
    CHECK(rows[2u].fallback_triggered);
    CHECK(rows[2u].fallback_label.find("Vulkan 1.3 -> D3D11") != std::string::npos);
    CHECK(rows[2u].vram_headroom_ok);
    CHECK(rows[2u].badge == GfxDiagReadinessBadge::Fallback);

    // Row 3: Unsupported adapter
    CHECK(rows[3u].selected_backend == GfxDiagBackendKind::SoftwareFallback);
    CHECK(rows[3u].badge == GfxDiagReadinessBadge::Unsupported);

    // 5. Manual selection & out-of-range guard
    CHECK(panel.select_adapter(2u));
    CHECK(panel.selected_adapter_index() == 2u);
    CHECK(!panel.select_adapter(99u));
    CHECK(panel.selected_adapter_index() == 2u);

    std::cout << "VjLauncherGfxDiagPanel tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 24) ? 0 : 1;
}
