#pragma once

#include "vj_config.hpp"
#include "vj_gx_types.hpp"
#include "vj_v3_film_grain_widescreen.hpp"
#include "vj_game_adapter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace vj {

struct alignas(16) GXSceneConstantsCPU {
    float    uProjection[4][4];
    float    uModelView[4][4];
    float    uTevColor0[4];
    float    uKonstColor[4];
    float    uViewportSize[2];
    uint32_t uEnableAlphaTest;
    float    uAlphaRef;
    uint32_t uTevMode;
    float    uTevScale;
    uint32_t uStage1Mode;
    float    uPad0;
};

struct alignas(16) FxaaConstantsCPU {
    float uInvScreenSize[2];
    float uSubpixQuality;
    float uEdgeThreshold;
    float uBrightness;
    float uGamma;
    float uPad[2];
};

inline bool gx_uses_logic_op(const GXDrawBatch& batch) noexcept {
    return batch.blend_logic_en && !batch.blend_subtract && batch.blend_type == 0u;
}

struct GpuHostDiagnostics {
    std::string adapter_name;
    bool hardware_accelerated = false;
    uint32_t msaa_samples = 1u;
    size_t cached_pipeline_states = 0u;
    uint64_t texture_hits = 0u;
    uint64_t texture_misses = 0u;
    size_t texture_cache_bytes = 0u;
    size_t descriptor_pools = 0u;
    uint64_t descriptor_watermark_hits = 0u;
    size_t last_draw_batches = 0u;
    size_t last_triangles = 0u;
};

struct HostViewportRect {
    float x      = 0.0f;
    float y      = 0.0f;
    float width  = 0.0f;
    float height = 0.0f;
};

struct SymmetricOrthoRect {
    float left   = 0.0f;
    float right  = 512.0f;
    float top    = 0.0f;
    float bottom = 448.0f;
};

