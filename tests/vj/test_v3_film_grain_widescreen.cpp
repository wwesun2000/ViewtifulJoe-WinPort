#include "gfx/vj_v3_film_grain_widescreen.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_vj_v3_failures = 0;

void vj_v3_expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_vj_v3_failures;
    }
}

void vj_v3_set_ortho_proj(float (&m)[4][4], float w, float h) {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            m[r][c] = 0.0f;
        }
    }
    m[0][0] = 2.0f / w;
    m[0][3] = -1.0f;
    m[1][1] = -2.0f / h;
    m[1][3] = 1.0f;
    m[2][2] = -1.0f;
    m[3][3] = 1.0f;
}

void vj_v3_set_identity_proj(float (&m)[4][4]) {
    for (int r = 0; r < 4; ++r) {
        for (int c = 0; c < 4; ++c) {
            m[r][c] = (r == c) ? 1.0f : 0.0f;
        }
    }
}

vj::GXDrawBatch vj_v3_append_quad(
    vj::GXFrameData& frame,
    float x0,
    float y0,
    float x1,
    float y1,
    float u1,
    float v1,
    float alpha,
    float ortho_w,
    float ortho_h,
    bool use_identity_proj = false
) {
    const uint32_t base_v = static_cast<uint32_t>(frame.vertices.size());
    const uint32_t base_i = static_cast<uint32_t>(frame.indices.size());

    vj::GXVertex v0{};
    v0.pos[0] = x0; v0.pos[1] = y0; v0.uv0[0] = 0.0f; v0.uv0[1] = 0.0f; v0.color0[3] = alpha;
    vj::GXVertex v1_vtx{};
    v1_vtx.pos[0] = x1; v1_vtx.pos[1] = y0; v1_vtx.uv0[0] = u1; v1_vtx.uv0[1] = 0.0f; v1_vtx.color0[3] = alpha;
    vj::GXVertex v2{};
    v2.pos[0] = x1; v2.pos[1] = y1; v2.uv0[0] = u1; v2.uv0[1] = v1; v2.color0[3] = alpha;
    vj::GXVertex v3{};
    v3.pos[0] = x0; v3.pos[1] = y1; v3.uv0[0] = 0.0f; v3.uv0[1] = v1; v3.color0[3] = alpha;

    frame.vertices.push_back(v0);
    frame.vertices.push_back(v1_vtx);
    frame.vertices.push_back(v2);
    frame.vertices.push_back(v3);

    frame.indices.push_back(base_v + 0u);
    frame.indices.push_back(base_v + 1u);
    frame.indices.push_back(base_v + 2u);
    frame.indices.push_back(base_v + 0u);
    frame.indices.push_back(base_v + 2u);
    frame.indices.push_back(base_v + 3u);

    vj::GXDrawBatch batch{};
    batch.proj_type = 1u;
    batch.index_offset = base_i;
    batch.index_count = 6u;
    batch.z_enable = false;
    batch.z_write = false;
    batch.scissor[0] = 0u;
    batch.scissor[1] = 0u;
    batch.scissor[2] = static_cast<uint32_t>(ortho_w);
    batch.scissor[3] = static_cast<uint32_t>(ortho_h);
    if (use_identity_proj) {
        vj_v3_set_identity_proj(batch.proj_mtx);
    } else {
        vj_v3_set_ortho_proj(batch.proj_mtx, ortho_w, ortho_h);
    }
    return batch;
}

