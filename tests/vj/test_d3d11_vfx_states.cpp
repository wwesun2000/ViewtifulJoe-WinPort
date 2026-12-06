#include "vj_d3d11_host.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", name);
    }
}

void test_cmode0_blend_key_and_write_mask() {
    using namespace vj;

    GXDrawBatch b_all{};
    b_all.color_update = true;
    b_all.alpha_update = true;
    check(Win32D3D11Host::compute_color_write_mask(b_all) == 0x0Fu,
          "CMODE0 color_update=1 & alpha_update=1 yields RGBA write mask 0x0F");

    GXDrawBatch b_rgb_only = b_all;
    b_rgb_only.alpha_update = false;
    check(Win32D3D11Host::compute_color_write_mask(b_rgb_only) == 0x07u,
          "CMODE0 color_update=1 & alpha_update=0 yields RGB-only write mask 0x07");

    GXDrawBatch b_alpha_only = b_all;
    b_alpha_only.color_update = false;
    check(Win32D3D11Host::compute_color_write_mask(b_alpha_only) == 0x08u,
          "CMODE0 color_update=0 & alpha_update=1 yields Alpha-only write mask 0x08");

    GXDrawBatch b_none = b_all;
    b_none.color_update = false;
    b_none.alpha_update = false;
    check(Win32D3D11Host::compute_color_write_mask(b_none) == 0x00u,
          "CMODE0 color_update=0 & alpha_update=0 yields zero write mask 0x00");

    const uint32_t k_all  = Win32D3D11Host::make_blend_state_key(b_all);
    const uint32_t k_rgb  = Win32D3D11Host::make_blend_state_key(b_rgb_only);
    const uint32_t k_none = Win32D3D11Host::make_blend_state_key(b_none);
    check(k_all != k_rgb && k_rgb != k_none && k_all != k_none,
          "CMODE0 write-mask bits produce distinct D3D11 blend cache keys");

    GXDrawBatch b_sub = b_all;
    b_sub.blend_subtract = true;
    check(Win32D3D11Host::make_blend_state_key(b_sub) != k_all,
          "GX_BM_SUBTRACT produces distinct D3D11 blend cache key");
}

void test_zmode_depth_key() {
    using namespace vj;

    GXDrawBatch z_off{};
    z_off.z_enable = false;
    z_off.z_write  = false;
    z_off.z_func   = GX_CMP_ALWAYS;

    GXDrawBatch z_lequal_rw{};
    z_lequal_rw.z_enable = true;
    z_lequal_rw.z_write  = true;
    z_lequal_rw.z_func   = GX_CMP_LEQUAL;

    GXDrawBatch z_lequal_ro = z_lequal_rw;
    z_lequal_ro.z_write = false;

    GXDrawBatch z_gequal_rw = z_lequal_rw;
    z_gequal_rw.z_func = GX_CMP_GEQUAL;

    const uint32_t k_off = Win32D3D11Host::make_depth_state_key(z_off);
    const uint32_t k_rw  = Win32D3D11Host::make_depth_state_key(z_lequal_rw);
    const uint32_t k_ro  = Win32D3D11Host::make_depth_state_key(z_lequal_ro);
    const uint32_t k_ge  = Win32D3D11Host::make_depth_state_key(z_gequal_rw);

    check(k_off != k_rw && k_rw != k_ro && k_rw != k_ge && k_ro != k_ge,
          "ZMODE enable/write/func combinations produce distinct D3D11 depth keys");
}

