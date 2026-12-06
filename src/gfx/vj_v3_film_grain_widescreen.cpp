#include "vj_v3_film_grain_widescreen.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

namespace vj {
namespace {

inline void vj_v3_fill_ortho_rect(
    float (&proj)[4][4],
    float src_x,
    float src_y,
    float src_w,
    float src_h
) noexcept {
    std::memset(proj, 0, sizeof(proj));
    const float safe_w = (std::fabs(src_w) > 1e-3f) ? src_w : static_cast<float>(kGvfj08DefaultEfbWidth);
    const float safe_h = (std::fabs(src_h) > 1e-3f) ? src_h : static_cast<float>(kGvfj08DefaultEfbHeight);
    proj[0][0] = 2.0f / safe_w;
    proj[0][3] = -1.0f - (2.0f * src_x / safe_w);
    proj[1][1] = -2.0f / safe_h;
    proj[1][3] = 1.0f + (2.0f * src_y / safe_h);
    proj[2][2] = -1.0f;
    proj[3][3] = 1.0f;
}

inline bool vj_v3_is_identity_2d_proj(const float (&proj)[4][4]) noexcept {
    return std::fabs(proj[0][0] - 1.0f) < 1e-4f &&
           std::fabs(proj[1][1] - 1.0f) < 1e-4f &&
           std::fabs(proj[0][3]) < 1e-4f &&
           std::fabs(proj[1][3]) < 1e-4f;
}

inline bool vj_v3_is_blended(const GXDrawBatch& batch) noexcept {
    return (batch.blend_type != 0u) || batch.blend_subtract;
}

inline bool vj_v3_is_nonstandard_vfx_blend_equation(const GXDrawBatch& batch) noexcept {
    if (batch.blend_subtract) {
        return true;
    }
    if (batch.blend_type == 0u) {
        return false;
    }
    // Standard UI alpha blend is src=GX_BL_SRCALPHA (4), dst=GX_BL_INVSRCALPHA (5).
    // Additive (dst=1), multiplicative (src=dst_clr/dst=src_clr), or custom modulation
    // indicates a VFX overlay (film grain, flash, vignette multiply, speedlines).
    const bool is_standard_alpha_blend = (batch.blend_src == 4u && batch.blend_dst == 5u);
    return !is_standard_alpha_blend;
}

inline float vj_v3_compute_effective_alpha(const GXDrawBatch& batch, float avg_vertex_alpha) noexcept {
    const float clamped_vtx = (std::clamp)(avg_vertex_alpha, 0.0f, 1.0f);
    const float clamped_tev = (std::clamp)(batch.tev_color[3], 0.0f, 1.0f);
    const float clamped_konst = (std::clamp)(batch.konst_color[3], 0.0f, 1.0f);
    return (std::min)(clamped_vtx, (std::min)(clamped_tev, clamped_konst));
}

inline bool vj_v3_is_scissor_restricting_to_inset_hud(
    const GXDrawBatch& batch,
    float src_w,
    float src_h,
    float min_ratio
) noexcept {
    const uint32_t sw = batch.scissor[2];
    const uint32_t sh = batch.scissor[3];
    // Zero-sized scissor means uninitialized / unset in unit tests or synthetic frames.
    if (sw == 0u || sh == 0u) {
        return false;
    }
    const float ref_w = (src_w > 1.0f) ? src_w : static_cast<float>(kGvfj08DefaultEfbWidth);
    const float ref_h = (src_h > 1.0f) ? src_h : static_cast<float>(kGvfj08DefaultEfbHeight);
    const float ratio_w = static_cast<float>(sw) / ref_w;
    const float ratio_h = static_cast<float>(sh) / ref_h;
    return (ratio_w < min_ratio) || (ratio_h < min_ratio);
}

inline bool vj_v3_covers_strict_clip(
    const VjV3NdcBounds& b,
    float strict_edge_abs
) noexcept {
    return b.min_nx <= -strict_edge_abs && b.max_nx >= strict_edge_abs &&
           b.min_ny <= -strict_edge_abs && b.max_ny >= strict_edge_abs;
}

inline bool vj_v3_covers_fullscreen_with_margin(
    const VjV3NdcBounds& b,
    const VjV3ClassifierConfig& cfg
) noexcept {
    return (b.span_x() >= cfg.min_fullscreen_ndc_span) &&
           (b.span_y() >= cfg.min_fullscreen_ndc_span) &&
           (b.min_nx <= -cfg.min_fullscreen_edge_abs) &&
           (b.max_nx >= cfg.min_fullscreen_edge_abs) &&
           (b.min_ny <= -cfg.min_fullscreen_edge_abs) &&
           (b.max_ny >= cfg.min_fullscreen_edge_abs);
}

inline bool vj_v3_is_top_or_bottom_fullwidth_strip(
    const VjV3NdcBounds& b,
    const VjV3ClassifierConfig& cfg
) noexcept {
    const bool full_width = (b.min_nx <= -cfg.strict_clip_edge_abs && b.max_nx >= cfg.strict_clip_edge_abs) ||
                            (b.span_x() >= cfg.min_fullscreen_ndc_span &&
                             b.min_nx <= -cfg.min_fullscreen_edge_abs &&
                             b.max_nx >= cfg.min_fullscreen_edge_abs);
    if (!full_width) {
        return false;
    }
    const float sy = b.span_y();
    const bool valid_strip_height = (sy > cfg.min_strip_ndc_height && sy <= cfg.max_strip_ndc_height);
    const bool anchored_top_or_bottom =
        (b.max_ny >= cfg.strip_edge_anchor_abs) || (b.min_ny <= -cfg.strip_edge_anchor_abs);
    return valid_strip_height && anchored_top_or_bottom;
}

inline VjV3OrthoPassVerdict vj_v3_make_verdict(
    VjV3OrthoPassKind kind,
    VjV3VerdictReason reason,
    const VjV3NdcBounds& bounds,
    bool prevents_seam
) noexcept {
    VjV3OrthoPassVerdict out{};
    out.kind = kind;
    out.reason = reason;
    out.fill_full_efb = (kind != VjV3OrthoPassKind::HudSafeZone2D);
    out.prevents_43_pillar_seam = prevents_seam;
    out.bounds = bounds;
    return out;
}

} // namespace

std::string VjV3VfxParityReport::format_summary() const {
    std::ostringstream oss;
    oss << "VjV3VfxParityReport{parity=" << (parity_passed ? "PASS" : "FAIL")
        << ", compared=" << compared_batches
        << ", mismatches=" << mismatched_batches
        << ", vk_grain=" << vulkan_film_grain_count
        << ", d3d11_grain=" << d3d11_film_grain_count
        << ", vk_hud=" << vulkan_hud_safe_count
        << ", d3d11_hud=" << d3d11_hud_safe_count << "}";
    return oss.str();
}

VjV3FilmGrainClassifier::VjV3FilmGrainClassifier(const VjV3ClassifierConfig& config) noexcept
    : config_(config) {}

VjV3NdcBounds VjV3FilmGrainClassifier::compute_ortho_bounds(
    const GXDrawBatch& batch,
    const GXVertex* verts,
    size_t vert_count,
    const uint32_t* indices,
    size_t index_count,
    float src_x,
    float src_y,
    float src_w,
    float src_h,
    uint32_t max_indices
) noexcept {
    VjV3NdcBounds out{};
    const uint32_t effective_max = (max_indices == 0u) ? kVjV3MaxOrthoGridIndices : max_indices;
    if (batch.proj_type != 1u || !verts || !indices ||
        batch.index_count < 3u || batch.index_count > effective_max) {
        return out;
    }
    const size_t offset = static_cast<size_t>(batch.index_offset);
    const size_t count = static_cast<size_t>(batch.index_count);
    if (offset > index_count || count > (index_count - offset)) {
        return out;
    }

    float proj[4][4]{};
    std::memcpy(proj, batch.proj_mtx, sizeof(proj));

    if (vj_v3_is_identity_2d_proj(proj)) {
        // Check if vertices are already in NDC space [-1.5, 1.5] vs pixel ortho space (512x448 or 640x480).
        float raw_min_x = 1e9f;
        float raw_max_x = -1e9f;
        float raw_min_y = 1e9f;
        float raw_max_y = -1e9f;
        for (uint32_t i = 0u; i < batch.index_count; ++i) {
            const uint32_t vi = indices[offset + static_cast<size_t>(i)];
            if (vi >= vert_count) {
                return out;
            }
            const float px = verts[vi].pos[0];
            const float py = verts[vi].pos[1];
            if (!std::isfinite(px) || !std::isfinite(py)) {
                return out;
            }
            raw_min_x = (std::min)(raw_min_x, px);
            raw_max_x = (std::max)(raw_max_x, px);
            raw_min_y = (std::min)(raw_min_y, py);
            raw_max_y = (std::max)(raw_max_y, py);
        }
        const bool already_ndc =
            (raw_min_x <= -0.80f && raw_max_x >= 0.80f && raw_max_x <= 2.0f && raw_min_x >= -2.0f) &&
            (raw_min_y <= -0.80f && raw_max_y >= 0.80f && raw_max_y <= 2.0f && raw_min_y >= -2.0f);
        if (!already_ndc) {
            // Preserve 640x480 VI pixel ortho fallback if vertices clearly span 640x480 while src is 512x448.
            float ortho_w = src_w;
            float ortho_h = src_h;
            if (raw_max_x > 520.0f && raw_max_x <= 660.0f && raw_max_y > 452.0f && raw_max_y <= 500.0f) {
                ortho_w = static_cast<float>(kVjV3ViOrthoWidth);
                ortho_h = static_cast<float>(kVjV3ViOrthoHeight);
            }
            vj_v3_fill_ortho_rect(proj, src_x, src_y, ortho_w, ortho_h);
        }
    }

    float min_nx = 1e9f;
    float max_nx = -1e9f;
    float min_ny = 1e9f;
    float max_ny = -1e9f;
    float min_u = 1e9f;
    float max_u = -1e9f;
    float min_v = 1e9f;
    float max_v = -1e9f;
    double alpha_sum = 0.0;

    for (uint32_t i = 0u; i < batch.index_count; ++i) {
        const uint32_t vi = indices[offset + static_cast<size_t>(i)];
        if (vi >= vert_count) {
            return out;
        }
        const GXVertex& v = verts[vi];
        const float px = v.pos[0];
        const float py = v.pos[1];
        const float pz = v.pos[2];
        const float cx = proj[0][0] * px + proj[0][1] * py + proj[0][2] * pz + proj[0][3];
        const float cy = proj[1][0] * px + proj[1][1] * py + proj[1][2] * pz + proj[1][3];
        const float cw = proj[3][0] * px + proj[3][1] * py + proj[3][2] * pz + proj[3][3];
        const float inv_w = (std::fabs(cw) > 1e-6f) ? (1.0f / cw) : 1.0f;
        const float nx = cx * inv_w;
        const float ny = cy * inv_w;
        if (!std::isfinite(nx) || !std::isfinite(ny)) {
            return out;
        }
        min_nx = (std::min)(min_nx, nx);
        max_nx = (std::max)(max_nx, nx);
        min_ny = (std::min)(min_ny, ny);
        max_ny = (std::max)(max_ny, ny);
        if (std::isfinite(v.uv0[0]) && std::isfinite(v.uv0[1])) {
            min_u = (std::min)(min_u, v.uv0[0]);
            max_u = (std::max)(max_u, v.uv0[0]);
            min_v = (std::min)(min_v, v.uv0[1]);
            max_v = (std::max)(max_v, v.uv0[1]);
        }
        alpha_sum += static_cast<double>(v.color0[3]);
    }

    out.min_nx = min_nx;
    out.max_nx = max_nx;
    out.min_ny = min_ny;
    out.max_ny = max_ny;
    out.min_u = (min_u <= max_u) ? min_u : 0.0f;
    out.max_u = (min_u <= max_u) ? max_u : 0.0f;
    out.min_v = (min_v <= max_v) ? min_v : 0.0f;
    out.max_v = (min_v <= max_v) ? max_v : 0.0f;
    out.avg_vertex_alpha = static_cast<float>(alpha_sum / static_cast<double>(batch.index_count));
    out.valid = true;
    return out;
}

VjV3OrthoPassVerdict VjV3FilmGrainClassifier::classify_batch(
    const GXDrawBatch& batch,
    const GXVertex* verts,
    size_t vert_count,
    const uint32_t* indices,
    size_t index_count,
    float src_x,
    float src_y,
    float src_w,
    float src_h,
    const VjV3ClassifierConfig& config
) noexcept {
    if (batch.proj_type != 1u) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::DepthTestedWorldOverlay,
            VjV3VerdictReason::PerspectiveWorldBatch,
            VjV3NdcBounds{},
            false
        );
    }

    const VjV3NdcBounds bounds = compute_ortho_bounds(
        batch, verts, vert_count, indices, index_count,
        src_x, src_y, src_w, src_h, config.max_tiled_grid_indices
    );
    if (!bounds.valid) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::InvalidGeometryOrBounds,
            bounds,
            false
        );
    }

    // 1. Untextured fullscreen fade/flash/tint or top/bottom Slow cinema bars.
    if (!batch.has_texture && !batch.has_stage1_tex && batch.index_count <= 48u) {
        if (vj_v3_covers_strict_clip(bounds, config.strict_clip_edge_abs) ||
            vj_v3_covers_fullscreen_with_margin(bounds, config)) {
            return vj_v3_make_verdict(
                VjV3OrthoPassKind::FullscreenFadeOrTint,
                VjV3VerdictReason::UntexturedFullscreenFade,
                bounds,
                true
            );
        }
        if (vj_v3_is_top_or_bottom_fullwidth_strip(bounds, config)) {
            return vj_v3_make_verdict(
                VjV3OrthoPassKind::SlowFilmMaskStrip,
                VjV3VerdictReason::UntexturedSlowCinemaBar,
                bounds,
                true
            );
        }
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::SubFullscreenHudGuarded,
            bounds,
            false
        );
    }

    const bool blended = vj_v3_is_blended(batch);
    const uint32_t tex_fmt = batch.texture.format;
    const uint16_t tw = batch.texture.width;
    const uint16_t th = batch.texture.height;
    const bool repeating_wrap = (batch.texture.wrap_s != 0u || batch.texture.wrap_t != 0u);
    const bool repeating_uv = (bounds.span_u() > 1.25f || bounds.span_v() > 1.25f);
    const bool is_tiled_grid = (batch.index_count > 6u);
    const float eff_alpha = vj_v3_compute_effective_alpha(batch, bounds.avg_vertex_alpha);
    const bool is_translucent_alpha = (eff_alpha <= config.translucent_alpha_ceiling);
    const bool nonstandard_vfx_blend = vj_v3_is_nonstandard_vfx_blend_equation(batch);

    // Negative Guard A: Non-blended textured 2D art cards, title screens, and tutorial backgrounds
    // MUST always stay inside the centered 4:3 HUD safe zone.
    if (!batch.has_texture || !blended) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::NonBlendedArtCardGuarded,
            bounds,
            false
        );
    }

    // A translucent, repeating compressed tile can be a full-screen grain pass.
    // Require coverage and repeat in both axes to keep compressed art and HUD in the safe area.
    if (tex_fmt == GX_TF_CMPR && !batch.has_stage1_tex && batch.alpha_compare.is_always_pass() &&
        batch.texture.wrap_s != 0u && batch.texture.wrap_t != 0u &&
        bounds.span_u() >= 2.0f && bounds.span_v() >= 2.0f && is_translucent_alpha &&
        vj_v3_covers_strict_clip(bounds, config.strict_clip_edge_abs) &&
        !vj_v3_is_scissor_restricting_to_inset_hud(batch, src_w, src_h, config.min_scissor_fullscreen_ratio)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
            VjV3VerdictReason::FullscreenCompressedFilmGrain,
            bounds,
            true
        );
    }

    // Negative Guard B: The remaining compressed textures are art and sprite sheets.
    if (tex_fmt == GX_TF_CMPR || tex_fmt == GX_TF_C14X2) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::UnsupportedCompressedFormatGuarded,
            bounds,
            false
        );
    }

    // 2. Textured top/bottom Slow film-sprocket / cinema grain strips (up to 96px tall or repeating S).
    if (!batch.has_stage1_tex && batch.index_count <= 96u &&
        is_direct_postprocess_format(tex_fmt) &&
        (batch.texture.wrap_s != 0u || th <= 96u) &&
        vj_v3_is_top_or_bottom_fullwidth_strip(bounds, config)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::SlowFilmMaskStrip,
            VjV3VerdictReason::TexturedSlowFilmStrip,
            bounds,
            true
        );
    }

    // Negative Guard C: Inset scissor rectangle means a localized HUD / tutorial panel, not fullscreen.
    if (vj_v3_is_scissor_restricting_to_inset_hud(batch, src_w, src_h, config.min_scissor_fullscreen_ratio)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::ScissorInsetHudGuarded,
            bounds,
            false
        );
    }

    // Negative Guard D: Sub-fullscreen quads (LIFE/VFX/04 HUD badges, combo popups, inset 4:3 tutorial cards)
    // MUST stay HudSafeZone2D.
    const bool covers_fullscreen =
        vj_v3_covers_strict_clip(bounds, config.strict_clip_edge_abs) ||
        vj_v3_covers_fullscreen_with_margin(bounds, config);
    if (!covers_fullscreen) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::SubFullscreenHudGuarded,
            bounds,
            false
        );
    }

    // Negative Guard E: Alpha-test punch-through cutout frames (e.g., 4:3 tutorial card green/blue frames
    // with transparent center hole drawn using alpha_compare and clamped wrap) stay HudSafeZone2D.
    if (!batch.alpha_compare.is_always_pass() && !repeating_wrap && !is_tiled_grid &&
        !is_intensity_or_alpha_format(tex_fmt)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::AlphaCutoutCardGuarded,
            bounds,
            false
        );
    }

    // Negative Guard F: Dual-stage textures are only permitted if stage1 is an intensity/alpha mask.
    if (batch.has_stage1_tex && !is_intensity_or_alpha_format(batch.stage1_texture.format)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::FallbackHudSafeZone,
            bounds,
            false
        );
    }

    const bool is_efb_dim = is_efb_copy_dimension(tw, th);
    const bool is_square_mask = is_square_mask_dimension(tw, th);
    const bool is_small_noise = is_small_noise_tile_dimension(tw, th);

    // 3. Cel-shading subtractive outline / edge-detect post-pass over EFB copy.
    if (batch.blend_subtract && is_efb_dim && is_direct_postprocess_format(tex_fmt)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::CelOutlinePostPass,
            VjV3VerdictReason::CelOutlineSubtractiveEfb,
            bounds,
            true
        );
    }

    // 4. Paletted (C4 / C8) film-grain overlays vs paletted 2D art/tutorial cards.
    if (is_paletted_grain_candidate_format(tex_fmt)) {
        const bool ia8_tlut = (batch.tlut.format == 0u);
        const bool has_grain_signal =
            (repeating_wrap && (repeating_uv || is_small_noise || is_tiled_grid)) ||
            (is_tiled_grid && (is_translucent_alpha || nonstandard_vfx_blend || ia8_tlut)) ||
            (ia8_tlut && (is_translucent_alpha || nonstandard_vfx_blend));
        if (has_grain_signal) {
            return vj_v3_make_verdict(
                VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
                VjV3VerdictReason::FullscreenPalettedGrainOverlay,
                bounds,
                true
            );
        }
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::PalettedArtCardGuarded,
            bounds,
            false
        );
    }

    if (!is_direct_postprocess_format(tex_fmt)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::FallbackHudSafeZone,
            bounds,
            false
        );
    }

    // 5. Tiled fullscreen noise grid (4x4 / 8x8 / 16x16 strips, index_count 12..1536).
    if (is_tiled_grid &&
        (is_intensity_or_alpha_format(tex_fmt) || repeating_wrap || is_translucent_alpha || nonstandard_vfx_blend)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
            VjV3VerdictReason::FullscreenTiledFilmGrain,
            bounds,
            true
        );
    }

    // 6. Repeating wrap_s/wrap_t tiled noise quad (including small 32x32 / 64x32 / 128x64 grain textures).
    // Preserve non-repeating square radial spotlight masks (e.g. 128x128 / 256x256 IA8 with [0..1] UVs) for step 7.
    if (repeating_wrap && (repeating_uv || (is_small_noise && !is_square_mask)) &&
        (is_intensity_or_alpha_format(tex_fmt) || tex_fmt == GX_TF_RGB5A3 || tex_fmt == GX_TF_RGBA8) &&
        (repeating_uv || is_intensity_or_alpha_format(tex_fmt) || is_translucent_alpha || nonstandard_vfx_blend)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
            VjV3VerdictReason::FullscreenRepeatingNoiseGrain,
            bounds,
            true
        );
    }

    // 7. Zoom circular spotlight / iris vignette square mask (I4/I8/IA4/IA8/RGB5A3/RGBA8).
    if (is_square_mask &&
        (is_intensity_or_alpha_format(tex_fmt) || tex_fmt == GX_TF_RGB5A3 || tex_fmt == GX_TF_RGBA8) &&
        (is_intensity_or_alpha_format(tex_fmt) || is_translucent_alpha || nonstandard_vfx_blend)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::ZoomSpotlightMask,
            VjV3VerdictReason::ZoomSpotlightRadialMask,
            bounds,
            true
        );
    }

    // 8. Non-square intensity/alpha fullscreen vignette or film-grain sheet (I4/I8/IA4/IA8).
    if (is_intensity_or_alpha_format(tex_fmt)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
            VjV3VerdictReason::FullscreenIntensityVignette,
            bounds,
            true
        );
    }

    // 9. Mach Speed fullscreen speedlines / afterimage EFB copy (RGB565/RGB5A3/RGBA8).
    // Guard against opaque-alpha clamped 4:3 UI frame overlays using standard src_alpha/inv_src_alpha
    // when z_write is enabled (HUD frame) vs true EFB copy post-process.
    if (is_efb_dim) {
        if (!batch.z_write || is_translucent_alpha || nonstandard_vfx_blend || tex_fmt == GX_TF_RGB565) {
            return vj_v3_make_verdict(
                VjV3OrthoPassKind::MachAfterimageOrSpeedline,
                VjV3VerdictReason::MachAfterimageEfbCopy,
                bounds,
                true
            );
        }
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::HudSafeZone2D,
            VjV3VerdictReason::FallbackHudSafeZone,
            bounds,
            false
        );
    }

    // 10. General translucent RGB5A3/RGBA8 fullscreen vignette overlay (non-square, non-EFB).
    if ((tex_fmt == GX_TF_RGB5A3 || tex_fmt == GX_TF_RGBA8) &&
        (is_translucent_alpha || nonstandard_vfx_blend)) {
        return vj_v3_make_verdict(
            VjV3OrthoPassKind::FullscreenFilmGrainOrVignette,
            VjV3VerdictReason::FullscreenTranslucentVignette,
            bounds,
            true
        );
    }

    return vj_v3_make_verdict(
        VjV3OrthoPassKind::HudSafeZone2D,
        VjV3VerdictReason::FallbackHudSafeZone,
        bounds,
        false
    );
}