vj::GXDrawBatch vj_v3_append_tiled_grid(
    vj::GXFrameData& frame,
    uint32_t cols,
    uint32_t rows,
    float ortho_w,
    float ortho_h,
    float alpha
) {
    const uint32_t base_i = static_cast<uint32_t>(frame.indices.size());
    const float cell_w = ortho_w / static_cast<float>(cols);
    const float cell_h = ortho_h / static_cast<float>(rows);

    for (uint32_t r = 0u; r < rows; ++r) {
        for (uint32_t c = 0u; c < cols; ++c) {
            const float x0 = static_cast<float>(c) * cell_w;
            const float y0 = static_cast<float>(r) * cell_h;
            const float x1 = x0 + cell_w;
            const float y1 = y0 + cell_h;
            const uint32_t bv = static_cast<uint32_t>(frame.vertices.size());

            vj::GXVertex v0{};
            v0.pos[0] = x0; v0.pos[1] = y0; v0.uv0[0] = 0.0f; v0.uv0[1] = 0.0f; v0.color0[3] = alpha;
            vj::GXVertex v1_vtx{};
            v1_vtx.pos[0] = x1; v1_vtx.pos[1] = y0; v1_vtx.uv0[0] = 1.0f; v1_vtx.uv0[1] = 0.0f; v1_vtx.color0[3] = alpha;
            vj::GXVertex v2{};
            v2.pos[0] = x1; v2.pos[1] = y1; v2.uv0[0] = 1.0f; v2.uv0[1] = 1.0f; v2.color0[3] = alpha;
            vj::GXVertex v3{};
            v3.pos[0] = x0; v3.pos[1] = y1; v3.uv0[0] = 0.0f; v3.uv0[1] = 1.0f; v3.color0[3] = alpha;

            frame.vertices.push_back(v0);
            frame.vertices.push_back(v1_vtx);
            frame.vertices.push_back(v2);
            frame.vertices.push_back(v3);

            frame.indices.push_back(bv + 0u);
            frame.indices.push_back(bv + 1u);
            frame.indices.push_back(bv + 2u);
            frame.indices.push_back(bv + 0u);
            frame.indices.push_back(bv + 2u);
            frame.indices.push_back(bv + 3u);
        }
    }

    vj::GXDrawBatch batch{};
    batch.proj_type = 1u;
    batch.index_offset = base_i;
    batch.index_count = cols * rows * 6u;
    batch.z_enable = false;
    batch.z_write = false;
    batch.scissor[2] = static_cast<uint32_t>(ortho_w);
    batch.scissor[3] = static_cast<uint32_t>(ortho_h);
    vj_v3_set_ortho_proj(batch.proj_mtx, ortho_w, ortho_h);
    return batch;
}

