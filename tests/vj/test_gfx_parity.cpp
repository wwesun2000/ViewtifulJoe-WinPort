#include "vj_gx_parity_fixes.hpp"
#include "vj_host_common.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <vector>

using namespace vj::gfx_parity;

// Compile-time UBO layout parity lock with tools/gen_vulkan_shaders.py & HLSL cbuffer GXSceneConstants
static_assert(sizeof(vj::GXSceneConstantsCPU) == 192u, "GXSceneConstantsCPU must be 192 bytes");
static_assert(offsetof(vj::GXSceneConstantsCPU, uProjection)      == 0u,   "uProjection offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uModelView)       == 64u,  "uModelView offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uTevColor0)       == 128u, "uTevColor0 offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uKonstColor)      == 144u, "uKonstColor offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uViewportSize)    == 160u, "uViewportSize offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uEnableAlphaTest) == 168u, "uEnableAlphaTest offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uAlphaRef)        == 172u, "uAlphaRef offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uTevMode)         == 176u, "uTevMode offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uTevScale)        == 180u, "uTevScale offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uStage1Mode)      == 184u, "uStage1Mode offset mismatch");
static_assert(offsetof(vj::GXSceneConstantsCPU, uPad0)            == 188u, "uPad0 offset mismatch");
static_assert((sizeof(vj::FxaaConstantsCPU) % 16u) == 0u,                  "FxaaConstantsCPU must be 16-byte aligned");

namespace {

int g_pass = 0;
int g_fail = 0;

bool near_f(float a, float b, float eps = 1e-4f) noexcept {
    return std::fabs(a - b) <= eps;
}

void check(bool cond, const char* label) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", label);
    }
}

} // namespace