VjV3FrameAuditSnapshot VjV3FilmGrainClassifier::observe_frame(
    const GXFrameData& frame,
    VjV3RenderBackend backend,
    uint64_t frame_index
) const {
    VjV3FrameAuditSnapshot snap{};
    snap.backend = backend;
    snap.frame_index = frame_index;
    snap.total_batches = static_cast<uint32_t>(frame.draw_batches.size());
    snap.records.reserve(frame.draw_batches.size());

    const float src_x = static_cast<float>(frame.disp_copy_src[0]);
    const float src_y = static_cast<float>(frame.disp_copy_src[1]);
    const float src_w = static_cast<float>((std::max)(uint16_t{1u}, frame.disp_copy_src[2]));
    const float src_h = static_cast<float>((std::max)(uint16_t{1u}, frame.disp_copy_src[3]));

    const GXVertex* verts = frame.vertices.empty() ? nullptr : frame.vertices.data();
    const uint32_t* idxs = frame.indices.empty() ? nullptr : frame.indices.data();

    for (size_t i = 0u; i < frame.draw_batches.size(); ++i) {
        const GXDrawBatch& batch = frame.draw_batches[i];
        const VjV3OrthoPassVerdict verdict = classify_batch(
            batch, verts, frame.vertices.size(), idxs, frame.indices.size(),
            src_x, src_y, src_w, src_h, config_
        );
        if (batch.proj_type == 1u) {
            ++snap.ortho_batches;
        }
        if (verdict.prevents_43_pillar_seam) {
            ++snap.pillar_seam_mitigated_count;
        }
        switch (verdict.kind) {
            case VjV3OrthoPassKind::HudSafeZone2D:
                ++snap.hud_safe_zone_count;
                break;
            case VjV3OrthoPassKind::SlowFilmMaskStrip:
                ++snap.slow_strip_count;
                break;
            case VjV3OrthoPassKind::FullscreenFadeOrTint:
                ++snap.fade_tint_count;
                break;
            case VjV3OrthoPassKind::MachAfterimageOrSpeedline:
                ++snap.mach_afterimage_count;
                break;
            case VjV3OrthoPassKind::ZoomSpotlightMask:
                ++snap.zoom_spotlight_count;
                break;
            case VjV3OrthoPassKind::CelOutlinePostPass:
                ++snap.cel_outline_count;
                break;
            case VjV3OrthoPassKind::DepthTestedWorldOverlay:
                ++snap.world_overlay_count;
                break;
            case VjV3OrthoPassKind::FullscreenFilmGrainOrVignette:
                ++snap.film_grain_vignette_count;
                break;
        }

        VjV3BatchTelemetryRecord rec{};
        rec.batch_index = static_cast<uint32_t>(i);
        rec.index_count = batch.index_count;
        rec.texture_format = batch.texture.format;
        rec.texture_width = batch.texture.width;
        rec.texture_height = batch.texture.height;
        rec.blended = vj_v3_is_blended(batch);
        rec.repeating_wrap = (batch.texture.wrap_s != 0u || batch.texture.wrap_t != 0u);
        rec.verdict = verdict;
        snap.records.push_back(rec);
    }

    return snap;
}