void test_alpha_compare_packing() {
    using namespace vj;

    GXAlphaCompareState always_pass{};
    uint32_t enable_bits = 123u;
    float alpha_ref = 0.5f;
    Win32D3D11Host::pack_alpha_compare_constants(always_pass, enable_bits, alpha_ref);
    check(enable_bits == 0u && alpha_ref == 0.0f,
          "Always-pass AlphaCompare packs to disabled (0)");

    GXAlphaCompareState cutout{};
    cutout.comp0 = GX_CMP_GEQUAL;
    cutout.ref0  = 128u;
    cutout.op    = GX_AOP_AND;
    cutout.comp1 = GX_CMP_ALWAYS;
    cutout.ref1  = 0u;
    Win32D3D11Host::pack_alpha_compare_constants(cutout, enable_bits, alpha_ref);
    check((enable_bits & 0x80000000u) != 0u, "Cutout AlphaCompare sets bit 31 exact-mode flag");
    check((enable_bits & 0xFFu) == 128u, "Cutout AlphaCompare packs ref0=128");
    check(((enable_bits >> 16u) & 7u) == GX_CMP_GEQUAL, "Cutout AlphaCompare packs comp0=GEQUAL");
    check(std::fabs(alpha_ref - (128.0f / 255.0f)) < 1e-4f, "Cutout AlphaCompare packs matching float alpha_ref");
}

void test_fmv_43_mask_vs_3d_widescreen_viewport() {
    using namespace vj;

    // 16:9 (1920x1080): Live3DGameplay fills full 1920x1080 with zero pillarbox masks
    const MaskedPillarboxViewport vp3d = Win32D3D11Host::compute_surface_mask_viewport(
        PresentationSurfaceKind::Live3DGameplay, AspectRatioMode::Widescreen_16_9, 1920u, 1080u);
    check(!vp3d.has_pillarbox_masks, "Live3DGameplay on 16:9 has no 4:3 pillarbox masks");
    check(std::fabs(vp3d.content_vp.width - 1920.0f) < 1.0f && std::fabs(vp3d.content_vp.height - 1080.0f) < 1.0f,
          "Live3DGameplay on 16:9 uses full 1920x1080 widescreen viewport");
    check(vp3d.scissor[0] == 0u && vp3d.scissor[2] == 1920u && vp3d.scissor[3] == 1080u,
          "Live3DGameplay scissor matches full 1920x1080 canvas");

    // 16:9 (1920x1080): PrerenderedFmvMovie isolates centered 1440x1080 4:3 region + 240px side masks
    const MaskedPillarboxViewport vpfmv = Win32D3D11Host::compute_surface_mask_viewport(
        PresentationSurfaceKind::PrerenderedFmvMovie, AspectRatioMode::Widescreen_16_9, 1920u, 1080u);
    check(vpfmv.has_pillarbox_masks, "PrerenderedFmvMovie on 16:9 enables 4:3 pillarbox masks");
    check(std::fabs(vpfmv.content_vp.x - 240.0f) < 1.0f && std::fabs(vpfmv.content_vp.width - 1440.0f) < 1.0f,
          "PrerenderedFmvMovie on 16:9 centers 1440x1080 content viewport");
    check(std::fabs(vpfmv.left_mask_bar.width - 240.0f) < 1.0f && std::fabs(vpfmv.right_mask_bar.width - 240.0f) < 1.0f,
          "PrerenderedFmvMovie on 16:9 computes symmetric 240px film mask bars");
    check(vpfmv.scissor[0] == 240u && vpfmv.scissor[2] == 1440u && vpfmv.scissor[3] == 1080u,
          "PrerenderedFmvMovie scissor tightly clips to centered 4:3 viewport");

    // 21:9 (2520x1080): FixedAspectCard2D isolates centered 1440x1080 4:3 region + 540px side masks
    const MaskedPillarboxViewport vp21 = Win32D3D11Host::compute_surface_mask_viewport(
        PresentationSurfaceKind::FixedAspectCard2D, AspectRatioMode::Ultrawide_21_9, 2520u, 1080u);
    check(vp21.has_pillarbox_masks && vp21.scissor[0] == 540u && vp21.scissor[2] == 1440u,
          "FixedAspectCard2D on 21:9 isolates centered 1440x1080 with 540px side masks");
}