void test_stage1_tiled_film_grain_grids() {
    vj::GXFrameData frame{};
    // 16x16 tiled grain grid = 1536 indices (previously rejected by index_count > 96u)
    vj::GXDrawBatch grid16 = vj_v3_append_tiled_grid(frame, 16u, 16u, 512.0f, 448.0f, 0.35f);
    grid16.has_texture = true;
    grid16.blend_type = 1u;
    grid16.texture.format = vj::GX_TF_I8;
    grid16.texture.width = 64u;
    grid16.texture.height = 32u;
    grid16.texture.wrap_s = 1u;
    grid16.texture.wrap_t = 1u;

    const auto verdict16 = vj::VjV3FilmGrainClassifier::classify_batch(
        grid16, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(verdict16.kind == vj::VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
        "16x16 tiled I8 film grain grid (1536 indices) must classify as FullscreenFilmGrainOrVignette");
    vj_v3_expect(verdict16.fill_full_efb, "16x16 tiled grain must fill full EFB in widescreen");
    vj_v3_expect(verdict16.to_legacy_vfx_kind_u8() == 2u, "Legacy kind mapping must be FullscreenFadeOrTint (2)");

    // 8x8 tiled grain grid = 384 indices in 640x480 VI space
    vj::GXDrawBatch grid8 = vj_v3_append_tiled_grid(frame, 8u, 8u, 640.0f, 480.0f, 0.25f);
    grid8.has_texture = true;
    grid8.blend_type = 1u;
    grid8.texture.format = vj::GX_TF_IA4;
    grid8.texture.width = 32u;
    grid8.texture.height = 32u;
    grid8.texture.wrap_s = 1u;
    grid8.texture.wrap_t = 1u;

    const auto verdict8 = vj::VjV3FilmGrainClassifier::classify_batch(
        grid8, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 640.0f, 480.0f
    );
    vj_v3_expect(verdict8.kind == vj::VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
        "8x8 tiled IA4 grain grid in 640x480 VI space must classify as FullscreenFilmGrainOrVignette");

    // Oversized grid > 1536 indices must safely fall back to HudSafeZone2D
    vj::GXDrawBatch grid_over = grid16;
    grid_over.index_count = 1542u;
    const auto verdict_over = vj::VjV3FilmGrainClassifier::classify_batch(
        grid_over, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(verdict_over.kind == vj::VjV3OrthoPassKind::HudSafeZone2D &&
                 verdict_over.reason == vj::VjV3VerdictReason::InvalidGeometryOrBounds,
        "Index count above 1536 must fail bounds check safely");
}

void test_small_repeating_noise_and_inset_margin() {
    vj::GXFrameData frame{};
    // 64x32 repeating noise quad with slight inset margin (span = 1.84 >= 1.75 NDC)
    vj::GXDrawBatch noise_quad = vj_v3_append_quad(
        frame, 20.0f, 18.0f, 492.0f, 430.0f, 8.0f, 7.0f, 0.40f, 512.0f, 448.0f
    );
    noise_quad.has_texture = true;
    noise_quad.blend_type = 1u;
    noise_quad.texture.format = vj::GX_TF_RGB5A3;
    noise_quad.texture.width = 64u;
    noise_quad.texture.height = 32u;
    noise_quad.texture.wrap_s = 1u;
    noise_quad.texture.wrap_t = 1u;

    const auto verdict = vj::VjV3FilmGrainClassifier::classify_batch(
        noise_quad, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(verdict.kind == vj::VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
        "Small 64x32 repeating RGB5A3 noise quad with span >= 1.75 must classify as film grain");
    vj_v3_expect(verdict.prevents_43_pillar_seam, "Repeating noise quad must flag pillar seam mitigation");

    // Slight overscan fullscreen I4 vignette (-16..528 x -12..460)
    vj::GXDrawBatch overscan_vig = vj_v3_append_quad(
        frame, -16.0f, -12.0f, 528.0f, 460.0f, 1.0f, 1.0f, 0.50f, 512.0f, 448.0f
    );
    overscan_vig.has_texture = true;
    overscan_vig.blend_type = 1u;
    overscan_vig.texture.format = vj::GX_TF_I4;
    overscan_vig.texture.width = 128u;
    overscan_vig.texture.height = 64u;
    overscan_vig.texture.wrap_s = 0u;
    overscan_vig.texture.wrap_t = 0u;

    const auto over_v = vj::VjV3FilmGrainClassifier::classify_batch(
        overscan_vig, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(over_v.kind == vj::VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
        "Overscanned I4 fullscreen vignette must classify as FullscreenFilmGrainOrVignette");

    // Paletted C8 repeating grain with IA8 TLUT in 640x480 identity-proj space
    vj::GXDrawBatch pal_grain = vj_v3_append_quad(
        frame, 0.0f, 0.0f, 640.0f, 480.0f, 4.0f, 4.0f, 0.30f, 640.0f, 480.0f, true
    );
    pal_grain.has_texture = true;
    pal_grain.blend_type = 1u;
    pal_grain.texture.format = vj::GX_TF_C8;
    pal_grain.texture.width = 128u;
    pal_grain.texture.height = 64u;
    pal_grain.texture.wrap_s = 1u;
    pal_grain.texture.wrap_t = 1u;
    pal_grain.tlut.format = 0u; // IA8 TLUT

    const auto pal_verdict = vj::VjV3FilmGrainClassifier::classify_batch(
        pal_grain, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(pal_verdict.kind == vj::VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
        "Repeating paletted C8 grain in 640x480 identity-proj space must classify as film grain");
}

void test_slow_mach_zoom_cel_vfx_classes() {
    vj::GXFrameData frame{};

    // Slow top film-sprocket strip
    vj::GXDrawBatch slow_strip = vj_v3_append_quad(
        frame, 0.0f, 0.0f, 512.0f, 56.0f, 8.0f, 1.0f, 0.85f, 512.0f, 448.0f
    );
    slow_strip.has_texture = true;
    slow_strip.blend_type = 1u;
    slow_strip.texture.format = vj::GX_TF_IA8;
    slow_strip.texture.width = 64u;
    slow_strip.texture.height = 48u;
    slow_strip.texture.wrap_s = 1u;
    slow_strip.texture.wrap_t = 0u;

    const auto slow_v = vj::VjV3FilmGrainClassifier::classify_batch(
        slow_strip, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(slow_v.kind == vj::VjV3OrthoPassKind::SlowFilmMaskStrip,
        "Slow top film-sprocket strip must classify as SlowFilmMaskStrip");

    // Mach Speed EFB copy afterimage
    vj::GXDrawBatch mach_efb = vj_v3_append_quad(
        frame, 0.0f, 0.0f, 512.0f, 448.0f, 1.0f, 1.0f, 0.55f, 512.0f, 448.0f
    );
    mach_efb.has_texture = true;
    mach_efb.blend_type = 1u;
    mach_efb.texture.format = vj::GX_TF_RGB565;
    mach_efb.texture.width = 512u;
    mach_efb.texture.height = 448u;
    mach_efb.texture.wrap_s = 0u;
    mach_efb.texture.wrap_t = 0u;

    const auto mach_v = vj::VjV3FilmGrainClassifier::classify_batch(
        mach_efb, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(mach_v.kind == vj::VjV3OrthoPassKind::MachAfterimageOrSpeedline,
        "Mach Speed 512x448 EFB copy must classify as MachAfterimageOrSpeedline");

    // Zoom radial spotlight mask (256x256 I8 clamped)
    vj::GXDrawBatch zoom_mask = vj_v3_append_quad(
        frame, 0.0f, 0.0f, 512.0f, 448.0f, 1.0f, 1.0f, 0.75f, 512.0f, 448.0f
    );
    zoom_mask.has_texture = true;
    zoom_mask.blend_type = 1u;
    zoom_mask.texture.format = vj::GX_TF_I8;
    zoom_mask.texture.width = 256u;
    zoom_mask.texture.height = 256u;
    zoom_mask.texture.wrap_s = 0u;
    zoom_mask.texture.wrap_t = 0u;

    const auto zoom_v = vj::VjV3FilmGrainClassifier::classify_batch(
        zoom_mask, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(zoom_v.kind == vj::VjV3OrthoPassKind::ZoomSpotlightMask,
        "Zoom 256x256 I8 spotlight mask must classify as ZoomSpotlightMask");

    // Cel outline subtractive EFB pass
    vj::GXDrawBatch cel_batch = mach_efb;
    cel_batch.blend_subtract = true;
    const auto cel_v = vj::VjV3FilmGrainClassifier::classify_batch(
        cel_batch, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(cel_v.kind == vj::VjV3OrthoPassKind::CelOutlinePostPass,
        "Subtractive 512x448 EFB pass must classify as CelOutlinePostPass");
}

void test_negative_guards_rule3_hud_and_tutorials() {
    vj::GXFrameData frame{};

    // 1. LIFE / VFX / 04 HUD badge in top-left corner
    vj::GXDrawBatch hud_badge = vj_v3_append_quad(
        frame, 16.0f, 16.0f, 144.0f, 64.0f, 1.0f, 1.0f, 1.0f, 512.0f, 448.0f
    );
    hud_badge.has_texture = true;
    hud_badge.blend_type = 1u;
    hud_badge.texture.format = vj::GX_TF_RGBA8;
    hud_badge.texture.width = 128u;
    hud_badge.texture.height = 64u;
    hud_badge.texture.wrap_s = 0u;
    hud_badge.texture.wrap_t = 0u;

    const auto hud_v = vj::VjV3FilmGrainClassifier::classify_batch(
        hud_badge, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(hud_v.kind == vj::VjV3OrthoPassKind::HudSafeZone2D && !hud_v.fill_full_efb,
        "LIFE/VFX/04 HUD badge MUST stay HudSafeZone2D");

    // 2. Small combo popup ("30 VIEWTIFULS!")
    vj::GXDrawBatch combo_popup = vj_v3_append_quad(
        frame, 180.0f, 140.0f, 340.0f, 220.0f, 1.0f, 1.0f, 0.85f, 512.0f, 448.0f
    );
    combo_popup.has_texture = true;
    combo_popup.blend_type = 1u;
    combo_popup.texture.format = vj::GX_TF_IA8;
    combo_popup.texture.width = 128u;
    combo_popup.texture.height = 64u;

    const auto combo_v = vj::VjV3FilmGrainClassifier::classify_batch(
        combo_popup, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(combo_v.kind == vj::VjV3OrthoPassKind::HudSafeZone2D,
        "Small combo popup MUST stay HudSafeZone2D");

    // 3. VJ01/06 4:3 tutorial card green/blue frame (fullscreen alpha-cutout clamped RGBA8)
    vj::GXDrawBatch tut_frame = vj_v3_append_quad(
        frame, 0.0f, 0.0f, 512.0f, 448.0f, 1.0f, 1.0f, 1.0f, 512.0f, 448.0f
    );
    tut_frame.has_texture = true;
    tut_frame.blend_type = 1u;
    tut_frame.blend_src = 4u;
    tut_frame.blend_dst = 5u;
    tut_frame.texture.format = vj::GX_TF_RGBA8;
    tut_frame.texture.width = 512u;
    tut_frame.texture.height = 448u;
    tut_frame.texture.wrap_s = 0u;
    tut_frame.texture.wrap_t = 0u;
    tut_frame.alpha_compare.comp0 = vj::GX_CMP_GREATER;
    tut_frame.alpha_compare.ref0 = 16u;
    tut_frame.alpha_compare.op = vj::GX_AOP_AND;
    tut_frame.alpha_compare.comp1 = vj::GX_CMP_ALWAYS;

    const auto tut_v = vj::VjV3FilmGrainClassifier::classify_batch(
        tut_frame, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(tut_v.kind == vj::VjV3OrthoPassKind::HudSafeZone2D,
        "VJ01/06 4:3 tutorial card cutout frame MUST stay HudSafeZone2D");

    // 4. Non-blended 2D title art card (fullscreen opaque RGBA8)
    vj::GXDrawBatch title_card = vj_v3_append_quad(
        frame, 0.0f, 0.0f, 512.0f, 448.0f, 1.0f, 1.0f, 1.0f, 512.0f, 448.0f
    );
    title_card.has_texture = true;
    title_card.blend_type = 0u;
    title_card.blend_subtract = false;
    title_card.texture.format = vj::GX_TF_RGBA8;
    title_card.texture.width = 512u;
    title_card.texture.height = 448u;

    const auto title_v = vj::VjV3FilmGrainClassifier::classify_batch(
        title_card, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(title_v.kind == vj::VjV3OrthoPassKind::HudSafeZone2D,
        "Non-blended 2D title art card MUST stay HudSafeZone2D");

    // 5. Clamped paletted C8 2D art card with opaque alpha
    vj::GXDrawBatch pal_art = vj_v3_append_quad(
        frame, 0.0f, 0.0f, 512.0f, 448.0f, 1.0f, 1.0f, 1.0f, 512.0f, 448.0f
    );
    pal_art.has_texture = true;
    pal_art.blend_type = 1u;
    pal_art.texture.format = vj::GX_TF_C8;
    pal_art.texture.width = 512u;
    pal_art.texture.height = 448u;
    pal_art.texture.wrap_s = 0u;
    pal_art.texture.wrap_t = 0u;
    pal_art.tlut.format = 2u; // RGB5A3 TLUT

    const auto pal_art_v = vj::VjV3FilmGrainClassifier::classify_batch(
        pal_art, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(pal_art_v.kind == vj::VjV3OrthoPassKind::HudSafeZone2D,
        "Clamped paletted C8 2D art card MUST stay HudSafeZone2D");

    // 6. Compressed CMPR 2D art card must never be treated as film grain
    vj::GXDrawBatch cmpr_art = pal_art;
    cmpr_art.texture.format = vj::GX_TF_CMPR;
    cmpr_art.texture.wrap_s = 1u;
    const auto cmpr_v = vj::VjV3FilmGrainClassifier::classify_batch(
        cmpr_art, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(cmpr_v.kind == vj::VjV3OrthoPassKind::HudSafeZone2D &&
                 cmpr_v.reason == vj::VjV3VerdictReason::UnsupportedCompressedFormatGuarded,
        "Compressed CMPR texture MUST stay HudSafeZone2D");

    // 7. Scissor-restricted inset HUD panel must stay HudSafeZone2D even with fullscreen quad
    vj::GXDrawBatch scissor_hud = vj_v3_append_quad(
        frame, 0.0f, 0.0f, 512.0f, 448.0f, 4.0f, 4.0f, 0.50f, 512.0f, 448.0f
    );
    scissor_hud.has_texture = true;
    scissor_hud.blend_type = 1u;
    scissor_hud.texture.format = vj::GX_TF_I8;
    scissor_hud.texture.width = 64u;
    scissor_hud.texture.height = 64u;
    scissor_hud.scissor[0] = 64u;
    scissor_hud.scissor[1] = 64u;
    scissor_hud.scissor[2] = 320u;
    scissor_hud.scissor[3] = 240u;

    const auto sc_v = vj::VjV3FilmGrainClassifier::classify_batch(
        scissor_hud, frame.vertices.data(), frame.vertices.size(),
        frame.indices.data(), frame.indices.size(),
        0.0f, 0.0f, 512.0f, 448.0f
    );
    vj_v3_expect(sc_v.kind == vj::VjV3OrthoPassKind::HudSafeZone2D &&
                 sc_v.reason == vj::VjV3VerdictReason::ScissorInsetHudGuarded,
        "Scissor-restricted inset HUD panel MUST stay HudSafeZone2D");
}

void test_dual_backend_parity_and_shadow_mode() {
    vj::GXFrameData frame{};
    // Perspective 3D batch
    vj::GXDrawBatch world_3d{};
    world_3d.proj_type = 0u;
    frame.draw_batches.push_back(world_3d);

    // Tiled 8x8 film grain batch
    vj::GXDrawBatch grain = vj_v3_append_tiled_grid(frame, 8u, 8u, 512.0f, 448.0f, 0.30f);
    grain.has_texture = true;
    grain.blend_type = 1u;
    grain.texture.format = vj::GX_TF_I8;
    grain.texture.width = 64u;
    grain.texture.height = 32u;
    grain.texture.wrap_s = 1u;
    grain.texture.wrap_t = 1u;
    frame.draw_batches.push_back(grain);

    // HUD LIFE badge
    vj::GXDrawBatch life = vj_v3_append_quad(
        frame, 12.0f, 12.0f, 120.0f, 48.0f, 1.0f, 1.0f, 1.0f, 512.0f, 448.0f
    );
    life.has_texture = true;
    life.blend_type = 1u;
    life.texture.format = vj::GX_TF_RGBA8;
    life.texture.width = 128u;
    life.texture.height = 32u;
    life.texture.wrap_s = 0u;
    life.texture.wrap_t = 0u;
    frame.draw_batches.push_back(life);

    vj::VjV3FilmGrainClassifier classifier{};
    vj_v3_expect(classifier.is_shadow_mode(), "Classifier must default to Read-Only Shadow Mode");

    const auto vk_snap = classifier.observe_frame(frame, vj::VjV3RenderBackend::Vulkan13, 4740u);
    const auto dx_snap = classifier.observe_frame(frame, vj::VjV3RenderBackend::Direct3D11, 4740u);
    const auto parity = vj::VjV3FilmGrainClassifier::compare_backend_parity(vk_snap, dx_snap);

    vj_v3_expect(parity.parity_passed && parity.mismatched_batches == 0u,
        "Vulkan 1.3 and Direct3D 11 must achieve 100 percent classification parity");
    vj_v3_expect(vk_snap.film_grain_vignette_count == 1u && vk_snap.hud_safe_zone_count == 1u &&
                 vk_snap.world_overlay_count == 1u,
        "Shadow observation counts must match 1 world, 1 grain, 1 HUD batch");
    vj_v3_expect(parity.format_summary().find("parity=PASS") != std::string::npos,
        "Parity report summary must report parity=PASS");

    // Negative parity test: synthetic divergence between snapshots must report FAIL
    vj::VjV3FrameAuditSnapshot diverged_dx = dx_snap;
    diverged_dx.records[1].verdict.kind = vj::VjV3OrthoPassKind::HudSafeZone2D;
    diverged_dx.records[1].verdict.fill_full_efb = false;
    const auto bad_parity = vj::VjV3FilmGrainClassifier::compare_backend_parity(vk_snap, diverged_dx);
    vj_v3_expect(!bad_parity.parity_passed && bad_parity.mismatched_batches == 1u,
        "Divergent Vulkan vs D3D11 verdict must trigger parity FAIL with 1 mismatch");
}

} // namespace

int main() {
    test_stage1_tiled_film_grain_grids();
    test_small_repeating_noise_and_inset_margin();
    test_slow_mach_zoom_cel_vfx_classes();
    test_negative_guards_rule3_hud_and_tutorials();
    test_dual_backend_parity_and_shadow_mode();

    if (g_vj_v3_failures != 0) {
        std::cerr << "VjV3FilmGrainClassifier tests FAILED: " << g_vj_v3_failures << " failure(s).\n";
        return 1;
    }
    std::cout << "VjV3FilmGrainClassifier tests PASSED (all assertions green).\n";
    return 0;
}