VjV3VfxParityReport VjV3FilmGrainClassifier::compare_backend_parity(
    const VjV3FrameAuditSnapshot& vulkan_snapshot,
    const VjV3FrameAuditSnapshot& d3d11_snapshot
) {
    VjV3VfxParityReport report{};
    report.vulkan_film_grain_count = vulkan_snapshot.film_grain_vignette_count;
    report.d3d11_film_grain_count = d3d11_snapshot.film_grain_vignette_count;
    report.vulkan_hud_safe_count = vulkan_snapshot.hud_safe_zone_count;
    report.d3d11_hud_safe_count = d3d11_snapshot.hud_safe_zone_count;

    const size_t min_count = (std::min)(vulkan_snapshot.records.size(), d3d11_snapshot.records.size());
    report.compared_batches = static_cast<uint32_t>(min_count);

    for (size_t i = 0u; i < min_count; ++i) {
        const auto& vk_rec = vulkan_snapshot.records[i];
        const auto& dx_rec = d3d11_snapshot.records[i];
        if (vk_rec.verdict.kind != dx_rec.verdict.kind ||
            vk_rec.verdict.fill_full_efb != dx_rec.verdict.fill_full_efb) {
            VjV3VfxParityMismatch mm{};
            mm.batch_index = static_cast<uint32_t>(i);
            mm.vulkan_kind = vk_rec.verdict.kind;
            mm.d3d11_kind = dx_rec.verdict.kind;
            mm.vulkan_reason = vk_rec.verdict.reason;
            mm.d3d11_reason = dx_rec.verdict.reason;
            report.mismatches.push_back(mm);
        }
    }

    if (vulkan_snapshot.records.size() != d3d11_snapshot.records.size()) {
        const size_t extra = (std::max)(vulkan_snapshot.records.size(), d3d11_snapshot.records.size()) - min_count;
        report.mismatched_batches = static_cast<uint32_t>(report.mismatches.size() + extra);
    } else {
        report.mismatched_batches = static_cast<uint32_t>(report.mismatches.size());
    }
    report.parity_passed = (report.mismatched_batches == 0u);
    return report;
}