void test_cel_outline_and_hlsl_and_efb_copy_hooks() {
    using namespace vj;

    GXDrawBatch outline{};
    outline.proj_type   = 0u; // 3D perspective
    outline.cull_mode   = 1u; // GX_CULL_FRONT (inverted hull)
    outline.z_enable    = true;
    outline.tev_mode    = 4u; // passclr / solid ink outline
    check(Win32D3D11Host::is_cel_outline_pass(outline),
          "3D front-culled solid ink draw is classified as Cel-Shading outline pass");

    GXDrawBatch normal_3d = outline;
    normal_3d.cull_mode = 2u; // GX_CULL_BACK
    check(!Win32D3D11Host::is_cel_outline_pass(normal_3d),
          "Regular back-culled 3D draw is not misclassified as Cel outline");

    const char* hlsl = Win32D3D11Host::gx_tev_hlsl_source();
    check(hlsl != nullptr && std::strstr(hlsl, "uKonstColor") != nullptr &&
          std::strstr(hlsl, "uTevMode == 8u") != nullptr,
          "D3D11 GX TEV HLSL includes Konst color blending mode");

    RuntimeConfig cfg{};
    Win32D3D11Host host(cfg);
    host.register_efb_copy_target(0x00400000u);
    check(host.registered_efb_copy_target_count() == 1u, "EFB CopyTex target registration tracks address");
    host.invalidate_efb_copy_texture_cache(0x00400000u);
    check(host.efb_copy_invalidation_count() == 1ull, "EFB CopyTex invalidation increments counter");
    host.set_presentation_surface(PresentationSurfaceKind::PrerenderedFmvMovie);
    check(host.presentation_surface() == PresentationSurfaceKind::PrerenderedFmvMovie,
          "Host presentation surface state updates cleanly");
}

