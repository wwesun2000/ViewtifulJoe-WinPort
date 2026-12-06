#include "decompiled/vj_lift_game_camera_widescreen.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_pass = 0;
int g_fail = 0;

void check_true(bool cond, const char* msg) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] " << msg << "\n";
    }
}

void check_near(float a, float b, float eps, const char* msg) {
    const bool ok = std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= eps;
    if (ok) {
        ++g_pass;
    } else {
        ++g_fail;
        std::cerr << "[FAIL] " << msg << " (got=" << a << ", expected=" << b << ")\n";
    }
}

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::decompiled::camera_widescreen_anchors;
    using vj::runtime::Memory;

    Memory mem;
    constexpr uint32_t kFakeGSysBase       = 0x80400000u;
    constexpr uint32_t kScratchPerspMtxVa  = 0x80410000u;
    constexpr uint32_t kScratchLightMtxVa  = 0x80410100u;
    constexpr uint32_t kScratchOrthoMtxVa  = 0x80410200u;
    constexpr uint32_t kScratchTexMtxVa    = 0x80410300u;

    check_true(mem.write_u32(abi_anchors::kGSysPtrAddr, kFakeGSysBase), "write g_sys ptr");
    GSysView gsys = GSysView::resolve_from_globals(mem);
    check_true(gsys.is_valid() && gsys.base_vaddr() == kFakeGSysBase, "resolve g_sys view");
    check_true(gsys.set_camera_fovy_deg(45.0f), "seed g_sys+0x1B8C fovy=45");

    VjLiftGameCameraWidescreen lifter;
    lifter.set_aspect_preset(GxAspectPreset::Native4x3);
    check_true(lifter.seed_verified_rodata_constants(mem, true), "seed verified rodata constants (4:3)");

    // ---- 1. Native 4:3 Perspective + Light Perspective + Font Ortho ----
    check_near(mem.read_f32(kAddrPerspAspectMain), 4.0f / 3.0f, 1e-5f, "4:3 main aspect at 0x801F6880");
    check_near(mem.read_f32(kAddrLightAspect), 4.0f / 3.0f, 1e-5f, "4:3 light aspect at 0x8020DD18");

    check_true(lifter.lift_primary_3d_perspective(mem, 0.0f, kScratchPerspMtxVa), "lift 4:3 3D perspective");
    BeMtx44 mtx_4x3{};
    check_true(gsys.read_cached_3d_proj_mtx(mtx_4x3), "read cached 4:3 BeMtx44 from g_sys+0x1A3C");
    BeMtx44 mtx_4x3_out{};
    check_true(BeMtx44::read_from(mem, kScratchPerspMtxVa, mtx_4x3_out), "read 4:3 BeMtx44 from out_mtx_va");
    const float cot45 = 1.0f / std::tan(22.5f * 3.14159265358979323846f / 180.0f);
    check_near(mtx_4x3.m[1][1], cot45, 1e-4f, "4:3 m[1][1] == cot(fovy/2)");
    check_near(mtx_4x3.m[0][0], cot45 / (4.0f / 3.0f), 1e-4f, "4:3 m[0][0] == cot / (4/3)");
    check_near(mtx_4x3.m[3][2], -1.0f, 1e-6f, "4:3 m[3][2] == -1.0");
    check_near(mtx_4x3_out.m[0][0], mtx_4x3.m[0][0], 1e-6f, "4:3 out_mtx matches g_sys+0x1A3C");

    check_true(lifter.lift_font_2d_ortho_setup(mem, kScratchOrthoMtxVa), "lift 4:3 font 2D ortho");
    BeMtx44 ortho_4x3{};
    check_true(BeMtx44::read_from(mem, kScratchOrthoMtxVa, ortho_4x3), "read 4:3 font BeMtx44");
    check_near(ortho_4x3.m[0][0], 2.0f / 512.0f, 1e-6f, "4:3 ortho m[0][0] == 2/512");
    check_near(ortho_4x3.m[0][3], -1.0f, 1e-5f, "4:3 ortho m[0][3] == -1.0");
    check_near(ortho_4x3.m[1][1], -2.0f / 448.0f, 1e-6f, "4:3 ortho m[1][1] == -2/448");
    check_near(ortho_4x3.m[3][3], 1.0f, 1e-6f, "4:3 ortho m[3][3] == 1.0");

    // ---- 2. Widescreen 16:9 Perspective + Light Perspective + Centered Font Ortho ----
    lifter.set_aspect_preset(GxAspectPreset::Widescreen16x9);
    check_true(lifter.lift_primary_3d_perspective(mem, 50.0f, kScratchPerspMtxVa), "lift 16:9 3D perspective fovy=50");
    check_near(mem.read_f32(kAddrPerspAspectMain), 16.0f / 9.0f, 1e-5f, "16:9 main aspect updated at 0x801F6880");
    check_near(mem.read_f32(kAddrLightAspect), 16.0f / 9.0f, 1e-5f, "16:9 light aspect updated at 0x8020DD18");
    check_near(gsys.camera_fovy_deg(), 50.0f, 1e-4f, "g_sys+0x1B8C updated to 50 deg");

    BeMtx44 mtx_16x9{};
    check_true(gsys.read_cached_3d_proj_mtx(mtx_16x9), "read 16:9 BeMtx44 from g_sys+0x1A3C");
    const float cot50 = 1.0f / std::tan(25.0f * 3.14159265358979323846f / 180.0f);
    check_near(mtx_16x9.m[1][1], cot50, 1e-4f, "16:9 m[1][1] == cot(25 deg)");
    check_near(mtx_16x9.m[0][0], cot50 / (16.0f / 9.0f), 1e-4f, "16:9 m[0][0] widened for 16:9");

    check_true(lifter.lift_light_texture_perspective(mem, kScratchLightMtxVa), "lift 16:9 light perspective");
    BeMtx34 light_16x9{};
    check_true(BeMtx34::read_from(mem, kScratchLightMtxVa, light_16x9), "read 16:9 light BeMtx34");
    check_near(light_16x9.m[0][0], (cot50 / (16.0f / 9.0f)) * 0.5f, 1e-4f, "16:9 light m[0][0] matches 0.5*cot/aspect");
    check_near(light_16x9.m[1][1], cot50 * (-0.5f), 1e-4f, "16:9 light m[1][1] matches -0.5*cot");

    check_true(lifter.lift_font_2d_ortho_setup(mem, kScratchOrthoMtxVa), "lift 16:9 centered font ortho");
    BeMtx44 ortho_16x9{};
    check_true(BeMtx44::read_from(mem, kScratchOrthoMtxVa, ortho_16x9), "read 16:9 font ortho BeMtx44");
    const float ndc_left_16x9   = ortho_16x9.m[0][0] * 0.0f + ortho_16x9.m[0][3];
    const float ndc_center_16x9 = ortho_16x9.m[0][0] * 256.0f + ortho_16x9.m[0][3];
    const float ndc_right_16x9  = ortho_16x9.m[0][0] * 512.0f + ortho_16x9.m[0][3];
    check_near(ndc_left_16x9, -0.75f, 1e-4f, "16:9 font x=0 maps to NDC -0.75");
    check_near(ndc_center_16x9, 0.0f, 1e-4f, "16:9 font x=256 maps to NDC 0.0");
    check_near(ndc_right_16x9, 0.75f, 1e-4f, "16:9 font x=512 maps to NDC +0.75");

    // ---- 3. Ultrawide 21:9 Perspective + Centered Font Ortho ----
    lifter.set_aspect_preset(GxAspectPreset::Ultrawide21x9);
    check_true(lifter.lift_primary_3d_perspective(mem, 45.0f, kScratchPerspMtxVa), "lift 21:9 3D perspective");
    BeMtx44 mtx_21x9{};
    check_true(gsys.read_cached_3d_proj_mtx(mtx_21x9), "read 21:9 BeMtx44 from g_sys+0x1A3C");
    check_near(mtx_21x9.m[0][0], cot45 / (21.0f / 9.0f), 1e-4f, "21:9 m[0][0] widened for 21:9");
    check_true(mtx_21x9.m[0][0] < mtx_16x9.m[0][0], "21:9 m[0][0] < 16:9 m[0][0]");

    check_true(lifter.lift_font_2d_ortho_setup(mem, kScratchOrthoMtxVa), "lift 21:9 centered font ortho");
    BeMtx44 ortho_21x9{};
    check_true(BeMtx44::read_from(mem, kScratchOrthoMtxVa, ortho_21x9), "read 21:9 font ortho BeMtx44");
    const float expected_ndc_21x9 = (4.0f / 3.0f) / (21.0f / 9.0f);
    check_near(ortho_21x9.m[0][0] * 0.0f + ortho_21x9.m[0][3], -expected_ndc_21x9, 1e-4f, "21:9 font x=0 centered NDC");
    check_near(ortho_21x9.m[0][0] * 256.0f + ortho_21x9.m[0][3], 0.0f, 1e-4f, "21:9 font x=256 centered at NDC 0.0");
    check_near(ortho_21x9.m[0][0] * 512.0f + ortho_21x9.m[0][3], expected_ndc_21x9, 1e-4f, "21:9 font x=512 centered NDC");

    // ---- 4. Built-in Font Glyph Extract (0x8000BF7C) & Tex/Vtx Setup (0x8000C1C8) ----
    check_true(mem.write_u32(kAddrProgGlyphPtrTable + 8u, 0x80310000u), "seed glyph[2] ptr");
    check_true(mem.write_u32(kAddrProgGlyphWidthTable + 8u, 14u), "seed glyph[2] width=14");
    LiftFontGlyphMetrics glyph{};
    check_true(lifter.lift_font_glyph_extract(mem, 2u, glyph), "lift font_glyph_extract");
    check_true(glyph.glyph_ptr_va == 0x80310000u && glyph.logical_width_px == 14u, "glyph ptr & width read");
    check_near(glyph.advance_x_px, 14.0f, 1e-5f, "glyph advance_x == 14.0");

    check_true(lifter.lift_font_tex_and_vtx_setup(mem, 2u, kScratchTexMtxVa), "lift font_tex_and_vtx_setup");
    BeMtx34 tex_mtx{};
    check_true(BeMtx34::read_from(mem, kScratchTexMtxVa, tex_mtx), "read font tex BeMtx34");
    check_near(tex_mtx.m[0][0], 256.0f / 24.0f, 1e-4f, "font tex mtx scale == 256/24");

    // ---- 5. DecompDispatchRegistry Integration (Zero Non-Entry Rule) ----
    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    check_true(reg.register_known_entry_point(kFnPrimary3dPerspective, "sub_80003E6C"), "reg entry 0x80003E6C");
    check_true(reg.register_known_entry_point(kFnLightTexturePersp, "sub_801A8D68"), "reg entry 0x801A8D68");
    check_true(reg.register_known_entry_point(kFnFont2dOrthoSetup, "sub_8000BD8C"), "reg entry 0x8000BD8C");
    check_true(reg.register_known_entry_point(kFnFontGlyphExtract, "sub_8000BF7C"), "reg entry 0x8000BF7C");
    check_true(reg.register_known_entry_point(kFnFontTexAndVtxSetup, "sub_8000C1C8"), "reg entry 0x8000C1C8");
    check_true(lifter.register_hooks(reg), "register all 5 camera/font hooks");

    LiftCameraDispatchCtx dctx{&lifter, &mem};
    int32_t rc = -99;
    check_true(reg.dispatch(kFnPrimary3dPerspective, &dctx, kScratchPerspMtxVa, 48000u, rc) && rc == 0, "dispatch 0x80003E6C");
    check_near(gsys.camera_fovy_deg(), 48.0f, 1e-4f, "dispatched 0x80003E6C updated fovy to 48.0");
    check_true(reg.dispatch(kFnFont2dOrthoSetup, &dctx, kScratchOrthoMtxVa, 0u, rc) && rc == 0, "dispatch 0x8000BD8C");
    check_true(reg.dispatch(kFnFontTexAndVtxSetup, &dctx, 2u, kScratchTexMtxVa, rc) && rc == 0, "dispatch 0x8000C1C8");
    check_true(lifter.stats().persp_3d_calls >= 4ull && lifter.stats().font_ortho_calls >= 4ull, "stats tracked");

    std::cout << "test_lift_game_camera_widescreen: PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    return (g_fail == 0) ? 0 : 1;
}