const char* VjV3FilmGrainClassifier::kind_name(VjV3OrthoPassKind kind) noexcept {
    switch (kind) {
        case VjV3OrthoPassKind::HudSafeZone2D: return "HudSafeZone2D";
        case VjV3OrthoPassKind::SlowFilmMaskStrip: return "SlowFilmMaskStrip";
        case VjV3OrthoPassKind::FullscreenFadeOrTint: return "FullscreenFadeOrTint";
        case VjV3OrthoPassKind::MachAfterimageOrSpeedline: return "MachAfterimageOrSpeedline";
        case VjV3OrthoPassKind::ZoomSpotlightMask: return "ZoomSpotlightMask";
        case VjV3OrthoPassKind::CelOutlinePostPass: return "CelOutlinePostPass";
        case VjV3OrthoPassKind::DepthTestedWorldOverlay: return "DepthTestedWorldOverlay";
        case VjV3OrthoPassKind::FullscreenFilmGrainOrVignette: return "FullscreenFilmGrainOrVignette";
    }
    return "Unknown";
}

const char* VjV3FilmGrainClassifier::reason_name(VjV3VerdictReason reason) noexcept {
    switch (reason) {
        case VjV3VerdictReason::PerspectiveWorldBatch: return "PerspectiveWorldBatch";
        case VjV3VerdictReason::InvalidGeometryOrBounds: return "InvalidGeometryOrBounds";
        case VjV3VerdictReason::UntexturedFullscreenFade: return "UntexturedFullscreenFade";
        case VjV3VerdictReason::UntexturedSlowCinemaBar: return "UntexturedSlowCinemaBar";
        case VjV3VerdictReason::TexturedSlowFilmStrip: return "TexturedSlowFilmStrip";
        case VjV3VerdictReason::NonBlendedArtCardGuarded: return "NonBlendedArtCardGuarded";
        case VjV3VerdictReason::ScissorInsetHudGuarded: return "ScissorInsetHudGuarded";
        case VjV3VerdictReason::AlphaCutoutCardGuarded: return "AlphaCutoutCardGuarded";
        case VjV3VerdictReason::UnsupportedCompressedFormatGuarded: return "UnsupportedCompressedFormatGuarded";
        case VjV3VerdictReason::PalettedArtCardGuarded: return "PalettedArtCardGuarded";
        case VjV3VerdictReason::SubFullscreenHudGuarded: return "SubFullscreenHudGuarded";
        case VjV3VerdictReason::CelOutlineSubtractiveEfb: return "CelOutlineSubtractiveEfb";
        case VjV3VerdictReason::ZoomSpotlightRadialMask: return "ZoomSpotlightRadialMask";
        case VjV3VerdictReason::MachAfterimageEfbCopy: return "MachAfterimageEfbCopy";
        case VjV3VerdictReason::FullscreenTiledFilmGrain: return "FullscreenTiledFilmGrain";
        case VjV3VerdictReason::FullscreenRepeatingNoiseGrain: return "FullscreenRepeatingNoiseGrain";
        case VjV3VerdictReason::FullscreenIntensityVignette: return "FullscreenIntensityVignette";
        case VjV3VerdictReason::FullscreenPalettedGrainOverlay: return "FullscreenPalettedGrainOverlay";
        case VjV3VerdictReason::FullscreenTranslucentVignette: return "FullscreenTranslucentVignette";
        case VjV3VerdictReason::FallbackHudSafeZone: return "FallbackHudSafeZone";
    }
    return "Unknown";
}

} // namespace vj