struct ClampedTextPlacement {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct Card1WidescreenPatchResult {
    uint32_t patched_count  = 0u;
    float    applied_aspect = 4.0f / 3.0f;
    bool     main_patched   = false;
    bool     light_patched  = false;
};

constexpr size_t   kHostMaxDynamicVertices    = 524288u;
constexpr size_t   kHostMaxDynamicIndices     = 1572864u;
constexpr size_t   kGpuTextureCacheBudgetBytes = 256u * 1024u * 1024u;

inline size_t grown_stream_capacity(size_t required, size_t capacity, size_t initial, size_t limit) noexcept {
    return (std::min)(limit, (std::max)({required, initial, capacity + capacity / 2u}));
}

constexpr size_t   kMaxGpuCachedTextures      = 2048u; // >= 2048 per ngc-winport-kit baseline
constexpr size_t   kMaxGpuCachedTexts         = 256u;
constexpr uint32_t kCachedMem1Base = uint32_t{1} << 31u;
constexpr float    kBase43AspectRatio         = 4.0f / 3.0f;
constexpr uint32_t kGvfj08Native43AspectBits  = 0x3FAAAAABu; // IEEE-754 4.0f / 3.0f

static_assert(sizeof(GXVertex) == 48u, "GXVertex size must match SPIR-V/HLSL input stride");
static_assert(sizeof(GXSceneConstantsCPU) == 192u, "GXSceneConstantsCPU size must match SPIR-V/HLSL UBO");
static_assert(sizeof(FxaaConstantsCPU) == 32u, "FxaaConstantsCPU size must match SPIR-V/HLSL UBO");

[[nodiscard]] constexpr bool eval_gx_compare_u8(uint8_t val, uint8_t cmp, uint8_t ref) noexcept {
    switch (cmp & 7u) {
        case GX_CMP_NEVER:   return false;
        case GX_CMP_LESS:    return val < ref;
        case GX_CMP_EQUAL:   return val == ref;
        case GX_CMP_LEQUAL:  return val <= ref;
        case GX_CMP_GREATER: return val > ref;
        case GX_CMP_NEQUAL:  return val != ref;
        case GX_CMP_GEQUAL:  return val >= ref;
        case GX_CMP_ALWAYS:  return true;
        default:             return true;
    }
}

[[nodiscard]] constexpr bool eval_gx_alpha_compare(uint8_t alpha, const GXAlphaCompareState& ac) noexcept {
    const bool r0 = eval_gx_compare_u8(alpha, ac.comp0, ac.ref0);
    const bool r1 = eval_gx_compare_u8(alpha, ac.comp1, ac.ref1);
    switch (ac.op & 3u) {
        case GX_AOP_AND:  return r0 && r1;
        case GX_AOP_OR:   return r0 || r1;
        case GX_AOP_XOR:  return r0 != r1;
        case GX_AOP_XNOR: return r0 == r1;
        default:          return true;
    }
}

inline float resolve_disp_gamma_value(uint32_t disp_copy_gamma) noexcept {
    return (disp_copy_gamma == 1u) ? 1.35f : ((disp_copy_gamma >= 2u) ? 1.65f : 1.0f);
}

inline HostViewportRect compute_output_viewport_rect(
    AspectRatioMode mode,
    uint32_t target_w,
    uint32_t target_h
) noexcept {
    const float out_w = static_cast<float>((std::max)(1u, target_w));
    const float out_h = static_cast<float>((std::max)(1u, target_h));
    const float win_aspect = out_w / out_h;
    const float tgt_aspect = ngc::resolve_target_aspect_ratio(mode);
    HostViewportRect vp{};
    if (std::fabs(win_aspect - tgt_aspect) < 0.01f) {
        vp.x      = 0.0f;
        vp.y      = 0.0f;
        vp.width  = out_w;
        vp.height = out_h;
    } else if (win_aspect > tgt_aspect) {
        vp.width  = out_h * tgt_aspect;
        vp.height = out_h;
        vp.x      = (out_w - vp.width) * 0.5f;
        vp.y      = 0.0f;
    } else {
        vp.width  = out_w;
        vp.height = out_w / tgt_aspect;
        vp.x      = 0.0f;
        vp.y      = (out_h - vp.height) * 0.5f;
    }
    return vp;
}

// Supports 1x native EFB preset (480p) alongside 2x..6x upscaled presets
inline void compute_efb_dimensions(
    const RuntimeConfig& cfg,
    uint32_t swapchain_height,
    uint32_t& out_efb_w,
    uint32_t& out_efb_h
) noexcept {
    const float aspect = ngc::resolve_target_aspect_ratio(cfg.aspect_ratio);
    const uint32_t scale = std::clamp(cfg.internal_scale_factor, 1u, 6u);
    uint32_t target_h = (std::min)(2880u, 480u * scale);
    // Preserve 1x native EFB unconditionally; avoid fractional downsampling for >1x
    if (scale > 1u && swapchain_height > 0u && target_h > swapchain_height && (target_h % swapchain_height) != 0u) {
        target_h = swapchain_height;
    }
    out_efb_h = target_h;
    out_efb_w = (std::max)(16u, (static_cast<uint32_t>(static_cast<float>(out_efb_h) * aspect + 0.5f) + 1u) & ~1u);
}

// Computes symmetric centered horizontal expansion of GVFJ08's native 512x448 4:3-PAR
// EFB space for widescreen aspect ratios (16:9, 21:9), preserving exact 4:3 CRT glyph PAR.
[[nodiscard]] constexpr SymmetricOrthoRect compute_symmetric_512x448_ortho(float target_aspect) noexcept {
    constexpr float kBaseW = static_cast<float>(kGvfj08DefaultEfbWidth);
    constexpr float kBaseH = static_cast<float>(kGvfj08DefaultEfbHeight);
    if (target_aspect <= kBase43AspectRatio + 0.001f) {
        return SymmetricOrthoRect{0.0f, kBaseW, 0.0f, kBaseH};
    }
    const float span_w = kBaseW * (target_aspect / kBase43AspectRatio);
    const float pad_x  = (span_w - kBaseW) * 0.5f;
    return SymmetricOrthoRect{-pad_x, kBaseW + pad_x, 0.0f, kBaseH};
}

[[nodiscard]] inline SymmetricOrthoRect compute_symmetric_512x448_ortho(AspectRatioMode mode) noexcept {
    return compute_symmetric_512x448_ortho(ngc::resolve_target_aspect_ratio(mode));
}

inline void fill_ortho_rect(
    float proj[4][4],
    float left,
    float top,
    float width,
    float height
) noexcept {
    const float w = (width > 1.0f) ? width : static_cast<float>(kGvfj08DefaultEfbWidth);
    const float h = (height > 1.0f) ? height : static_cast<float>(kGvfj08DefaultEfbHeight);
    std::memset(proj, 0, 16u * sizeof(float));
    proj[0][0] =  2.0f / w;
    proj[0][3] = -1.0f - (2.0f * left) / w;
    proj[1][1] = -2.0f / h;
    proj[1][3] =  1.0f + (2.0f * top) / h;
    proj[2][2] =  1.0f / 2000.0f;
    proj[2][3] = -0.5f;
    proj[3][3] =  1.0f;
}


inline void pack_alpha_compare_ubo(const GXAlphaCompareState& ac, uint32_t& out_enable, float& out_ref) noexcept {
    if (ac.is_always_pass()) {
        out_enable = 0u;
        out_ref    = 0.0f;
        return;
    }
    out_enable =
        (1u << 31u) |
        static_cast<uint32_t>(ac.ref0) |
        (static_cast<uint32_t>(ac.ref1) << 8u) |
        ((static_cast<uint32_t>(ac.comp0) & 7u) << 16u) |
        ((static_cast<uint32_t>(ac.comp1) & 7u) << 19u) |
        ((static_cast<uint32_t>(ac.op) & 3u) << 22u);
    if (ac.is_always_fail()) {
        out_ref = 2.0f;
    } else if (ac.comp0 == GX_CMP_GEQUAL) {
        out_ref = static_cast<float>(ac.ref0) / 255.0f;
    } else if (ac.comp0 == GX_CMP_GREATER) {
        out_ref = (static_cast<float>(ac.ref0) + 0.5f) / 255.0f;
    } else if (ac.comp1 == GX_CMP_GEQUAL) {
        out_ref = static_cast<float>(ac.ref1) / 255.0f;
    } else if (ac.comp1 == GX_CMP_GREATER) {
        out_ref = (static_cast<float>(ac.ref1) + 0.5f) / 255.0f;
    } else {
        out_ref = 0.01f;
    }
}


inline GXSceneConstantsCPU make_gx_scene_constants(const GXDrawBatch& batch, float src_x, float src_y,
                                                   float src_w, float src_h, uint32_t efb_w, uint32_t efb_h) noexcept {
    GXSceneConstantsCPU constants{};
    std::memcpy(constants.uProjection, batch.proj_mtx, sizeof(constants.uProjection));
    if (batch.proj_type == 1u && std::fabs(constants.uProjection[0][0] - 1.0f) < 1e-4f &&
        std::fabs(constants.uProjection[1][1] - 1.0f) < 1e-4f) {
        fill_ortho_rect(constants.uProjection, src_x, src_y, src_w, src_h);
    }
    for (size_t i = 0; i < 4u; ++i) constants.uModelView[i][i] = 1.0f;
    std::memcpy(constants.uTevColor0, batch.tev_color, sizeof(constants.uTevColor0));
    std::memcpy(constants.uKonstColor, batch.konst_color, sizeof(constants.uKonstColor));
    constants.uViewportSize[0] = static_cast<float>(efb_w);
    constants.uViewportSize[1] = static_cast<float>(efb_h);
    pack_alpha_compare_ubo(batch.alpha_compare, constants.uEnableAlphaTest, constants.uAlphaRef);
    constants.uTevMode = batch.tev_mode;
    constants.uTevScale = batch.tev_scale;
    constants.uStage1Mode = batch.has_stage1_tex ? batch.stage1_op : 0u;
    return constants;
}

inline bool gx_batch_indices_fit(const GXDrawBatch& batch, const uint32_t* indices, size_t index_count,
                                  size_t vertex_count, bool vertices_truncated) noexcept {
    const size_t start = batch.index_offset;
    if (start > index_count || batch.index_count == 0u || batch.index_count > index_count - start) return false;
    return !vertices_truncated ||
           std::all_of(indices + start, indices + start + batch.index_count,
                       [vertex_count](uint32_t index) { return index < vertex_count; });
}

inline void fill_symmetric_512x448_ortho_matrix(
    float out_proj[4][4],
    float target_aspect,
    float near_z = 0.0f,
    float far_z = -100.0f
) noexcept {
    const SymmetricOrthoRect r = compute_symmetric_512x448_ortho(target_aspect);
    std::memset(out_proj, 0, 16u * sizeof(float));
    const float w  = r.right - r.left;
    const float h  = r.bottom - r.top;
    const float dz = far_z - near_z;
    out_proj[0][0] =  2.0f / w;
    out_proj[0][3] = -(r.right + r.left) / w;
    out_proj[1][1] = -2.0f / h;
    out_proj[1][3] =  (r.bottom + r.top) / h;
    out_proj[2][2] = (std::fabs(dz) > 1e-6f) ? (-1.0f / dz) : 0.0f;
    out_proj[2][3] = (std::fabs(dz) > 1e-6f) ? (near_z / dz) : 0.0f;
    out_proj[3][3] =  1.0f;
}

// Re-asserted in begin_frame for both Vulkan 1.3 and D3D11
inline ngc::OrthoBounds compute_frame_symmetric_2d_ortho(AspectRatioMode mode, float out_proj[4][4]) noexcept {
    const ngc::OrthoBounds b = ngc::compute_symmetric_ortho_bounds(mode);
    fill_ortho_rect(out_proj, b.left, b.top, b.right - b.left, b.bottom - b.top);
    return b;
}

inline void fill_centered_43_overlay_ortho_rect(
    float proj[4][4],
    float src_x,
    float src_y,
    float src_w,
    float src_h,
    float out_w,
    float out_h
) noexcept {
    const float w = (src_w > 1.0f) ? src_w : static_cast<float>(kGvfj08DefaultEfbWidth);
    const float h = (src_h > 1.0f) ? src_h : static_cast<float>(kGvfj08DefaultEfbHeight);
    const float win_aspect = (out_h > 1.0f) ? (out_w / out_h) : kBase43AspectRatio;
    if (win_aspect > kBase43AspectRatio + 0.01f) {
        const float span_w = w * (win_aspect / kBase43AspectRatio);
        const float centered_left = src_x - (span_w - w) * 0.5f;
        fill_ortho_rect(proj, centered_left, src_y, span_w, h);
    } else if (win_aspect < kBase43AspectRatio - 0.01f && win_aspect > 0.1f) {
        const float span_h = h * (kBase43AspectRatio / win_aspect);
        const float centered_top = src_y - (span_h - h) * 0.5f;
        fill_ortho_rect(proj, src_x, centered_top, w, span_h);
    } else {
        fill_ortho_rect(proj, src_x, src_y, w, h);
    }
}

// Horizontal 3D perspective widening helper keeping vertical FOV invariant
// so cel-shading inverted-hull outlines remain aligned with 3D meshes.
inline void widen_3d_perspective_matrix(
    float proj[4][4],
    float target_aspect,
    float native_aspect = kBase43AspectRatio
) noexcept {
    if (target_aspect > native_aspect + 0.001f && native_aspect > 0.1f) {
        proj[0][0] *= (native_aspect / target_aspect);
    }
}

// DEC-022 Presentation Surface Classification:
//   - Live3DGameplay / RealtimeCutscene3D: true widescreen via horizontal FOV expansion (never stretched).
//   - PrerenderedFmvMovie / FixedAspectCard2D: centered 4:3 viewport with left/right pillarbox film masks.
enum class PresentationSurfaceKind : uint8_t {
    Live3DGameplay      = 0u,
    RealtimeCutscene3D  = 1u,
    PrerenderedFmvMovie = 2u,
    FixedAspectCard2D   = 3u
};

struct MaskedPillarboxViewport {
    HostViewportRect content_vp{};
    HostViewportRect left_mask_bar{};
    HostViewportRect right_mask_bar{};
    uint32_t         scissor[4]          = {0u, 0u, 1u, 1u};
    bool             has_pillarbox_masks = false;
    float            content_aspect      = kBase43AspectRatio;
};

struct TrueWidescreenFrustumResult {
    float proj[4][4]{};
    float native_aspect    = kBase43AspectRatio;
    float target_aspect    = kBase43AspectRatio;
    float horizontal_scale = 1.0f;
    bool  widened          = false;
    bool  already_widened  = false;
};

[[nodiscard]] inline MaskedPillarboxViewport compute_masked_4_3_viewport(
    uint32_t target_w,
    uint32_t target_h,
    float content_aspect = kBase43AspectRatio
) noexcept {
    const float out_w = static_cast<float>((std::max)(1u, target_w));
    const float out_h = static_cast<float>((std::max)(1u, target_h));
    const float safe_aspect = (content_aspect >= 0.5f && content_aspect <= 4.0f) ? content_aspect : kBase43AspectRatio;
    const float win_aspect = out_w / out_h;

    MaskedPillarboxViewport res{};
    res.content_aspect = safe_aspect;

    if (win_aspect > safe_aspect + 0.005f) {
        const float cw = std::floor(out_h * safe_aspect + 0.5f);
        const float pad_l = std::floor((out_w - cw) * 0.5f);
        const float pad_r = (std::max)(0.0f, out_w - pad_l - cw);
        res.content_vp          = HostViewportRect{pad_l, 0.0f, cw, out_h};
        res.left_mask_bar       = HostViewportRect{0.0f, 0.0f, pad_l, out_h};
        res.right_mask_bar      = HostViewportRect{pad_l + cw, 0.0f, pad_r, out_h};
        res.has_pillarbox_masks = (pad_l > 0.5f || pad_r > 0.5f);
    } else if (win_aspect < safe_aspect - 0.005f) {
        const float ch = std::floor(out_w / safe_aspect + 0.5f);
        const float pad_t = std::floor((out_h - ch) * 0.5f);
        res.content_vp          = HostViewportRect{0.0f, pad_t, out_w, ch};
        res.left_mask_bar       = HostViewportRect{0.0f, 0.0f, 0.0f, 0.0f};
        res.right_mask_bar      = HostViewportRect{0.0f, 0.0f, 0.0f, 0.0f};
        res.has_pillarbox_masks = false;
    } else {
        res.content_vp          = HostViewportRect{0.0f, 0.0f, out_w, out_h};
        res.has_pillarbox_masks = false;
    }

    res.scissor[0] = static_cast<uint32_t>((std::max)(0.0f, res.content_vp.x));
    res.scissor[1] = static_cast<uint32_t>((std::max)(0.0f, res.content_vp.y));
    res.scissor[2] = static_cast<uint32_t>((std::max)(1.0f, res.content_vp.width));
    res.scissor[3] = static_cast<uint32_t>((std::max)(1.0f, res.content_vp.height));
    return res;
}

[[nodiscard]] inline HostViewportRect resolve_surface_viewport(
    PresentationSurfaceKind surface,
    AspectRatioMode mode,
    uint32_t target_w,
    uint32_t target_h
) noexcept {
    if (surface == PresentationSurfaceKind::PrerenderedFmvMovie ||
        surface == PresentationSurfaceKind::FixedAspectCard2D) {
        return compute_masked_4_3_viewport(target_w, target_h, kBase43AspectRatio).content_vp;
    }
    return compute_output_viewport_rect(mode, target_w, target_h);
}

[[nodiscard]] inline bool is_custom_3d_perspective_matrix(
    const float proj[4][4],
    uint32_t proj_type
) noexcept {
    if (proj_type != 0u) {
        return false;
    }
    const float m00 = proj[0][0];
    const float m11 = proj[1][1];
    const float m32 = proj[3][2];
    const float m33 = proj[3][3];
    if (!std::isfinite(m00) || !std::isfinite(m11) || !std::isfinite(m32) || !std::isfinite(m33)) {
        return false;
    }
    if (std::fabs(m00) < 1e-4f || std::fabs(m11) < 1e-4f) {
        return false;
    }
    if (std::fabs(m32 + 1.0f) > 1e-2f || std::fabs(m33) > 1e-2f) {
        return false;
    }
    const float inferred_aspect = std::fabs(m11 / m00);
    return inferred_aspect >= 0.5f && inferred_aspect <= 4.0f;
}

[[nodiscard]] inline float infer_perspective_matrix_aspect(const float proj[4][4]) noexcept {
    if (std::fabs(proj[0][0]) < 1e-6f || !std::isfinite(proj[0][0]) || !std::isfinite(proj[1][1])) {
        return kBase43AspectRatio;
    }
    return std::fabs(proj[1][1] / proj[0][0]);
}

[[nodiscard]] inline TrueWidescreenFrustumResult compute_true_widescreen_frustum(
    const float in_proj[4][4],
    uint32_t proj_type,
    float target_aspect,
    PresentationSurfaceKind surface = PresentationSurfaceKind::Live3DGameplay,
    float native_aspect = kBase43AspectRatio
) noexcept {
    TrueWidescreenFrustumResult res{};
    std::memcpy(res.proj, in_proj, 16u * sizeof(float));
    res.native_aspect = (native_aspect >= 0.5f && native_aspect <= 4.0f) ? native_aspect : kBase43AspectRatio;
    res.target_aspect = (target_aspect >= 0.5f && target_aspect <= 4.0f) ? target_aspect : kBase43AspectRatio;

    if (surface == PresentationSurfaceKind::PrerenderedFmvMovie ||
        surface == PresentationSurfaceKind::FixedAspectCard2D) {
        return res;
    }
    if (!is_custom_3d_perspective_matrix(in_proj, proj_type)) {
        return res;
    }
    if (res.target_aspect <= res.native_aspect + 0.001f) {
        return res;
    }

    const float inferred = infer_perspective_matrix_aspect(in_proj);
    // Avoid double-widening if Card 1 hot-patch already generated the matrix at target_aspect
    if (std::fabs(inferred - res.target_aspect) <= 0.03f) {
        res.already_widened = true;
        return res;
    }

    const float base_for_scale = (std::fabs(inferred - res.native_aspect) <= 0.15f) ? inferred : res.native_aspect;
    const float h_scale = base_for_scale / res.target_aspect;
    res.proj[0][0] *= h_scale;
    res.horizontal_scale = h_scale;
    res.widened = true;
    return res;
}

// Card 1 Widescreen 3D perspective aspect ratio memory hot-patch helpers
// Targets verified GVFJ08 Rev 0 .rodata/.sdata2 float constants:
//   - Main camera C_MTXPerspective aspect
//   - Projected-light C_MTXLightPerspective aspect
[[nodiscard]] inline float resolve_card1_widescreen_aspect(const RuntimeConfig& cfg) noexcept {
    const float a = ngc::resolve_target_aspect_ratio(cfg.aspect_ratio);
    return (a >= 0.5f && a <= 4.0f) ? a : kBase43AspectRatio;
}

[[nodiscard]] inline uint32_t float_to_ieee754_u32(float v) noexcept {
    uint32_t bits = 0u;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

[[nodiscard]] inline float ieee754_u32_to_float(uint32_t bits) noexcept {
    float v = 0.0f;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

template <typename ReadU32Fn, typename WriteU32Fn>
inline Card1WidescreenPatchResult apply_card1_widescreen_aspect_patch(
    float target_aspect,
    ReadU32Fn&& read_u32_be,
    WriteU32Fn&& write_u32_be,
    const std::vector<uint32_t>& addrs = {kGvfj08PerspAspectMainVa, kGvfj08PerspAspectLightVa},
    bool force_overwrite = false
) {
    Card1WidescreenPatchResult res{};
    const float safe_aspect = (target_aspect >= 0.5f && target_aspect <= 4.0f) ? target_aspect : kBase43AspectRatio;
    res.applied_aspect = safe_aspect;
    const uint32_t new_bits = float_to_ieee754_u32(safe_aspect);

    for (const uint32_t va : addrs) {
        if ((va & 3u) != 0u || va < kCachedMem1Base) {
            continue;
        }
        const uint32_t cur_bits = static_cast<uint32_t>(read_u32_be(va));
        const float cur_val = ieee754_u32_to_float(cur_bits);
        const bool plausible_aspect = std::isfinite(cur_val) && cur_val >= 1.0f && cur_val <= 4.0f;
        if (!force_overwrite && !plausible_aspect) {
            continue;
        }
        write_u32_be(va, new_bits);
        res.patched_count += 1u;
        if (va == kGvfj08PerspAspectMainVa)  res.main_patched  = true;
        if (va == kGvfj08PerspAspectLightVa) res.light_patched = true;
    }
    return res;
}

inline Card1WidescreenPatchResult apply_card1_widescreen_aspect_patch_mem1(
    uint8_t* mem1_base,
    size_t mem1_size,
    float target_aspect,
    const std::vector<uint32_t>& addrs = {kGvfj08PerspAspectMainVa, kGvfj08PerspAspectLightVa},
    bool force_overwrite = false
) noexcept {
    Card1WidescreenPatchResult res{};
    const float safe_aspect = (target_aspect >= 0.5f && target_aspect <= 4.0f) ? target_aspect : kBase43AspectRatio;
    res.applied_aspect = safe_aspect;
    if (!mem1_base || mem1_size < 4u) {
        return res;
    }
    const uint32_t new_bits = float_to_ieee754_u32(safe_aspect);
    for (const uint32_t va : addrs) {
        if ((va & 3u) != 0u || va < kCachedMem1Base) {
            continue;
        }
        const size_t off = static_cast<size_t>(va - kCachedMem1Base);
        if (off > mem1_size - 4u) {
            continue;
        }
        const uint32_t cur_bits =
            (static_cast<uint32_t>(mem1_base[off + 0u]) << 24u) |
            (static_cast<uint32_t>(mem1_base[off + 1u]) << 16u) |
            (static_cast<uint32_t>(mem1_base[off + 2u]) << 8u)  |
            static_cast<uint32_t>(mem1_base[off + 3u]);
        const float cur_val = ieee754_u32_to_float(cur_bits);
        const bool plausible_aspect = std::isfinite(cur_val) && cur_val >= 1.0f && cur_val <= 4.0f;
        if (!force_overwrite && !plausible_aspect) {
            continue;
        }
        mem1_base[off + 0u] = static_cast<uint8_t>((new_bits >> 24u) & 0xFFu);
        mem1_base[off + 1u] = static_cast<uint8_t>((new_bits >> 16u) & 0xFFu);
        mem1_base[off + 2u] = static_cast<uint8_t>((new_bits >> 8u)  & 0xFFu);
        mem1_base[off + 3u] = static_cast<uint8_t>(new_bits & 0xFFu);
        res.patched_count += 1u;
        if (va == kGvfj08PerspAspectMainVa)  res.main_patched  = true;
        if (va == kGvfj08PerspAspectLightVa) res.light_patched = true;
    }
    return res;
}

inline Card1WidescreenPatchResult apply_card1_widescreen_aspect_patch_mem1(
    uint8_t* mem1_base,
    size_t mem1_size,
    const RuntimeConfig& cfg,
    const ngc::NgcGameAdapter* adapter = nullptr,
    bool force_overwrite = false
) noexcept {
    const float aspect = resolve_card1_widescreen_aspect(cfg);
    if (adapter && !adapter->widescreen.perspective_aspect_const_addrs.empty()) {
        return apply_card1_widescreen_aspect_patch_mem1(
            mem1_base, mem1_size, aspect, adapter->widescreen.perspective_aspect_const_addrs, force_overwrite);
    }
    return apply_card1_widescreen_aspect_patch_mem1(
        mem1_base, mem1_size, aspect, {kGvfj08PerspAspectMainVa, kGvfj08PerspAspectLightVa}, force_overwrite);
}

template <typename GuestMemoryT>
inline Card1WidescreenPatchResult apply_card1_widescreen_aspect_patch_memory(
    GuestMemoryT& mem,
    const RuntimeConfig& cfg,
    const ngc::NgcGameAdapter* adapter = nullptr,
    bool force_overwrite = false
) {
    const float aspect = resolve_card1_widescreen_aspect(cfg);
    const std::vector<uint32_t> default_addrs = {kGvfj08PerspAspectMainVa, kGvfj08PerspAspectLightVa};
    const std::vector<uint32_t>& addrs =
        (adapter && !adapter->widescreen.perspective_aspect_const_addrs.empty())
            ? adapter->widescreen.perspective_aspect_const_addrs
            : default_addrs;
    return apply_card1_widescreen_aspect_patch(
        aspect,
        [&](uint32_t va) -> uint32_t {
            return mem.is_valid_range(va, 4u) ? mem.read_u32(va) : 0u;
        },
        [&](uint32_t va, uint32_t val) {
            if (mem.is_valid_range(va, 4u)) {
                mem.write_u32(va, val);
            }
        },
        addrs,
        force_overwrite
    );
}

// Shared edge text clamping helper used by BOTH Vulkan 1.3 and D3D11 for exact parity
inline ClampedTextPlacement clamp_overlay_text_rect(
    float req_x,
    float req_y,
    float text_w,
    float text_h,
    float src_x,
    float src_y,
    float src_w,
    float src_h,
    float right_margin = 28.0f,
    float bottom_margin = 4.0f
) noexcept {
    ClampedTextPlacement out{};
    out.w = text_w;
    out.h = text_h;
    const float min_x = src_x + 4.0f;
    const float max_x = src_x + (std::max)(4.0f, src_w - text_w - right_margin);
    const float min_y = src_y + 4.0f;
    const float max_y = src_y + (std::max)(4.0f, src_h - text_h - bottom_margin);
    out.x = std::clamp(req_x, min_x, max_x);
    out.y = std::clamp(req_y, min_y, max_y);
    return out;
}

enum class VfxOrthoBatchKind : uint8_t {
    HudSafeZone2D             = 0u,
    SlowFilmMaskStrip         = 1u,
    FullscreenFadeOrTint      = 2u,
    MachAfterimageOrSpeedline = 3u,
    ZoomSpotlightMask         = 4u,
    CelOutlinePostPass        = 5u,
    DepthTestedWorldOverlay   = 6u
};

[[nodiscard]] constexpr bool is_vfx_postprocess_tex_format(uint32_t fmt) noexcept {
    // Exclude paletted/compressed 2D art cards (CI4/CI8/C14X2/CMPR); allow EFB copy & alpha-mask formats.
    return fmt == GX_TF_I4 || fmt == GX_TF_I8 || fmt == GX_TF_IA4 || fmt == GX_TF_IA8 ||
           fmt == GX_TF_RGB565 || fmt == GX_TF_RGB5A3 || fmt == GX_TF_RGBA8;
}

inline bool compute_ortho_batch_ndc_bounds(
    const GXDrawBatch& batch,
    const GXVertex* verts,
    size_t vert_count,
    const uint32_t* indices,
    size_t index_count,
    float src_x,
    float src_y,
    float src_w,
    float src_h,
    float& out_min_nx,
    float& out_max_nx,
    float& out_min_ny,
    float& out_max_ny
) noexcept {
    if (batch.proj_type != 1u || !verts || !indices || batch.index_count < 4u || batch.index_count > 96u) {
        return false;
    }
    if (static_cast<size_t>(batch.index_offset) + static_cast<size_t>(batch.index_count) > index_count) {
        return false;
    }
    float proj[4][4]{};
    std::memcpy(proj, batch.proj_mtx, sizeof(proj));
    if (std::fabs(proj[0][0] - 1.0f) < 1e-4f && std::fabs(proj[1][1] - 1.0f) < 1e-4f) {
        fill_ortho_rect(proj, src_x, src_y, src_w, src_h);
    }

    float min_nx =  1e9f;
    float max_nx = -1e9f;
    float min_ny =  1e9f;
    float max_ny = -1e9f;
    bool  any    = false;

    for (uint32_t i = 0u; i < batch.index_count; ++i) {
        const uint32_t vi = indices[static_cast<size_t>(batch.index_offset) + i];
        if (vi >= vert_count) {
            return false;
        }
        const float px = verts[vi].pos[0];
        const float py = verts[vi].pos[1];
        const float pz = verts[vi].pos[2];
        const float cx = proj[0][0] * px + proj[0][1] * py + proj[0][2] * pz + proj[0][3];
        const float cy = proj[1][0] * px + proj[1][1] * py + proj[1][2] * pz + proj[1][3];
        const float cw = proj[3][0] * px + proj[3][1] * py + proj[3][2] * pz + proj[3][3];
        const float inv_w = (std::fabs(cw) > 1e-6f) ? (1.0f / cw) : 1.0f;
        const float nx = cx * inv_w;
        const float ny = cy * inv_w;
        min_nx = (std::min)(min_nx, nx);
        max_nx = (std::max)(max_nx, nx);
        min_ny = (std::min)(min_ny, ny);
        max_ny = (std::max)(max_ny, ny);
        any = true;
    }
    if (!any) {
        return false;
    }
    out_min_nx = min_nx;
    out_max_nx = max_nx;
    out_min_ny = min_ny;
    out_max_ny = max_ny;
    return true;
}

inline bool ortho_batch_covers_full_clip_rect(
    const GXDrawBatch& batch,
    const GXVertex* verts,
    size_t vert_count,
    const uint32_t* indices,
    size_t index_count,
    float src_x,
    float src_y,
    float src_w,
    float src_h
) noexcept {
    float min_nx = 0.0f, max_nx = 0.0f, min_ny = 0.0f, max_ny = 0.0f;
    if (!compute_ortho_batch_ndc_bounds(
            batch, verts, vert_count, indices, index_count,
            src_x, src_y, src_w, src_h, min_nx, max_nx, min_ny, max_ny)) {
        return false;
    }
    return min_nx <= -0.95f && max_nx >= 0.95f && min_ny <= -0.95f && max_ny >= 0.95f;
}

// Detects GVFJ08 full-width VFX cinema letterbox bars & Slow film-sprocket strips
// (top/bottom horizontal strips spanning 0..512 in 512x448 ortho space) so film masks
// stay edge-to-edge in 16:9/21:9 without trapping sprockets inside a 4:3 pillarbox.
inline bool is_fullwidth_vfx_film_mask_quad(
    const GXDrawBatch& batch,
    const GXVertex* verts,
    size_t vert_count,
    const uint32_t* indices,
    size_t index_count,
    float src_x,
    float src_y,
    float src_w,
    float src_h
) noexcept {
    if (batch.has_stage1_tex || batch.index_count > 48u) {
        return false;
    }
    if (batch.has_texture) {
        // Textured Slow film-sprocket / film-grain top/bottom strips must be blended
        // non-paletted strip textures (repeating horizontally or narrow height <= 96px).
        const bool blended = (batch.blend_type != 0u || batch.blend_subtract);
        const bool strip_tex = is_vfx_postprocess_tex_format(batch.texture.format) &&
                               (batch.texture.wrap_s == 1u || batch.texture.height <= 96u);
        if (!blended || !strip_tex) {
            return false;
        }
    }
    float min_nx = 0.0f, max_nx = 0.0f, min_ny = 0.0f, max_ny = 0.0f;
    if (!compute_ortho_batch_ndc_bounds(
            batch, verts, vert_count, indices, index_count,
            src_x, src_y, src_w, src_h, min_nx, max_nx, min_ny, max_ny)) {
        return false;
    }
    const bool full_width = (min_nx <= -0.95f && max_nx >= 0.95f);
    if (!full_width) {
        return false;
    }
    const float span_y = max_ny - min_ny;
    const bool top_or_bottom_strip =
        (span_y > 0.02f && span_y <= 0.55f) && (max_ny >= 0.90f || min_ny <= -0.90f);
    return top_or_bottom_strip;
}

// Classifies an orthographic batch into HUD safe-zone (centered 4:3) vs full-width VFX
// post-processing (Slow film bars/sprockets, Mach Speed afterimage/speedlines, Zoom
// circular spotlight mask, and Cel-Shading outline/edge passes).
inline VfxOrthoBatchKind classify_ortho_vfx_batch(
    const GXDrawBatch& batch,
    const GXVertex* verts,
    size_t vert_count,
    const uint32_t* indices,
    size_t index_count,
    float src_x,
    float src_y,
    float src_w,
    float src_h
) noexcept {
    const VjV3OrthoPassVerdict v3_verdict = VjV3FilmGrainClassifier::classify_batch(
        batch, verts, vert_count, indices, index_count, src_x, src_y, src_w, src_h);
    return static_cast<VfxOrthoBatchKind>(v3_verdict.to_legacy_vfx_kind_u8());
}

inline bool is_fullscreen_ortho_effect_quad(
    const GXDrawBatch& batch,
    const GXVertex* verts,
    size_t vert_count,
    const uint32_t* indices,
    size_t index_count,
    float src_x,
    float src_y,
    float src_w,
    float src_h
) noexcept {
    const VfxOrthoBatchKind k = classify_ortho_vfx_batch(
        batch, verts, vert_count, indices, index_count, src_x, src_y, src_w, src_h);
    return k != VfxOrthoBatchKind::HudSafeZone2D && k != VfxOrthoBatchKind::DepthTestedWorldOverlay;
}

inline bool should_ortho_batch_fill_efb(
    const GXDrawBatch& batch,
    const GXVertex* verts,
    size_t vert_count,
    const uint32_t* indices,
    size_t index_count,
    float src_x,
    float src_y,
    float src_w,
    float src_h
) noexcept {
    const VfxOrthoBatchKind k = classify_ortho_vfx_batch(
        batch, verts, vert_count, indices, index_count, src_x, src_y, src_w, src_h);
    return k != VfxOrthoBatchKind::HudSafeZone2D;
}

// Paletted alpha-cutout film borders are drawn as consecutive tiles on both edges.
inline std::pair<size_t, size_t> find_paired_film_strip_batches(
    const GXFrameData& frame, size_t vertex_count, size_t index_count,
    float src_x, float src_y, float src_w, float src_h) noexcept {
    struct Strip {
        float left = 0.0f;
        float right = 0.0f;
        float height = 0.0f;
        size_t count = 0u;
    };
    Strip strips[2]{};
    size_t start = 0u;
    uint16_t texture_w = 0u;
    uint16_t texture_h = 0u;
    const auto is_complete = [&] {
        return strips[0].count >= 2u && strips[1].count >= 2u &&
               strips[0].left <= -0.95f && strips[1].left <= -0.95f &&
               strips[0].right >= 0.95f && strips[1].right >= 0.95f &&
               std::fabs(strips[0].height - strips[1].height) <= 0.04f;
    };

    for (size_t i = 0u; i < frame.draw_batches.size(); ++i) {
        const auto& batch = frame.draw_batches[i];
        VjV3NdcBounds bounds{};
        if (batch.proj_type == 1u && batch.index_count == 6u && batch.has_texture && !batch.has_stage1_tex &&
            batch.blend_type == 0u && !batch.blend_subtract && !batch.alpha_compare.is_always_pass() &&
            !batch.alpha_compare.is_always_fail() && batch.color_update &&
            (batch.texture.format == GX_TF_C4 || batch.texture.format == GX_TF_C8) &&
            batch.texture.height > 0u && batch.texture.width >= 3u * batch.texture.height) {
            bounds = VjV3FilmGrainClassifier::compute_ortho_bounds(
                batch, frame.vertices.data(), vertex_count, frame.indices.data(), index_count,
                src_x, src_y, src_w, src_h, 6u);
        }
        const bool touches_top = bounds.max_ny >= 0.95f;
        const bool touches_bottom = bounds.min_ny <= -0.95f;
        const bool tile = bounds.valid && (touches_top != touches_bottom) &&
                          bounds.span_y() >= 0.02f && bounds.span_y() <= 0.35f &&
                          bounds.span_x() >= 0.4f && bounds.span_x() <= 1.5f &&
                          bounds.span_u() >= 0.75f;
        const size_t edge = touches_top ? 0u : 1u;
        const auto& previous = strips[edge];
        const bool continues = tile && batch.texture.width == texture_w && batch.texture.height == texture_h &&
                               (previous.count == 0u || (bounds.min_nx <= previous.right + 0.04f &&
                                                        bounds.max_nx >= previous.left - 0.04f &&
                                                        std::fabs(bounds.span_y() - previous.height) <= 0.04f));
        if (!continues) {
            if (is_complete()) return {start, i};
            strips[0] = strips[1] = {};
            if (!tile) continue;
            start = i;
            texture_w = batch.texture.width;
            texture_h = batch.texture.height;
        }
        auto& strip = strips[edge];
        strip.left = strip.count ? (std::min)(strip.left, bounds.min_nx) : bounds.min_nx;
        strip.right = strip.count ? (std::max)(strip.right, bounds.max_nx) : bounds.max_nx;
        strip.height = bounds.span_y();
        ++strip.count;
    }
    return is_complete() ? std::pair{start, frame.draw_batches.size()} : std::pair<size_t, size_t>{};
}

inline HostViewportRect compute_2d_ortho_efb_bounds(
    uint32_t efb_width,
    uint32_t efb_height,
    bool full_efb_width
) noexcept {
    const float ew = static_cast<float>((std::max)(1u, efb_width));
    const float eh = static_cast<float>((std::max)(1u, efb_height));
    if (full_efb_width) {
        return {0.0f, 0.0f, ew, eh};
    }
    const float efb_aspect = ew / eh;
    if (efb_aspect > kBase43AspectRatio + 0.01f) {
        const float ui_w = (std::min)(ew, eh * kBase43AspectRatio);
        const float ui_x = (ew - ui_w) * 0.5f;
        return {ui_x, 0.0f, ui_w, eh};
    }
    if (efb_aspect < kBase43AspectRatio - 0.01f) {
        const float ui_h = (std::min)(eh, ew / kBase43AspectRatio);
        const float ui_y = (eh - ui_h) * 0.5f;
        return {0.0f, ui_y, ew, ui_h};
    }
    return {0.0f, 0.0f, ew, eh};
}

// Computes centered EFB destination rect for an arbitrary GameCube XFB frame (e.g. 640x480, 640x448, 320x240)
// without aspect distortion. When display_as_43 is true, fits standard GameCube 4:3 CRT/480p aspect inside EFB.
inline HostViewportRect compute_xfb_efb_rect(
    uint32_t efb_width,
    uint32_t efb_height,
    uint32_t xfb_width,
    uint32_t xfb_height,
    bool display_as_43 = true
) noexcept {
    const float ew = static_cast<float>((std::max)(1u, efb_width));
    const float eh = static_cast<float>((std::max)(1u, efb_height));
    const float target_aspect = display_as_43
        ? kBase43AspectRatio
        : (static_cast<float>((std::max)(1u, xfb_width)) / static_cast<float>((std::max)(1u, xfb_height)));
    const float efb_aspect = ew / eh;
    if (efb_aspect > target_aspect + 0.01f) {
        const float w = (std::min)(ew, eh * target_aspect);
        return {(ew - w) * 0.5f, 0.0f, w, eh};
    }
    if (efb_aspect < target_aspect - 0.01f) {
        const float h = (std::min)(eh, ew / target_aspect);
        return {0.0f, (eh - h) * 0.5f, ew, h};
    }
    return {0.0f, 0.0f, ew, eh};
}

// Converts GameCube MEM1 big-endian 4:2:2 XFB (Y0 U Y1 V, BT.601 studio swing) into linear RGBA8
// with explicit odd-width write-past-end guard and integer-overflow bounds protection.
inline bool convert_gc_xfb_yuy2_to_rgba8(
    const uint8_t* yuy2_be,
    size_t src_byte_len,
    uint32_t width,
    uint32_t height,
    std::vector<uint8_t>& out_rgba8,
    uint32_t src_stride_bytes = 0u
) {
    if (!yuy2_be || width == 0u || height == 0u || width > 16384u || height > 16384u) {
        return false;
    }
    const uint64_t min_stride_u64 = (static_cast<uint64_t>(width) + 1ull) & ~1ull;
    const uint64_t min_stride_bytes = min_stride_u64 * 2ull;
    if (min_stride_bytes == 0ull || min_stride_bytes > 0xFFFFFFFFull) {
        return false;
    }
    const uint32_t min_stride = static_cast<uint32_t>(min_stride_bytes);
    const uint32_t stride     = (src_stride_bytes >= min_stride) ? src_stride_bytes : min_stride;
    const uint64_t need_bytes = static_cast<uint64_t>(stride) * static_cast<uint64_t>(height);
    if (need_bytes > static_cast<uint64_t>(src_byte_len)) {
        return false;
    }

    out_rgba8.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    auto clamp_u8 = [](int v) noexcept -> uint8_t {
        return static_cast<uint8_t>((v < 0) ? 0 : ((v > 255) ? 255 : v));
    };

    for (uint32_t y = 0u; y < height; ++y) {
        const uint8_t* srow = yuy2_be + static_cast<size_t>(y) * static_cast<size_t>(stride);
        uint8_t*       drow = out_rgba8.data() + static_cast<size_t>(y) * static_cast<size_t>(width) * 4u;
        for (uint32_t x = 0u; x < width; x += 2u) {
            const size_t pair_off = static_cast<size_t>(x) * 2u;
            if (pair_off + 3u >= static_cast<size_t>(stride)) {
                break;
            }
            const uint8_t* pair = srow + pair_off;
            const int y0 = static_cast<int>(pair[0]) - 16;
            const int u  = static_cast<int>(pair[1]) - 128;
            const int y1 = static_cast<int>(pair[2]) - 16;
            const int v  = static_cast<int>(pair[3]) - 128;

            const int r_off = 409 * v + 128;
            const int g_off = -100 * u - 208 * v + 128;
            const int b_off = 516 * u + 128;

            const int c0 = 298 * y0;
            drow[static_cast<size_t>(x) * 4u + 0u] = clamp_u8((c0 + r_off) >> 8);
            drow[static_cast<size_t>(x) * 4u + 1u] = clamp_u8((c0 + g_off) >> 8);
            drow[static_cast<size_t>(x) * 4u + 2u] = clamp_u8((c0 + b_off) >> 8);
            drow[static_cast<size_t>(x) * 4u + 3u] = 255u;

            if (x + 1u < width) {
                const int c1 = 298 * y1;
                drow[static_cast<size_t>(x + 1u) * 4u + 0u] = clamp_u8((c1 + r_off) >> 8);
                drow[static_cast<size_t>(x + 1u) * 4u + 1u] = clamp_u8((c1 + g_off) >> 8);
                drow[static_cast<size_t>(x + 1u) * 4u + 2u] = clamp_u8((c1 + b_off) >> 8);
                drow[static_cast<size_t>(x + 1u) * 4u + 3u] = 255u;
            }
        }
    }
    return true;
}

// Zero-dependency uncompressed 24-bit RGB PNG writer (RFC 2083 + RFC 1950 zlib stored blocks)
inline bool write_png24_from_rgba8(
    const std::string& path,
    uint32_t width,
    uint32_t height,
    const uint8_t* pixels,
    size_t row_pitch_bytes,
    bool bgra_input = false
) {
    if (!pixels || width == 0u || height == 0u || row_pitch_bytes < static_cast<size_t>(width) * 4u) {
        return false;
    }

    auto crc32_calc = [](const uint8_t* data, size_t len) noexcept -> uint32_t {
        uint32_t crc = 0xFFFFFFFFu;
        for (size_t i = 0u; i < len; ++i) {
            crc ^= data[i];
            for (int b = 0; b < 8; ++b) {
                crc = (crc & 1u) ? ((crc >> 1u) ^ 0xEDB88320u) : (crc >> 1u);
            }
        }
        return crc ^ 0xFFFFFFFFu;
    };

    auto push_be32 = [](std::vector<uint8_t>& buf, uint32_t v) {
        buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 8u)  & 0xFFu));
        buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    };