void test_d3d11_blend_routes_hlsl_audit_and_multipass_efb() {
    using namespace vj;

    // 1. Blend route classification across Opaque, Alpha, Additive, Subtract, and LogicOps
    GXDrawBatch b{};
    b.color_update = true;
    b.alpha_update = true;
    check(Win32D3D11Host::classify_blend_route(b) == Win32D3D11Host::D3D11BlendRoute::Opaque,
          "Default batch routes to Opaque blend state");

    b.blend_type = 1u; b.blend_src = 4u; b.blend_dst = 5u;
    check(Win32D3D11Host::classify_blend_route(b) == Win32D3D11Host::D3D11BlendRoute::AlphaStandard,
          "SRC_ALPHA / INV_SRC_ALPHA routes to AlphaStandard");

    b.blend_src = 4u; b.blend_dst = 1u;
    check(Win32D3D11Host::classify_blend_route(b) == Win32D3D11Host::D3D11BlendRoute::Additive,
          "SRC_ALPHA / ONE routes to Additive");

    b.blend_subtract = true;
    check(Win32D3D11Host::classify_blend_route(b) == Win32D3D11Host::D3D11BlendRoute::Subtract,
          "blend_subtract routes to Subtract (REV_SUBTRACT)");

    GXDrawBatch b_lo{};
    b_lo.blend_type = 0u; b_lo.blend_logic_en = true; b_lo.blend_logic_op = 0u;
    check(Win32D3D11Host::classify_blend_route(b_lo) == Win32D3D11Host::D3D11BlendRoute::LogicClear,
          "GX_LO_CLEAR routes to LogicClear");
    b_lo.blend_logic_op = 5u;
    check(Win32D3D11Host::classify_blend_route(b_lo) == Win32D3D11Host::D3D11BlendRoute::LogicNoop,
          "GX_LO_NOOP routes to LogicNoop");
    b_lo.blend_logic_op = 10u;
    check(Win32D3D11Host::classify_blend_route(b_lo) == Win32D3D11Host::D3D11BlendRoute::LogicInv,
          "GX_LO_INV routes to LogicInv");

    // 2. Cel outline pass rejects alpha-blended VFX spheres while accepting subtractive/opaque outlines
    GXDrawBatch vfx_sphere{};
    vfx_sphere.proj_type   = 0u;
    vfx_sphere.cull_mode   = 1u;
    vfx_sphere.z_enable    = true;
    vfx_sphere.blend_type  = 1u;
    vfx_sphere.tev_mode    = 4u;
    check(!Win32D3D11Host::is_cel_outline_pass(vfx_sphere),
          "Alpha-blended front-culled VFX sphere is not misclassified as Cel outline");
    vfx_sphere.blend_subtract = true;
    check(Win32D3D11Host::is_cel_outline_pass(vfx_sphere),
          "Subtractive front-culled ink pass is classified as Cel outline");

    // 3. AlphaCompare ALWAYS_FAIL and XOR/XNOR packing
    GXAlphaCompareState fail_ac{};
    fail_ac.comp0 = GX_CMP_NEVER;
    fail_ac.comp1 = GX_CMP_NEVER;
    fail_ac.op    = GX_AOP_OR;
    uint32_t en_bits = 0u;
    float ref_f = 0.0f;
    Win32D3D11Host::pack_alpha_compare_constants(fail_ac, en_bits, ref_f);
    check((en_bits & 0x80000000u) != 0u && ref_f >= 1.5f,
          "Always-fail AlphaCompare packs exact-mode flag with high discard ref");

    // 4. HLSL static audit: TEV modes 8/9, AlphaCompare discard, and zero reserved 'pass' identifier
    const char* tev_hlsl  = Win32D3D11Host::gx_tev_hlsl_source();
    const char* fxaa_hlsl = Win32D3D11Host::fxaa_post_hlsl_source();
    check(tev_hlsl != nullptr && std::strstr(tev_hlsl, "uTevMode == 9u") != nullptr &&
          std::strstr(tev_hlsl, "alpha_pass") != nullptr && std::strstr(tev_hlsl, "discard;") != nullptr,
          "GX TEV HLSL includes mode 9 Konst lerp, alpha_pass, and discard");
    check(std::strstr(tev_hlsl, "bool pass ") == nullptr && std::strstr(tev_hlsl, " pass =") == nullptr,
          "GX TEV HLSL avoids reserved HLSL keyword 'pass'");
    check(fxaa_hlsl != nullptr && std::strstr(fxaa_hlsl, "PSFxaaMain") != nullptr &&
          std::strstr(fxaa_hlsl, "bool pass ") == nullptr,
          "FXAA HLSL exposes PSFxaaMain without reserved HLSL keyword 'pass'");

    // 5. Multi-pass EFB CopyTex invalidation auto-registration and monotonic generation counter
    RuntimeConfig cfg{};
    Win32D3D11Host host(cfg);
    host.invalidate_efb_copy_texture_cache(0x00480000u);
    check(host.is_efb_copy_target(0x00480000u),
          "Direct EFB CopyTex invalidation auto-registers target address");
    check(host.efb_copy_generation() == 1ull && host.efb_copy_invalidation_count() == 1ull,
          "EFB CopyTex generation increments monotonically on targeted invalidation");
    host.invalidate_efb_copy_texture_cache(0u);
    check(host.efb_copy_generation() == 2ull && host.efb_copy_invalidation_count() == 2ull,
          "Global EFB CopyTex invalidation increments generation counter");
}

} // namespace

int main() {
    test_cmode0_blend_key_and_write_mask();
    test_zmode_depth_key();
    test_alpha_compare_packing();
    test_fmv_43_mask_vs_3d_widescreen_viewport();
    test_cel_outline_and_hlsl_and_efb_copy_hooks();
    test_d3d11_blend_routes_hlsl_audit_and_multipass_efb();

    std::printf("[test_d3d11_vfx_states] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