int main() {
    // 1. TexMtx 2x4 font PSMTXScale (256/24) ignoring col 2 pollution
    {
        const float font_mtx[8] = {
            256.0f / 24.0f, 0.0f, 99.0f, 0.0f,
            0.0f, 256.0f / 24.0f, 77.0f, 0.0f
        };
        const Vec2 uv = transform_gx_texcoord_2x4(font_mtx, 24.0f / 256.0f, 24.0f / 256.0f);
        check(near_f(uv.x, 1.0f) && near_f(uv.y, 1.0f),
              "1. TexMtx 2x4 font scale ignores col2 pollution");
    }

    // 2. TexMtx 3x4 STQ homogeneous divide
    {
        const float stq_mtx[12] = {
            2.0f, 0.0f, 0.0f, 1.0f,
            0.0f, 2.0f, 0.0f, 1.0f,
            0.0f, 0.0f, 2.0f, 0.0f
        };
        const Vec2 uv_q = transform_gx_texcoord_3x4_stq(stq_mtx, 0.5f, 0.25f, 1.0f);
        check(near_f(uv_q.x, 1.0f) && near_f(uv_q.y, 0.75f),
              "2. TexMtx 3x4 STQ homogeneous divide");
    }

    // 3. Symmetric 512x448 Ortho widening for 4:3, 16:9, and 21:9
    {
        const OrthoRect o43 = compute_symmetric_512x448_ortho(4.0f / 3.0f);
        const OrthoRect o169 = compute_symmetric_512x448_ortho(16.0f / 9.0f);
        const OrthoRect o219 = compute_symmetric_512x448_ortho(21.0f / 9.0f);
        check(near_f(o43.left, 0.0f) && near_f(o43.right, 512.0f) &&
              near_f(o169.left, -85.3333f, 1e-3f) && near_f(o169.right, 597.3333f, 1e-3f) &&
              near_f(o169.left + o169.right, 512.0f) &&
              near_f(o219.left, -192.0f) && near_f(o219.right, 704.0f) &&
              near_f(o219.left + o219.right, 512.0f),
              "3. Symmetric 512x448 2D ortho bounds for 4:3 / 16:9 / 21:9");

        float m[4][4]{};
        build_ortho_matrix(m, o169, 0.0f, -100.0f);
        const float cx = m[0][0] * 256.0f + m[0][3];
        const float cy = m[1][1] * 224.0f + m[1][3];
        check(near_f(cx, 0.0f) && near_f(cy, 0.0f),
              "4. Symmetric 512x448 ortho maps center (256,224) to NDC (0,0)");
    }

    // 5. Shared 640x480 symmetric 2D ortho bounds across 4:3 / 16:9 / 21:9
    {
        float proj[4][4]{};
        const ngc::OrthoBounds b43 = vj::compute_frame_symmetric_2d_ortho(vj::AspectRatioMode::Original_4_3, proj);
        const ngc::OrthoBounds b16 = vj::compute_frame_symmetric_2d_ortho(vj::AspectRatioMode::Widescreen_16_9, proj);
        const ngc::OrthoBounds b21 = vj::compute_frame_symmetric_2d_ortho(vj::AspectRatioMode::Ultrawide_21_9, proj);
        check(near_f(b43.left, 0.0f) && near_f(b43.right, 640.0f) &&
              near_f(b16.left + b16.right, 640.0f) && b16.left < -100.0f &&
              near_f(b21.left + b21.right, 640.0f) && b21.left < b16.left,
              "5. Shared 640x480 symmetric 2D ortho across 4:3 / 16:9 / 21:9");
    }

    // 6. 3D 50-deg normal FOV perspective widening (16:9 & 21:9) preserving vertical FOV & near/far
    {
        float p50[4][4]{};
        build_perspective_fov_y_matrix(p50, 50.0f, 4.0f / 3.0f, 1.0f, 10000.0f);
        const float orig_x = p50[0][0];
        const float orig_y = p50[1][1];
        const float orig_z2 = p50[2][2];
        const float orig_z3 = p50[2][3];
        widen_perspective_horizontal(p50, 16.0f / 9.0f);
        check(near_f(p50[0][0], orig_x * 0.75f) &&
              near_f(p50[1][1], orig_y) &&
              near_f(p50[2][2], orig_z2) &&
              near_f(p50[2][3], orig_z3) &&
              near_f(p50[3][2], -1.0f),
              "6. 3D 50-deg FOV perspective 16:9 widening preserves vertical FOV & depth");

        float p50_uw[4][4]{};
        build_perspective_fov_y_matrix(p50_uw, 50.0f, 4.0f / 3.0f, 1.0f, 10000.0f);
        widen_perspective_horizontal(p50_uw, 21.0f / 9.0f);
        check(near_f(p50_uw[0][0], orig_x * (4.0f / 7.0f)) && near_f(p50_uw[1][1], orig_y),
              "7. 3D 50-deg FOV perspective 21:9 widening scales horizontal by 4/7");
    }

    // 8. 3D 32-deg Zoom VFX perspective widening preserves zoomed vertical FOV
    {
        float p32[4][4]{};
        build_perspective_fov_y_matrix(p32, 32.0f, 4.0f / 3.0f, 1.0f, 5000.0f);
        const float orig_x = p32[0][0];
        const float orig_y = p32[1][1];
        widen_perspective_horizontal(p32, 16.0f / 9.0f);
        check(near_f(p32[0][0], orig_x * 0.75f) && near_f(p32[1][1], orig_y) && orig_y > 3.0f,
              "8. 3D 32-deg Zoom VFX perspective widening preserves zoomed vertical FOV");
    }

    // 9. Vulkan negative-viewport depth range propagation & fallback
    {
        const HostViewport vp = make_vulkan_flipped_viewport(10.0f, 20.0f, 640.0f, 480.0f, 0.1f, 0.9f);
        const HostViewport vp_fb = make_vulkan_flipped_viewport(0.0f, 0.0f, 640.0f, 480.0f, 0.8f, 0.2f);
        check(near_f(vp.y, 500.0f) && near_f(vp.height, -480.0f) &&
              near_f(vp.min_depth, 0.1f) && near_f(vp.max_depth, 0.9f) &&
              near_f(vp_fb.min_depth, 0.0f) && near_f(vp_fb.max_depth, 1.0f),
              "9. Vulkan flipped viewport depth range & invalid-range fallback");
    }

    // 10. PARITY-02 live-verified GVFJ08 CCW front-face lock
    {
        check(vulkan_gvfj08_live_ccw_front_face_locked() && vulkan_front_face_is_cw_for_neg_viewport(true),
              "10. PARITY-02 GVFJ08 live-verified CCW front-face lock");
    }

    // 11. Clip-safe Scissor parity (negative origin & out-of-bounds right/bottom)
    {
        const HostScissor sc1 = compute_parity_scissor(0.0f, 0.0f, 2.0f, 2.0f, -10, 0, 100, 50, 0, 0, 1280, 960);
        const HostScissor sc2 = compute_parity_scissor(0.0f, 0.0f, 1.0f, 1.0f, 1400, 1000, 100, 100, 0, 0, 1280, 960);
        check(sc1.x == 0 && sc1.w == 180u && sc1.h == 100u &&
              sc2.x == 1280 && sc2.w == 0u && sc2.y == 960 && sc2.h == 0u,
              "11. Clip-safe Scissor parity for negative origin and boundary clamp");
    }

    // 12. CMODE0 4-bit colorWriteMask parity (0x0, 0x7, 0x8, 0xF)
    {
        check(compute_cmode0_write_mask(true, true) == 0x0Fu &&
              compute_cmode0_write_mask(true, false) == 0x07u &&
              compute_cmode0_write_mask(false, true) == 0x08u &&
              compute_cmode0_write_mask(false, false) == 0x00u,
              "12. CMODE0 4-bit colorWriteMask parity (0x0/0x7/0x8/0xF)");
    }

    // 13. ZMODE all 8 Flipper compare ops (NEVER..ALWAYS) & D3D11 vs Vulkan enum parity
    {
        bool z_ok = true;
        const std::array<bool, 8> exp_lt = {false, true, false, true, false, true, false, true};  // 0.3 vs 0.6
        const std::array<bool, 8> exp_eq = {false, false, true, true, false, false, true, true};  // 0.5 vs 0.5
        const std::array<bool, 8> exp_gt = {false, false, false, false, true, true, true, true};  // 0.8 vs 0.4
        for (uint8_t i = 0u; i < 8u; ++i) {
            const auto cmp = static_cast<GxCompare>(i);
            if (eval_gx_zmode_compare(0.3f, cmp, 0.6f) != exp_lt[i] ||
                eval_gx_zmode_compare(0.5f, cmp, 0.5f) != exp_eq[i] ||
                eval_gx_zmode_compare(0.8f, cmp, 0.4f) != exp_gt[i] ||
                gx_zfunc_to_d3d11_cmp(cmp) != (static_cast<uint32_t>(i) + 1u) ||
                gx_zfunc_to_vk_cmp(cmp) != static_cast<uint32_t>(i)) {
                z_ok = false;
            }
        }
        check(z_ok, "13. ZMODE all 8 Flipper compare functions & D3D11/Vulkan mapping parity");
    }

    // 14. AlphaCompare BP 0xF3 all 4 logic ops (AND, OR, XOR, XNOR)
    {
        const bool c_and  = eval_gx_alpha_compare(128u, GxCompare::GEqual, 64u, GxAlphaOp::And, GxCompare::Less, 200u) &&
                           !eval_gx_alpha_compare(32u,  GxCompare::GEqual, 64u, GxAlphaOp::And, GxCompare::Always, 0u);
        const bool c_or   = eval_gx_alpha_compare(10u,  GxCompare::Less, 20u, GxAlphaOp::Or, GxCompare::Greater, 200u) &&
                           !eval_gx_alpha_compare(100u, GxCompare::Less, 20u, GxAlphaOp::Or, GxCompare::Greater, 200u);
        const bool c_xor  = eval_gx_alpha_compare(128u, GxCompare::GEqual, 64u, GxAlphaOp::Xor, GxCompare::Greater, 200u) &&
                           !eval_gx_alpha_compare(128u, GxCompare::GEqual, 64u, GxAlphaOp::Xor, GxCompare::Less, 200u);
        const bool c_xnor = eval_gx_alpha_compare(128u, GxCompare::GEqual, 64u, GxAlphaOp::Xnor, GxCompare::Less, 200u) &&
                           !eval_gx_alpha_compare(128u, GxCompare::GEqual, 64u, GxAlphaOp::Xnor, GxCompare::Greater, 200u);
        check(c_and && c_or && c_xor && c_xnor,
              "14. AlphaCompare BP 0xF3 all 4 logic ops (AND/OR/XOR/XNOR)");
    }

    // 15. AlphaCompare BP 0xF3 packed UBO bit layout
    {
        const uint32_t packed = pack_bp_f3_alpha_compare(GxCompare::GEqual, 128u, GxAlphaOp::And, GxCompare::Less, 240u);
        check((packed & 0x80000000u) != 0u &&
              (packed & 0xFFu) == 128u &&
              ((packed >> 8u) & 0xFFu) == 240u &&
              ((packed >> 16u) & 7u) == static_cast<uint32_t>(GxCompare::GEqual) &&
              ((packed >> 19u) & 7u) == static_cast<uint32_t>(GxCompare::Less) &&
              ((packed >> 22u) & 3u) == static_cast<uint32_t>(GxAlphaOp::And),
              "15. AlphaCompare BP 0xF3 packed UBO bit layout");
    }

    // 16. TEV combiner ADD / SUB + clamp + 2x scale
    {
        const Vec4 a{0.2f, 0.2f, 0.2f, 1.0f};
        const Vec4 b{0.8f, 0.8f, 0.8f, 1.0f};
        const Vec4 c{0.5f, 0.5f, 0.5f, 1.0f};
        const Vec4 d{0.1f, 0.1f, 0.1f, 1.0f};
        const Vec4 add_out = eval_tev_stage_rgb(a, b, c, d, false, 0.0f, 1.0f, true);
        const Vec4 sub_out = eval_tev_stage_rgb(a, b, c, d, true, 0.0f, 1.0f, true);
        const Vec4 sc2_out = eval_tev_stage_rgb(a, b, c, d, false, 0.0f, 2.0f, true);
        check(near_f(add_out.r, 0.6f) && near_f(sub_out.r, 0.0f) && near_f(sc2_out.r, 1.0f),
              "16. TEV combiner ADD / SUB / 2x scale clamp");
    }

    // 17. TEV Konst mode 8 (texColor * uKonstColor)
    {
        const Vec4 tex{0.5f, 0.8f, 0.25f, 0.5f};
        const Vec4 vc{1.0f, 1.0f, 1.0f, 1.0f};
        const Vec4 k{0.8f, 0.5f, 0.4f, 0.6f};
        const Vec4 out8 = eval_tev_konst_mode(8u, tex, vc, k, 1.0f);
        check(near_f(out8.r, 0.4f) && near_f(out8.g, 0.4f) && near_f(out8.b, 0.1f) && near_f(out8.a, 0.3f),
              "17. TEV Konst mode 8 (texColor * uKonstColor)");
    }

    // 18. TEV Konst mode 9 (mix(vColor0.rgb, uKonstColor.rgb, texColor.rgb), vColor0.a * uKonstColor.a)
    {
        const Vec4 tex{0.5f, 0.25f, 1.0f, 0.9f};
        const Vec4 vc{0.2f, 0.4f, 0.0f, 0.8f};
        const Vec4 k{0.8f, 0.8f, 0.6f, 0.5f};
        const Vec4 out9 = eval_tev_konst_mode(9u, tex, vc, k, 1.0f);
        check(near_f(out9.r, 0.5f) && near_f(out9.g, 0.5f) && near_f(out9.b, 0.6f) && near_f(out9.a, 0.4f),
              "18. TEV Konst mode 9 (VFX lerp + Konst alpha)");
    }

    // 19. GXSceneConstantsCPU runtime offset verification matching tools/gen_vulkan_shaders.py
    {
        const std::array<size_t, 11> expected_offsets = {0u, 64u, 128u, 144u, 160u, 168u, 172u, 176u, 180u, 184u, 188u};
        const std::array<size_t, 11> actual_offsets = {
            offsetof(vj::GXSceneConstantsCPU, uProjection),
            offsetof(vj::GXSceneConstantsCPU, uModelView),
            offsetof(vj::GXSceneConstantsCPU, uTevColor0),
            offsetof(vj::GXSceneConstantsCPU, uKonstColor),
            offsetof(vj::GXSceneConstantsCPU, uViewportSize),
            offsetof(vj::GXSceneConstantsCPU, uEnableAlphaTest),
            offsetof(vj::GXSceneConstantsCPU, uAlphaRef),
            offsetof(vj::GXSceneConstantsCPU, uTevMode),
            offsetof(vj::GXSceneConstantsCPU, uTevScale),
            offsetof(vj::GXSceneConstantsCPU, uStage1Mode),
            offsetof(vj::GXSceneConstantsCPU, uPad0)
        };
        check(actual_offsets == expected_offsets && sizeof(vj::GXSceneConstantsCPU) == 192u,
              "19. GXSceneConstantsCPU 192B UBO offsets match gen_vulkan_shaders.py & HLSL");
    }

    // 20. Bounds-safe YUY2 -> RGBA8 studio-swing white, black & Hero Red
    {
        const uint8_t yuy2_2x1[4] = {235u, 128u, 16u, 128u};
        std::vector<uint8_t> rgba;
        const bool ok_wb = convert_yuy2_be_to_rgba8_safe(yuy2_2x1, sizeof(yuy2_2x1), 2u, 1u, rgba);
        check(ok_wb && rgba.size() == 8u &&
              rgba[0] >= 253u && rgba[1] >= 253u && rgba[2] >= 253u && rgba[3] == 255u &&
              rgba[4] == 0u && rgba[5] == 0u && rgba[6] == 0u && rgba[7] == 255u,
              "20. YUY2 -> RGBA8 BT.601 studio-swing white and black");

        const uint8_t yuy2_red[4] = {81u, 90u, 81u, 240u};
        const bool ok_r = convert_yuy2_be_to_rgba8_safe(yuy2_red, sizeof(yuy2_red), 2u, 1u, rgba);
        check(ok_r && rgba[0] >= 230u && rgba[1] <= 30u && rgba[2] <= 30u && rgba[3] == 255u,
              "21. YUY2 -> RGBA8 BT.601 Hero Red chroma accuracy");
    }

    // 22. YUY2 -> RGBA8 odd-width guard & truncated input rejection
    {
        const uint8_t yuy2_3x1[8] = {235u, 128u, 16u, 128u, 235u, 128u, 16u, 128u};
        std::vector<uint8_t> rgba;
        const bool ok_odd = convert_yuy2_be_to_rgba8_safe(yuy2_3x1, sizeof(yuy2_3x1), 3u, 1u, rgba);
        const bool bad_short = convert_yuy2_be_to_rgba8_safe(yuy2_3x1, 4u, 3u, 1u, rgba);
        check(ok_odd && rgba.size() == 12u && rgba[8] >= 253u && !bad_short,
              "22. YUY2 -> RGBA8 odd-width bounds guard & truncated buffer rejection");
    }

    // 23. YUY2 -> RGBA8 custom stride row stepping
    {
        const uint8_t yuy2_strided[16] = {
            235u, 128u, 235u, 128u, 0u, 0u, 0u, 0u, // row 0 (white) + 4B padding
            16u,  128u, 16u,  128u, 0u, 0u, 0u, 0u  // row 1 (black) + 4B padding
        };
        std::vector<uint8_t> rgba;
        const bool ok_st = convert_yuy2_be_to_rgba8_safe(yuy2_strided, sizeof(yuy2_strided), 2u, 2u, rgba, 8u);
        check(ok_st && rgba.size() == 16u && rgba[0] >= 253u && rgba[8] == 0u && rgba[12] == 0u,
              "23. YUY2 -> RGBA8 custom stride row stepping");
    }

    // 24. DEC-022 4:3 FMV/Fixed-Card pillarbox mask at 16:9 (1920x1080)
    {
        const vj::MaskedPillarboxViewport mask169 = vj::compute_masked_4_3_viewport(1920u, 1080u);
        check(mask169.has_pillarbox_masks &&
              near_f(mask169.content_vp.x, 240.0f) && near_f(mask169.content_vp.width, 1440.0f) &&
              near_f(mask169.left_mask_bar.width, 240.0f) && near_f(mask169.right_mask_bar.width, 240.0f) &&
              mask169.scissor[0] == 240u && mask169.scissor[2] == 1440u && mask169.scissor[3] == 1080u,
              "24. DEC-022 4:3 FMV pillarbox mask & scissor at 16:9 1080p");
    }

    // 25. DEC-022 4:3 FMV/Fixed-Card pillarbox mask at 21:9 (2520x1080)
    {
        const vj::MaskedPillarboxViewport mask219 = vj::compute_masked_4_3_viewport(2520u, 1080u);
        check(mask219.has_pillarbox_masks &&
              mask219.scissor[0] == 540u && mask219.scissor[2] == 1440u && mask219.scissor[3] == 1080u,
              "25. DEC-022 4:3 FMV pillarbox mask & scissor at 21:9 1080p");
    }

    // 26. DEC-022 Live 3D Gameplay & Realtime Cutscene 3D full widescreen (no 4:3 crop)
    {
        const vj::HostViewportRect vp3d = vj::resolve_surface_viewport(
            vj::PresentationSurfaceKind::Live3DGameplay, vj::AspectRatioMode::Widescreen_16_9, 1920u, 1080u);
        const vj::HostViewportRect vp_cut = vj::resolve_surface_viewport(
            vj::PresentationSurfaceKind::RealtimeCutscene3D, vj::AspectRatioMode::Ultrawide_21_9, 2520u, 1080u);
        check(near_f(vp3d.x, 0.0f) && near_f(vp3d.width, 1920.0f) && near_f(vp3d.height, 1080.0f) &&
              near_f(vp_cut.x, 0.0f) && near_f(vp_cut.width, 2520.0f) && near_f(vp_cut.height, 1080.0f),
              "26. DEC-022 Live 3D Gameplay & Realtime 3D Cutscene expand full widescreen");
    }

    // 27. GXCopyTex EFB texture cache key invalidation on content_hash / TLUT change
    {
        vj::GXBoundTexture t1{};
        t1.data_vaddr   = 0x00400000u;
        t1.width        = 512u;
        t1.height       = 448u;
        t1.format       = vj::GX_TF_RGBA8;
        t1.content_hash = 0x1111222233334444ull;

        vj::GXBoundTexture t2 = t1;
        t2.content_hash = 0x5555666677778888ull;
        vj::GXTlutSlot tlut{};
        check(vj::compute_texture_cache_key(t1, tlut) != vj::compute_texture_cache_key(t2, tlut),
              "27. GXCopyTex EFB texture cache key invalidates on content_hash update");
    }

    // 28. 2D Ortho EFB bounds: full-EFB VFX pass vs centered 4:3 HUD safe zone
    {
        const vj::HostViewportRect full_eb = vj::compute_2d_ortho_efb_bounds(1920u, 1080u, true);
        const vj::HostViewportRect hud_eb  = vj::compute_2d_ortho_efb_bounds(1920u, 1080u, false);
        check(near_f(full_eb.x, 0.0f) && near_f(full_eb.width, 1920.0f) &&
              near_f(hud_eb.x, 240.0f) && near_f(hud_eb.width, 1440.0f),
              "28. 2D Ortho EFB bounds separate full-width VFX from 4:3 HUD safe zone");
    }

    // 29. Shared overlay text safe-zone edge clamping
    {
        const vj::ClampedTextPlacement cl_br = vj::clamp_overlay_text_rect(610.0f, 465.0f, 120.0f, 40.0f, 0.0f, 0.0f, 640.0f, 480.0f);
        const vj::ClampedTextPlacement cl_tl = vj::clamp_overlay_text_rect(-50.0f, -20.0f, 120.0f, 40.0f, 0.0f, 0.0f, 640.0f, 480.0f);
        check(cl_br.x <= 640.0f - 120.0f - 27.9f && cl_br.y <= 480.0f - 40.0f - 3.9f &&
              cl_tl.x >= 0.0f && cl_tl.y >= 0.0f,
              "29. Shared overlay text safe-zone clamping protects all 4 edges");
    }

    // 30. VFX Slow/Mach 512x448 post-process full-width expansion vs HUD protection
    {
        std::vector<vj::GXVertex> verts = {
            {{0.0f,   0.0f,   0.0f}, {0,0,1}, {0.1f, 0.1f, 0.1f, 0.8f}, {0.0f, 0.0f}},
            {{512.0f, 0.0f,   0.0f}, {0,0,1}, {0.1f, 0.1f, 0.1f, 0.8f}, {1.0f, 0.0f}},
            {{512.0f, 448.0f, 0.0f}, {0,0,1}, {0.1f, 0.1f, 0.1f, 0.8f}, {1.0f, 1.0f}},
            {{0.0f,   448.0f, 0.0f}, {0,0,1}, {0.1f, 0.1f, 0.1f, 0.8f}, {0.0f, 1.0f}},
            // Small HUD icon quad (40x40)
            {{20.0f,  20.0f,  0.0f}, {0,0,1}, {1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 0.0f}},
            {{60.0f,  20.0f,  0.0f}, {0,0,1}, {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.0f}},
            {{60.0f,  60.0f,  0.0f}, {0,0,1}, {1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 1.0f}},
            {{20.0f,  60.0f,  0.0f}, {0,0,1}, {1.0f, 1.0f, 1.0f, 1.0f}, {0.0f, 1.0f}},
        };
        std::vector<uint32_t> indices = {0u, 1u, 2u, 0u, 2u, 3u, 4u, 5u, 6u, 4u, 6u, 7u};

        vj::GXDrawBatch mach_pp{};
        mach_pp.proj_type       = 1u;
        vj::fill_ortho_rect(mach_pp.proj_mtx, 0.0f, 0.0f, 512.0f, 448.0f);
        mach_pp.index_offset    = 0u;
        mach_pp.index_count     = 6u;
        mach_pp.blend_type      = 1u;
        mach_pp.has_texture     = true;
        mach_pp.texture.width   = 512u;
        mach_pp.texture.height  = 448u;
        mach_pp.texture.format  = vj::GX_TF_RGBA8;

        vj::GXDrawBatch hud_icon{};
        hud_icon.proj_type      = 1u;
        vj::fill_ortho_rect(hud_icon.proj_mtx, 0.0f, 0.0f, 512.0f, 448.0f);
        hud_icon.index_offset   = 6u;
        hud_icon.index_count    = 6u;
        hud_icon.blend_type     = 1u;
        hud_icon.has_texture    = true;
        hud_icon.texture.width  = 40u;
        hud_icon.texture.height = 40u;
        hud_icon.texture.format = vj::GX_TF_C8;

        const bool expand_mach = vj::should_ortho_batch_fill_efb(
            mach_pp, verts.data(), verts.size(), indices.data(), indices.size(), 0.0f, 0.0f, 512.0f, 448.0f);
        const bool expand_hud = vj::should_ortho_batch_fill_efb(
            hud_icon, verts.data(), verts.size(), indices.data(), indices.size(), 0.0f, 0.0f, 512.0f, 448.0f);
        check(expand_mach && !expand_hud,
              "30. 512x448 VFX post-process expands full EFB while 2D HUD icon stays in 4:3 safe zone");
    }

    {
        vj::GXFrameData frame{};
        auto quad = [&](float x, float y, float width, float height, float uv_span) -> vj::GXDrawBatch& {
            const uint32_t base = static_cast<uint32_t>(frame.vertices.size());
            const uint32_t offset = static_cast<uint32_t>(frame.indices.size());
            frame.vertices.insert(frame.vertices.end(), {
                {{x, y, 0.0f}, {0,0,1}, {1,1,1,0.25f}, {0.0f, 0.0f}},
                {{x + width, y, 0.0f}, {0,0,1}, {1,1,1,0.25f}, {uv_span, 0.0f}},
                {{x + width, y + height, 0.0f}, {0,0,1}, {1,1,1,0.25f}, {uv_span, uv_span}},
                {{x, y + height, 0.0f}, {0,0,1}, {1,1,1,0.25f}, {0.0f, uv_span}},
            });
            frame.indices.insert(frame.indices.end(), {base, base+1u, base+2u, base, base+2u, base+3u});
            auto& batch = frame.draw_batches.emplace_back();
            batch.proj_type = 1u;
            batch.index_offset = offset;
            batch.index_count = 6u;
            vj::fill_ortho_rect(batch.proj_mtx, 0.0f, 0.0f, 512.0f, 448.0f);
            return batch;
        };

        auto& grain = quad(-32.0f, -16.0f, 640.0f, 560.0f, 7.0f);
        grain.has_texture = grain.color_update = true;
        grain.blend_type = 1u;
        grain.texture.format = vj::GX_TF_CMPR;
        grain.texture.wrap_s = grain.texture.wrap_t = 1u;
        check(vj::should_ortho_batch_fill_efb(grain, frame.vertices.data(), frame.vertices.size(), frame.indices.data(),
                    frame.indices.size(), 0.0f, 0.0f, 512.0f, 448.0f),
              "31. Repeating translucent compressed film grain fills the EFB");
        grain.texture.wrap_t = 0u;
        check(!vj::should_ortho_batch_fill_efb(grain, frame.vertices.data(), frame.vertices.size(), frame.indices.data(),
                    frame.indices.size(), 0.0f, 0.0f, 512.0f, 448.0f),
              "32. Compressed art without film repeat stays in the HUD viewport");

        for (const float y : {0.0f, 408.0f}) {
            for (const float x : {-160.0f, 96.0f, 352.0f}) {
                auto& tile = quad(x, y, 256.0f, 40.0f, 1.0f);
                tile.has_texture = tile.color_update = true;
                tile.texture.format = vj::GX_TF_C4;
                tile.texture.width = 256u;
                tile.texture.height = 40u;
                tile.alpha_compare.comp0 = vj::GX_CMP_GREATER;
            }
        }
        const auto strip_range = [&] {
            return vj::find_paired_film_strip_batches(frame, frame.vertices.size(), frame.indices.size(),
                                                     0.0f, 0.0f, 512.0f, 448.0f);
        };
        check(strip_range() == std::pair<size_t, size_t>{1u, 7u},
              "33. Paired cutout film strips fill the EFB as one tiled border");
        frame.draw_batches.resize(4u);
        check(strip_range().second == 0u, "34. A lone HUD row keeps the safe-area viewport");
    }

    std::cout << "TEST_GFX_PARITY_PASS assertions=" << g_pass << "/" << (g_pass + g_fail) << "\n";
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