    auto write_chunk = [&](std::vector<uint8_t>& out, const char type[4], const uint8_t* payload, size_t len) {
        push_be32(out, static_cast<uint32_t>(len));
        const size_t crc_start = out.size();
        out.push_back(static_cast<uint8_t>(type[0]));
        out.push_back(static_cast<uint8_t>(type[1]));
        out.push_back(static_cast<uint8_t>(type[2]));
        out.push_back(static_cast<uint8_t>(type[3]));
        if (len > 0u && payload) {
            out.insert(out.end(), payload, payload + len);
        }
        const uint32_t crc = crc32_calc(out.data() + crc_start, 4u + len);
        push_be32(out, crc);
    };

    const size_t scanline_bytes = 1u + static_cast<size_t>(width) * 3u;
    std::vector<uint8_t> raw;
    raw.reserve(scanline_bytes * static_cast<size_t>(height));
    uint32_t adler_s1 = 1u;
    uint32_t adler_s2 = 0u;
    auto adler_step = [&](uint8_t byte) noexcept {
        adler_s1 += byte;
        if (adler_s1 >= 65521u) adler_s1 -= 65521u;
        adler_s2 += adler_s1;
        if (adler_s2 >= 65521u) adler_s2 -= 65521u;
    };

    for (uint32_t y = 0u; y < height; ++y) {
        raw.push_back(0u); // Filter type 0 (None)
        adler_step(0u);
        const uint8_t* src_row = pixels + static_cast<size_t>(y) * row_pitch_bytes;
        for (uint32_t x = 0u; x < width; ++x) {
            const uint8_t r = bgra_input ? src_row[x * 4u + 2u] : src_row[x * 4u + 0u];
            const uint8_t g = src_row[x * 4u + 1u];
            const uint8_t b = bgra_input ? src_row[x * 4u + 0u] : src_row[x * 4u + 2u];
            raw.push_back(r); adler_step(r);
            raw.push_back(g); adler_step(g);
            raw.push_back(b); adler_step(b);
        }
    }

