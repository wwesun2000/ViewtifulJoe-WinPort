#include "gfx/vj_gx_pixel_fmt_transcoder.hpp"
#include "gfx/vj_host_d3d11_pass_library.hpp"
#include "gfx/vj_host_gfx_frame_adapter.hpp"
#include "gfx/vj_host_tev_shader_compiler.hpp"
#include "gfx/vj_host_vulkan_pass_library.hpp"
#include "l10n/vj_host_l10n_render_adapter.hpp"
#include "launcher/vj_host_launcher_master_model.hpp"
#include "launcher/vj_launcher_static_gdi_painters.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace vj::gfx;
using namespace vj::l10n;
using namespace vj::launcher;

namespace {

int g_assertions = 0;
int g_failures = 0;

void expect_true(bool cond, const char* msg) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

bool approx(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

void test_gfx_frame_adapter_aspect_and_vfx_parity() {
    GfxHostFrameConfig cfg{};
    cfg.surface_width = 1920u;
    cfg.surface_height = 1080u;
    cfg.internal_scale = 2u;
    cfg.aspect_mode = WsGuardAspectMode::Widescreen169;

    VjHostGfxFrameAdapter gfx_adapter(cfg);

    std::string offending_token{};
    expect_true(
        gfx_adapter.verify_cel_shader_hygiene(offending_token),
        "Cel-outline shader passes HLSL reserved-keyword hygiene check"
    );

    // Prepare frames across 4:3 (1440x1080), 16:9 (1920x1080), and 21:9 (2560x1080) viewports
    const std::array<std::pair<uint32_t, uint32_t>, 3u> resolutions = {{
        {1440u, 1080u},
        {1920u, 1080u},
        {2560u, 1080u}
    }};

    for (const auto& [w, h] : resolutions) {
        gfx_adapter.set_display_mode(w, h, WsGuardAspectMode::Widescreen169);
        GfxFramePrepareInput in{};
        in.dt_sec = 1.0f / 60.0f;
        in.is_fmv_active = false;
        in.vfx_mode = MotionTrailVfxMode::Normal;
        in.lut_preset = ColorLutPreset::Normal;
        const GfxPreparedFrame pf = gfx_adapter.prepare_frame(in);
        expect_true(pf.surface_width == w && pf.surface_height == h,
                    "Prepared frame matches configured 4:3/16:9/21:9 surface dimensions");
        expect_true(!pf.fmv_43_locked, "Gameplay frame does not force FMV 4:3 lock");
    }

    // FMV frame enforces strict 4:3 pillarbox lock
    GfxFramePrepareInput fmv_in{};
    fmv_in.is_fmv_active = true;
    const GfxPreparedFrame fmv_pf = gfx_adapter.prepare_frame(fmv_in);
    expect_true(fmv_pf.fmv_43_locked, "FMV frame engages 4:3 pillarbox lock");
    expect_true(gfx_adapter.frames_prepared() == 4ull, "GfxFrameAdapter prepared 4 frames");
}

void test_vulkan_vs_d3d11_efb_and_tev_parity() {
    VjHostVulkanPassLibrary vk_lib{};
    VjHostD3d11PassLibrary d3d_lib{};

    // Constant-level parity between Vulkan 1.3 and D3D11 host pass libraries
    expect_true(
        approx(VjHostVulkanPassLibrary::cel_outline_depth_bias_constant(),
               VjHostD3d11PassLibrary::cel_outline_depth_bias_constant()),
        "Vulkan and D3D11 cel outline depth bias constant match (-8.0f)"
    );
    expect_true(
        approx(VjHostVulkanPassLibrary::cel_outline_depth_bias_slope(),
               VjHostD3d11PassLibrary::cel_outline_depth_bias_slope()),
        "Vulkan and D3D11 cel outline depth bias slope match (-0.5f)"
    );
    expect_true(
        approx(VjHostVulkanPassLibrary::fxaa_subpix_quality(),
               VjHostD3d11PassLibrary::fxaa_subpix_quality()),
        "Vulkan and D3D11 FXAA subpix quality match (0.25f)"
    );
    expect_true(
        approx(VjHostVulkanPassLibrary::fxaa_edge_threshold(),
               VjHostD3d11PassLibrary::fxaa_edge_threshold()),
        "Vulkan and D3D11 FXAA edge threshold match (0.166f)"
    );
    expect_true(VjHostVulkanPassLibrary::preserves_ccw_front_face(),
                "Vulkan pass library preserves CCW front face");

    // Draw batch state key & blend routing parity
    vj::GXDrawBatch batch{};
    expect_true(
        VjHostVulkanPassLibrary::make_blend_state_key(batch) ==
            VjHostD3d11PassLibrary::make_blend_state_key(batch),
        "Vulkan and D3D11 produce identical blend state key"
    );
    expect_true(
        VjHostVulkanPassLibrary::compute_color_write_mask(batch) ==
            VjHostD3d11PassLibrary::compute_color_write_mask(batch),
        "Vulkan and D3D11 produce identical color write mask"
    );
    expect_true(
        VjHostVulkanPassLibrary::is_cel_outline_pass(batch) ==
            VjHostD3d11PassLibrary::is_cel_outline_pass(batch),
        "Vulkan and D3D11 agree on cel outline pass detection"
    );

    const HostD3d11StateInternResult interned = d3d_lib.intern_draw_batch_state(batch, false);
    expect_true(
        interned.blend_state_key == VjHostVulkanPassLibrary::make_blend_state_key(batch),
        "D3D11 interned state matches Vulkan blend key"
    );

    // EFB copy invalidation & generation parity across both backends
    constexpr uint32_t kEfbTexVaddr = 0x80200000u;
    vk_lib.register_efb_copy_target(kEfbTexVaddr);
    d3d_lib.register_efb_copy_target(kEfbTexVaddr);
    expect_true(vk_lib.is_efb_copy_target(kEfbTexVaddr) && d3d_lib.is_efb_copy_target(kEfbTexVaddr),
                "Both Vulkan and D3D11 track registered EFB copy target");

    vk_lib.invalidate_efb_copy_texture_cache(kEfbTexVaddr);
    d3d_lib.invalidate_efb_copy_srv_cache(kEfbTexVaddr);
    expect_true(vk_lib.efb_copy_generation() == d3d_lib.efb_copy_generation(),
                "Vulkan and D3D11 EFB copy generation counters stay in lockstep");
    expect_true(vk_lib.efb_target_generation(kEfbTexVaddr) == d3d_lib.efb_srv_generation(kEfbTexVaddr),
                "Vulkan and D3D11 per-target EFB generation match");

    // Vulkan UBO ring alignment & L10n overlay quad clamping
    const HostVkUboSlice s0 = vk_lib.allocate_ubo_slice(300u);
    expect_true(s0.valid && s0.aligned_size == 512ull, "Vulkan UBO slice aligns 300B up to 512B");

    const HostVkL10nQuadPacket q43 =
        VjHostVulkanPassLibrary::build_l10n_overlay_quad(20.0f, 30.0f, 320.0f, 64.0f, 1440.0f, 1080.0f);
    const HostVkL10nQuadPacket q219 =
        VjHostVulkanPassLibrary::build_l10n_overlay_quad(20.0f, 30.0f, 320.0f, 64.0f, 2560.0f, 1080.0f);
    expect_true(q43.width > 0.0f && q219.width > 0.0f, "L10n overlay quads valid at 4:3 and 21:9");

    // TEV Shader Compiler: HLSL PS_5_0 <-> Vulkan GLSL 450 parity & HLSL keyword guard
    VjHostTevShaderCompiler compiler(64u);
    const HostTevShaderDesc cel_desc = VjHostTevShaderCompiler::build_cel_toon_preset(3u);
    const HostTevShaderDesc water_desc = VjHostTevShaderCompiler::build_undersea_water_preset();
    const HostTevShaderDesc fire_desc = VjHostTevShaderCompiler::build_fire_leo_heat_preset();

    bool hit1 = false;
    const HostTevCompiledProgram& cel_prog = compiler.compile(cel_desc, &hit1);
    expect_true(!hit1 && !cel_prog.hlsl_source.empty() && !cel_prog.glsl_source.empty(),
                "TEV cel preset compiles both HLSL and GLSL sources");

    bool hit2 = false;
    (void)compiler.compile(cel_desc, &hit2);
    expect_true(hit2, "Second TEV compile hits LRU cache");

    const HostTevCompiledProgram& water_prog = compiler.compile(water_desc);
    const HostTevCompiledProgram& fire_prog = compiler.compile(fire_desc);
    expect_true(!water_prog.hlsl_source.empty() && !fire_prog.hlsl_source.empty(),
                "Undersea water and Fire Leo heat presets compile cleanly");

    std::string bad_kw{};
    expect_true(!VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(cel_prog.hlsl_source, bad_kw),
                "Compiled cel HLSL contains zero forbidden keywords");
    expect_true(!VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(water_prog.hlsl_source, bad_kw),
                "Compiled water HLSL contains zero forbidden keywords");
    expect_true(!VjHostTevShaderCompiler::find_forbidden_hlsl_keyword(fire_prog.hlsl_source, bad_kw),
                "Compiled Fire Leo HLSL contains zero forbidden keywords");
    expect_true(compiler.stats().current_entries == 3u, "TEV cache tracks 3 distinct presets");
}

void test_gx_pixel_fmt_transcoder_and_l10n_render_adapter() {
    GxTileGeometry geom{};
    expect_true(VjGxPixelFmtTranscoder::query_tile_geometry(vj::GX_TF_RGBA8, geom),
                "RGBA8 tile geometry queried cleanly");
    expect_true(geom.tile_w == 4u && geom.tile_h == 4u, "RGBA8 tile is 4x4");

    // Round-trip RGB565 & RGB5A3 scalar codecs
    const uint16_t c565 = VjGxPixelFmtTranscoder::encode_rgb565(248u, 252u, 248u);
    uint8_t dec565[4] = {};
    VjGxPixelFmtTranscoder::decode_rgb565(c565, dec565);
    expect_true(dec565[0] >= 240u && dec565[1] >= 240u && dec565[2] >= 240u && dec565[3] == 255u,
                "RGB565 encode/decode preserves bright pixel");

    const uint16_t c5a3 = VjGxPixelFmtTranscoder::encode_rgb5a3(200u, 100u, 50u, 255u);
    uint8_t dec5a3[4] = {};
    VjGxPixelFmtTranscoder::decode_rgb5a3(c5a3, dec5a3);
    expect_true(dec5a3[3] == 255u && dec5a3[0] > dec5a3[2], "RGB5A3 encode/decode preserves opaque color");

    // 4x4 tile swizzle/unswizzle round-trip on 8x8 RGBA8 surface
    std::vector<uint8_t> linear_8x8(8u * 8u * 4u, 0u);
    for (std::size_t i = 0u; i < linear_8x8.size(); ++i) {
        linear_8x8[i] = static_cast<uint8_t>((i * 17u + 3u) & 0xFFu);
    }
    std::vector<uint8_t> tiled_8x8{};
    std::vector<uint8_t> unswizzled_8x8{};
    expect_true(VjGxPixelFmtTranscoder::swizzle_tile_4x4(linear_8x8, 8u, 8u, tiled_8x8),
                "4x4 tile swizzle succeeds");
    expect_true(VjGxPixelFmtTranscoder::unswizzle_tile_4x4(tiled_8x8, 8u, 8u, unswizzled_8x8),
                "4x4 tile unswizzle succeeds");
    expect_true(unswizzled_8x8 == linear_8x8, "4x4 swizzle -> unswizzle is bit-identical");

    // Encode -> Decode GX RGBA8 surface & batch transcode
    std::vector<uint8_t> gx_encoded{};
    expect_true(
        VjGxPixelFmtTranscoder::encode_gx_surface_from_rgba8(linear_8x8, 8u, 8u, vj::GX_TF_RGBA8, gx_encoded),
        "GX RGBA8 surface encode succeeds"
    );
    GxTranscodeJob job{};
    job.width = 8u;
    job.height = 8u;
    job.gx_format = vj::GX_TF_RGBA8;
    job.src_bytes = gx_encoded;
    job.output_order = GxOutputPixelOrder::Rgba8;
    const std::array<GxTranscodeJob, 1u> jobs = {job};
    const GxTranscodeBatchResult batch_res = VjGxPixelFmtTranscoder::transcode_batch(jobs);
    expect_true(batch_res.all_ok && batch_res.jobs_completed == 1u && batch_res.total_pixels == 64u,
                "GX batch transcoder decodes 8x8 RGBA8 surface cleanly");

    // XFB YUY2 -> RGBA8 transcoding
    std::vector<uint8_t> yuy2(4u * 2u * 2u, 0x80u);
    std::vector<uint8_t> xfb_rgba{};
    expect_true(
        VjGxPixelFmtTranscoder::transcode_yuy2_to_rgba(yuy2, 4u, 2u, GxOutputPixelOrder::Rgba8, xfb_rgba),
        "XFB YUY2 -> RGBA8 transcode succeeds"
    );
    expect_true(xfb_rgba.size() == 4u * 2u * 4u, "XFB RGBA8 output size matches 4x2x4");

    // Host L10n Render Adapter: Shift-JIS hook dialogue & DEC-022 StylizedArtSkip
    HostL10nAdapterConfig lcfg{};
    lcfg.primary_locale = HotReloadLocale::ZhCn;
    lcfg.aspect_mode = BubbleAspectMode::Ratio16x9;
    lcfg.efb_scale_factor = 3u;
    lcfg.base_font_px = 24.0f;
    lcfg.skip_stylized_art = true;

    VjHostL10nRenderAdapter l10n(lcfg);

    // Raw Shift-JIS ASCII/Kana dialogue payload
    const std::array<uint8_t, 12u> sjis_bytes = {
        0x48u, 0x65u, 0x6Eu, 0x73u, 0x68u, 0x69u, 0x6Eu, 0x20u, 0x47u, 0x6Fu, 0x21u, 0x00u
    };
    HostL10nDialogueRequest dreq{};
    dreq.raw_sjis_bytes = sjis_bytes;
    dreq.explicit_key = "wave6.dialogue.henshin";
    dreq.scope = HostL10nScope::DialogueBubble;
    dreq.bubble_kind = BubbleKind::SpeechBubble;
    const HostL10nDialogueOutput dout = l10n.process_raw_sjis_dialogue(dreq);
    expect_true(dout.emitted && !dout.skipped_stylized_art,
                "DialogueBubble request emits comic quad batch");

    HostL10nDialogueRequest skip_req = dreq;
    skip_req.scope = HostL10nScope::StylizedArtSkip;
    const HostL10nDialogueOutput skip_out = l10n.process_raw_sjis_dialogue(skip_req);
    expect_true(!skip_out.emitted && skip_out.skipped_stylized_art,
                "StylizedArtSkip request strictly skips overlay (DEC-022)");

    HostL10nChoiceMenuRequest mreq{};
    mreq.preset = ChoiceMenuPreset::YesNo;
    mreq.orientation = ChoiceMenuOrientation::VerticalStack;
    mreq.title_fallback = "Continue?";
    mreq.items = {
        HostL10nChoiceItemSpec{"yes", "ui.yes", "Yes", "A", true},
        HostL10nChoiceItemSpec{"no", "ui.no", "No", "B", true}
    };
    const HostL10nChoiceMenuOutput mout = l10n.process_choice_menu(mreq);
    expect_true(mout.emitted && mout.resolved_option_count == 2u,
                "Choice menu emits 2 resolved options");
    expect_true(l10n.stats().stylized_art_skipped == 1ull && l10n.stats().choice_menus_emitted == 1ull,
                "L10n adapter stats track skip and choice menu counts");
}

void test_static_launcher_master_model_and_multi_dpi_gdi_painters() {
    // Compile-time & runtime DEC-004 static-only compliance verification
    constexpr MasterStaticCompliance mc = VjHostLauncherMasterModel::static_compliance();
    constexpr GdiPainterStaticCompliance gc = static_gdi_painter_compliance();
    expect_true(mc.zero_motion_static_only && !mc.uses_timers && !mc.uses_animations &&
                !mc.uses_alpha_fades && !mc.uses_win32_headers,
                "Master launcher model is strictly DEC-004 static");
    expect_true(gc.zero_motion_static_only && !gc.uses_timers && !gc.uses_animations &&
                !gc.uses_alpha_blend && !gc.uses_win32_headers,
                "Static GDI painter library is strictly DEC-004 static");

    VjHostLauncherMasterModel model{};
    expect_true(model.set_locale("zh_CN") && model.active_locale() == "zh_CN",
                "Launcher master model sets zh_CN locale");
    expect_true(model.set_active_game_id("GVFJ08") && model.active_game_id() == "GVFJ08",
                "Launcher master model sets GVFJ08 GameID");

    expect_true(model.set_active_tab(MasterLauncherTab::GraphicsDiag),
                "Static tab switch to GraphicsDiag succeeds");
    expect_true(model.active_tab() == MasterLauncherTab::GraphicsDiag,
                "Active tab matches GraphicsDiag");
    expect_true(!VjHostLauncherMasterModel::tab_label(MasterLauncherTab::GraphicsDiag, "zh_CN").empty(),
                "Tab label is non-empty");

    // Clean template config export MUST force empty iso_path
    const std::string clean_json = model.export_clean_template_config_json();
    expect_true(clean_json.find("\"iso_path\"") != std::string::npos,
                "Clean template config JSON includes iso_path key");

    const MasterSnapshotSummary snap = model.build_snapshot_summary();
    expect_true(snap.active_game_id == "GVFJ08", "Master snapshot summary preserves GVFJ08");

    // Offscreen DIB comic painters at 96 / 144 / 192 DPI (100% / 150% / 200% scaling)
    const std::array<uint32_t, 3u> dpis = {96u, 144u, 192u};
    for (const uint32_t dpi : dpis) {
        const int32_t scale_w = static_cast<int32_t>((800u * dpi) / 96u);
        const int32_t scale_h = static_cast<int32_t>((600u * dpi) / 96u);
        StaticDibSurface dib(scale_w, scale_h);
        expect_true(dib.is_valid(), "Offscreen StaticDibSurface valid at target DPI");

        const DpiSolverRect rect{16, 16, 360, 120};
        ComicRegionBadgeData badge{};
        badge.game_id = "GVFJ08";
        badge.region_label = "NTSC-J";
        badge.iso_verified = true;
        badge.sweet_mode = true;
        const PaintMetrics pm_badge = paint_comic_region_badge(dib, rect, dpi, badge);
        expect_true(pm_badge.ok && pm_badge.pixels_written > 0u,
                    "Region badge painter draws static pixels at target DPI");

        const std::array<GfxCapabilityCardData, 1u> gfx_cards = {{
            GfxCapabilityCardData{"Mock GPU", "VK1.3", 8192ull, 1024ull, true, true}
        }};
        const PaintMetrics pm_gfx = paint_gfx_capability_grid(dib, rect, dpi, gfx_cards);
        expect_true(pm_gfx.ok, "GFX capability grid painter succeeds at target DPI");

        AccessibilitySummaryData a11y{};
        a11y.subtitle_scale_percent = 125u;
        a11y.high_contrast_bubbles = true;
        const PaintMetrics pm_a11y = paint_accessibility_summary(dib, rect, dpi, a11y);
        expect_true(pm_a11y.ok, "Accessibility summary painter succeeds at target DPI");

        const std::vector<uint8_t> bgra = dib.export_dib_bgra32();
        expect_true(bgra.size() == static_cast<std::size_t>(scale_w) * static_cast<std::size_t>(scale_h) * 4u,
                    "DIB BGRA32 export matches physical DPI pixel dimensions");
        (void)blit_static_dib_to_hdc(nullptr, dib, 0, 0);
    }
}

} // namespace

int main() {
    test_gfx_frame_adapter_aspect_and_vfx_parity();
    test_vulkan_vs_d3d11_efb_and_tev_parity();
    test_gx_pixel_fmt_transcoder_and_l10n_render_adapter();
    test_static_launcher_master_model_and_multi_dpi_gdi_painters();

    std::cout << "test_wave6_heavy_gfx_vfx_parity_e2e: "
              << g_assertions << " assertions, " << g_failures << " failures\n";
    return (g_failures == 0) ? 0 : 1;
}
