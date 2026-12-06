#include "vj_dolphin_gx_state.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace vj::runtime;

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

uint32_t float_as_u32(float f) noexcept {
    uint32_t v = 0u;
    std::memcpy(&v, &f, sizeof(uint32_t));
    return v;
}

void write_perspective_proj(VjGxShadowState& gx, float p0, float p2, float p4, float p5) {
    gx.write_xf_reg(0x1020u, float_as_u32(p0));
    gx.write_xf_reg(0x1021u, float_as_u32(0.0f));
    gx.write_xf_reg(0x1022u, float_as_u32(p2));
    gx.write_xf_reg(0x1023u, float_as_u32(0.0f));
    gx.write_xf_reg(0x1024u, float_as_u32(p4));
    gx.write_xf_reg(0x1025u, float_as_u32(p5));
    gx.write_xf_reg(0x1026u, 0u); // perspective
}

} // namespace

int main() {
    VjGxShadowState gx;

    // 1. Default reset & CP/XF register shadow
    check(gx.num_tev_stages() == 1u && gx.proj_type() == 1u, "default_reset_state");
    gx.write_cp_reg(0x50u, 0x00001234u);
    gx.write_cp_reg(0x70u, 0x00ABCDEFu);
    gx.write_cp_reg(0xA2u, 0x00100000u);
    gx.write_cp_reg(0xB2u, 24u);
    check(gx.vcd_lo() == 0x00001234u && gx.vat_a(0u) == 0x00ABCDEFu, "cp_vcd_vat_shadow");
    check(gx.array_base(2u) == 0x00100000u && gx.array_stride(2u) == 24u, "cp_array_base_stride");

    // 2. Viewport, Scissor, SU_SSIZE & Projection 4x4 shadow
    gx.write_xf_reg(0x101Au, float_as_u32(256.0f));
    gx.write_xf_reg(0x101Bu, float_as_u32(-224.0f));
    gx.write_xf_reg(0x101Du, float_as_u32(342.0f + 256.0f));
    gx.write_xf_reg(0x101Eu, float_as_u32(342.0f + 224.0f));
    check(std::fabs(gx.viewport().width() - 512.0f) < 1e-3f &&
          std::fabs(gx.viewport().height() - 448.0f) < 1e-3f, "xf_viewport_512x448");

    gx.write_bp_reg(0x20u, (342u << 12u) | 342u);             // x0=0, y0=0
    gx.write_bp_reg(0x21u, ((342u + 511u) << 12u) | (342u + 447u)); // x1=511, y1=447
    check(gx.scissor().width() == 512 && gx.scissor().height() == 448, "bp_scissor_512x448");

    gx.write_bp_reg(0x30u, (1u << 16u) | 255u); // coord 0 S scale = 256, range_bias = 1
    gx.write_bp_reg(0x31u, 127u);               // coord 0 T scale = 128
    check(gx.su_tex_size(0u).s_scale == 256u && gx.su_tex_size(0u).t_scale == 128u &&
          gx.su_tex_size(0u).range_bias, "bp_su_ssize_decode");

    write_perspective_proj(gx, 1.5f, 2.0f, -1.01f, -0.2f);
    check(gx.proj_type() == 0u &&
          std::fabs(gx.projection_mtx44()[0][0] - 1.5f) < 1e-5f &&
          std::fabs(gx.projection_mtx44()[1][1] - 2.0f) < 1e-5f &&
          std::fabs(gx.projection_mtx44()[3][2] - (-1.0f)) < 1e-5f, "xf_perspective_mtx44");

    // 3. All 16 TEV stages + IND_MTX + Konst/TEV color registers + validation
    gx.write_bp_reg(0x00u, (15u << 10u) | (2u << 14u) | (1u << 16u)); // 16 TEV stages, CULL_BACK, 1 IND stage
    check(gx.num_tev_stages() == 16u && gx.cull_mode() == 2u && gx.num_ind_stages() == 1u, "bp_genmode_16_tev");

    // Stage 15 color env: dest=0 (PREV), a=15, b=8 (TEXC), c=10 (RASC), d=15
    gx.write_bp_reg(0xDEu, (0u << 22u) | (1u << 19u) | (15u << 12u) | (8u << 8u) | (10u << 4u) | 15u);
    gx.write_bp_reg(0xDFu, (0u << 22u) | (1u << 19u) | (7u << 13u) | (4u << 10u) | (5u << 7u) | 7u);
    // Enable texmap 1 on stage 15 (BP 0x2F upper 12 bits)
    gx.write_bp_reg(0x2Fu, (1u << 18u) | (1u << 12u));
    // KSEL for stage 15 (BP 0xFD upper bits)
    gx.write_bp_reg(0xFDu, (14u << 14u) | (30u << 19u));
    check(gx.tev_stage(15u).color_b == 8u && gx.tev_stage(15u).tex_enable &&
          gx.tev_stage(15u).tex_map == 1u && gx.tev_stage(15u).kcsel == 14u, "bp_tev_stage15_pack");

    // IND_MTX 0
    gx.write_bp_reg(0x06u, (1u << 22u) | (0x7FCu << 11u) | 16u); // ma=16, mb=-4, s0=1
    gx.write_bp_reg(0x07u, (0u << 22u) | (32u << 11u) | 0u);
    gx.write_bp_reg(0x08u, (1u << 22u) | (0u << 11u) | 8u);      // s2=1 -> scale=(16+1)-17=0
    check(gx.ind_mtx(0u).ma == 16 && gx.ind_mtx(0u).mb == -4 && gx.ind_mtx(0u).scale == 0, "bp_ind_mtx0_decode");

    // Konst color 0 (bit 23 = 1): R=255, A=128
    gx.write_bp_reg(0xE0u, (1u << 23u) | (128u << 12u) | 255u);
    check(gx.konst_reg(0u)[0] == 255 && gx.konst_reg(0u)[3] == 128, "bp_konst0_decode");

    const auto val_ok = gx.validate_tev_pipeline();
    check(val_ok.valid && val_ok.active_stage_count == 16u && val_ok.warnings.empty(), "tev_validation_clean");
    const uint64_t h1 = val_ok.pipeline_hash;

    // 4. Cel-Shading & VFX Pass Classification
    // 4a. Toon Ramp Shading (1D LUT 64x1 bound to texmap 1)
    gx.set_texture_hint(1u, 64u, 1u, 4u);
    const auto c_toon = gx.detect_cel_pass();
    check(c_toon.kind == CelPassKind::ToonRampShading && c_toon.uses_toon_ramp, "cel_classify_toon_ramp");

    // 4b. Backface Ink Outline (3D + GX_CULL_FRONT + 1 stage non-textured)
    gx.write_bp_reg(0x00u, (0u << 10u) | (1u << 14u)); // 1 TEV stage, CULL_FRONT
    gx.write_bp_reg(0x28u, 0u);                        // stage 0 tex_enable = false
    const auto c_outline = gx.detect_cel_pass();
    check(c_outline.kind == CelPassKind::BackfaceInkOutline && c_outline.is_backface_outline, "cel_classify_backface_outline");
    check(gx.compute_pipeline_hash() != h1, "pipeline_hash_changes_on_state_change");

    // 4c. 512x448 VFX Overlay (Ortho + 512x448 + CMODE0 blend)
    gx.write_xf_reg(0x1026u, 1u); // ortho
    gx.write_bp_reg(0x41u, (1u << 0u) | (1u << 3u) | (1u << 4u) | (4u << 8u) | (5u << 5u)); // blend enabled
    const auto c_vfx = gx.detect_cel_pass();
    check(c_vfx.kind == CelPassKind::Vfx512x448Overlay && c_vfx.is_vfx_512x448 && c_vfx.is_2d_ortho, "cel_classify_vfx_512x448");

    // 4d. DepthClearMask (ZMODE GX_ALWAYS + z_update=1 + CMODE0 color_update=0)
    gx.write_bp_reg(0x40u, (1u << 0u) | (7u << 1u) | (1u << 4u)); // test=1, func=ALWAYS(7), update=1
    gx.write_bp_reg(0x41u, 0u);                                   // color_update=0
    const auto c_depth = gx.detect_cel_pass();
    check(c_depth.kind == CelPassKind::DepthClearMask && !c_depth.writes_color && c_depth.writes_depth, "cel_classify_depth_clear");

    // 4e. Reset restores clean default state
    gx.reset();
    check(gx.num_tev_stages() == 1u && gx.cmode0().color_update && !gx.zmode().test_enable, "reset_restores_defaults");

    std::printf("[test_dolphin_gx_state] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