    // Wrap raw scanlines in RFC 1950 zlib stream with 65535-byte stored (uncompressed) DEFLATE blocks
    std::vector<uint8_t> zlib_data;
    zlib_data.reserve(raw.size() + (raw.size() / 65535u + 1u) * 5u + 6u);
    zlib_data.push_back(0x78u); // CMF: Deflate, 32K window
    zlib_data.push_back(0x01u); // FLG: FCHECK valid for 0x7801 (0x7801 % 31 == 0)
    size_t offset = 0u;
    while (offset < raw.size()) {
        const size_t chunk = (std::min)(static_cast<size_t>(65535u), raw.size() - offset);
        const bool is_final = (offset + chunk >= raw.size());
        const uint16_t len16  = static_cast<uint16_t>(chunk);
        const uint16_t nlen16 = static_cast<uint16_t>(~len16);
        zlib_data.push_back(is_final ? 0x01u : 0x00u);
        zlib_data.push_back(static_cast<uint8_t>(len16 & 0xFFu));
        zlib_data.push_back(static_cast<uint8_t>((len16 >> 8u) & 0xFFu));
        zlib_data.push_back(static_cast<uint8_t>(nlen16 & 0xFFu));
        zlib_data.push_back(static_cast<uint8_t>((nlen16 >> 8u) & 0xFFu));
        zlib_data.insert(zlib_data.end(), raw.data() + offset, raw.data() + offset + chunk);
        offset += chunk;
    }
    push_be32(zlib_data, (adler_s2 << 16u) | adler_s1);

    std::vector<uint8_t> png;
    png.reserve(zlib_data.size() + 64u);
    static constexpr uint8_t kPngSig[8] = {137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u};
    png.insert(png.end(), kPngSig, kPngSig + 8);

    std::vector<uint8_t> ihdr;
    ihdr.reserve(13u);
    push_be32(ihdr, width);
    push_be32(ihdr, height);
    ihdr.push_back(8u); // bit depth
    ihdr.push_back(2u); // color type: Truecolor RGB
    ihdr.push_back(0u); // compression
    ihdr.push_back(0u); // filter
    ihdr.push_back(0u); // interlace
    write_chunk(png, "IHDR", ihdr.data(), ihdr.size());
    write_chunk(png, "IDAT", zlib_data.data(), zlib_data.size());
    write_chunk(png, "IEND", nullptr, 0u);

    std::error_code ec;
    std::filesystem::path fpath(path);
    if (fpath.has_parent_path()) {
        std::filesystem::create_directories(fpath.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return static_cast<bool>(out);
}

inline uint64_t compute_texture_cache_key(const GXBoundTexture& tex, const GXTlutSlot& tlut) noexcept {
    uint64_t h = 14695981039346656037ULL;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
    };
    mix(tex.data_vaddr);
    mix((static_cast<uint64_t>(tex.width) << 32u) | tex.height);
    mix(tex.format);
    mix(tex.content_hash);
    mix(tlut.data_vaddr);
    mix(tlut.content_hash);
    mix((static_cast<uint64_t>(tlut.format) << 16u) | tlut.num_entries);
    return h;
}

inline std::vector<uint8_t> build_xfb_test_pattern_rgba8(uint32_t width, uint32_t height, uint32_t frame_idx = 0u) {
    std::vector<uint8_t> rgba(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u, 255u);
    for (uint32_t y = 0u; y < height; ++y) {
        const bool film_sprocket = (y < 28u || y >= height - 28u);
        for (uint32_t x = 0u; x < width; ++x) {
            const size_t idx = (static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4u;
            if (film_sprocket) {
                const bool hole = ((x + frame_idx * 4u) % 40u) >= 12u && ((x + frame_idx * 4u) % 40u) < 28u &&
                                  ((y >= 6u && y < 22u) || (y >= height - 22u && y < height - 6u));
                rgba[idx + 0u] = hole ? 245u : 18u;
                rgba[idx + 1u] = hole ? 235u : 18u;
                rgba[idx + 2u] = hole ? 210u : 22u;
                rgba[idx + 3u] = 255u;
            } else {
                const uint32_t band = (x * 6u) / (std::max)(1u, width);
                uint8_t r = 24u, g = 28u, b = 42u;
                switch (band) {
                    case 0u: r = 230u; g = 33u;  b = 23u;  break; // Hero Red
                    case 1u: r = 255u; g = 210u; b = 30u;  break; // VFX Gold
                    case 2u: r = 255u; g = 250u; b = 240u; break; // Comic Paper
                    case 3u: r = 56u;  g = 198u; b = 244u; break; // Cel Cyan
                    case 4u: r = 245u; g = 118u; b = 28u;  break; // Mach Orange
                    default: r = 28u;  g = 32u;  b = 54u;  break; // Deep Ink Blue
                }
                rgba[idx + 0u] = r;
                rgba[idx + 1u] = g;
                rgba[idx + 2u] = b;
                rgba[idx + 3u] = 255u;
            }
        }
    }
    return rgba;
}

inline bool write_bmp24_from_rgba8(
    const std::string& path,
    uint32_t width,
    uint32_t height,
    const uint8_t* pixels,
    size_t row_pitch_bytes,
    bool bgra_input = false
) {
    if (!pixels || width == 0u || height == 0u || row_pitch_bytes < static_cast<size_t>(width) * 4u) {
        return false;
    }
    const uint32_t row_stride = (width * 3u + 3u) & ~3u;
    const uint32_t img_bytes  = row_stride * height;
    const uint32_t off_bits   = 54u;
    const uint32_t file_size  = off_bits + img_bytes;

    std::error_code ec;
    std::filesystem::path fpath(path);
    if (fpath.has_parent_path()) {
        std::filesystem::create_directories(fpath.parent_path(), ec);
    }
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return false;
    }

    uint8_t hdr[54]{};
    auto put_u16 = [&](size_t off, uint16_t v) {
        hdr[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
        hdr[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    };
    auto put_u32 = [&](size_t off, uint32_t v) {
        hdr[off + 0u] = static_cast<uint8_t>(v & 0xFFu);
        hdr[off + 1u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
        hdr[off + 2u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
        hdr[off + 3u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    };
    put_u16(0u,  0x4D42u); // 'BM'
    put_u32(2u,  file_size);
    put_u32(10u, off_bits);
    put_u32(14u, 40u);
    put_u32(18u, width);
    put_u32(22u, height); // bottom-up
    put_u16(26u, 1u);
    put_u16(28u, 24u);
    put_u32(34u, img_bytes);
    out.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));

    std::vector<uint8_t> row(row_stride, 0u);
    for (int32_t y = static_cast<int32_t>(height) - 1; y >= 0; --y) {
        const uint8_t* src_row = pixels + static_cast<size_t>(y) * row_pitch_bytes;
        for (uint32_t x = 0u; x < width; ++x) {
            const uint8_t c0 = src_row[x * 4u + 0u];
            const uint8_t c1 = src_row[x * 4u + 1u];
            const uint8_t c2 = src_row[x * 4u + 2u];
            if (bgra_input) {
                row[x * 3u + 0u] = c0;
                row[x * 3u + 1u] = c1;
                row[x * 3u + 2u] = c2;
            } else {
                row[x * 3u + 0u] = c2;
                row[x * 3u + 1u] = c1;
                row[x * 3u + 2u] = c0;
            }
        }
        out.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row_stride));
    }
    return static_cast<bool>(out);
}

} // namespace vj
