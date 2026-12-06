#include "decompiled/vj_lift_game_camera_widescreen.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kPiFloat      = 3.14159265358979323846f;
constexpr float kMinAspect    = 0.5f;
constexpr float kMaxAspect    = 4.0f;
constexpr float kMinFovyDeg   = 5.0f;
constexpr float kMaxFovyDeg   = 150.0f;
constexpr uint32_t kMaxGlyphSlots = 16u;

[[nodiscard]] float sanitize_aspect(float raw) noexcept {
    if (!std::isfinite(raw) || raw <= 0.0f) {
        return camera_widescreen_anchors::kDefaultAspect4x3;
    }
    return std::clamp<float>(raw, kMinAspect, kMaxAspect);
}

[[nodiscard]] float sanitize_fovy(float raw, float fallback) noexcept {
    if (!std::isfinite(raw) || raw < kMinFovyDeg || raw > kMaxFovyDeg) {
        return std::clamp<float>(fallback, kMinFovyDeg, kMaxFovyDeg);
    }
    return raw;
}

int32_t trampoline_primary_3d_perspective(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept {
    auto* ctx = static_cast<LiftCameraDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    // arg0 = optional out_mtx_va, arg1 = optional fovy_deg * 1000 fixed-point (0 = use g_sys+0x1B8C)
    const float fovy_override = (arg1 != 0u) ? (static_cast<float>(arg1) / 1000.0f) : 0.0f;
    return ctx->lifter->lift_primary_3d_perspective(*ctx->memory, fovy_override, arg0) ? 0 : -2;
}

int32_t trampoline_light_texture_perspective(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftCameraDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_light_texture_perspective(*ctx->memory, arg0) ? 0 : -2;
}

int32_t trampoline_font_2d_ortho_setup(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftCameraDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_font_2d_ortho_setup(*ctx->memory, arg0) ? 0 : -2;
}

int32_t trampoline_font_glyph_extract(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftCameraDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    LiftFontGlyphMetrics metrics{};
    return ctx->lifter->lift_font_glyph_extract(*ctx->memory, arg0, metrics) ? 0 : -2;
}

int32_t trampoline_font_tex_vtx_setup(void* user_ctx, uint32_t arg0, uint32_t arg1) noexcept {
    auto* ctx = static_cast<LiftCameraDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_font_tex_and_vtx_setup(*ctx->memory, arg0, arg1) ? 0 : -2;
}

} // namespace

VjLiftGameCameraWidescreen::VjLiftGameCameraWidescreen(const LiftCameraWidescreenConfig& cfg) noexcept
    : cfg_(cfg),
      last_3d_proj_(BeMtx44::identity()),
      last_light_proj_(BeMtx34::identity()),
      last_font_ortho_(BeMtx44::identity()),
      last_font_tex_mtx_(BeMtx34::identity()) {}

void VjLiftGameCameraWidescreen::configure(const LiftCameraWidescreenConfig& cfg) noexcept {
    cfg_ = cfg;
}

void VjLiftGameCameraWidescreen::set_aspect_preset(GxAspectPreset preset, float custom_aspect) noexcept {
    cfg_.aspect_preset = preset;
    if (preset == GxAspectPreset::Custom) {
        cfg_.custom_aspect = sanitize_aspect(custom_aspect);
    }
}

void VjLiftGameCameraWidescreen::reset_stats() noexcept {
    stats_ = LiftCameraWidescreenStats{};
}

float VjLiftGameCameraWidescreen::target_aspect() const noexcept {
    switch (cfg_.aspect_preset) {
        case GxAspectPreset::Native4x3:
            return kGxBaseAspect4x3;
        case GxAspectPreset::Widescreen16x9:
            return kGxAspect16x9;
        case GxAspectPreset::Ultrawide21x9:
            return kGxAspect21x9;
        case GxAspectPreset::Custom:
            return sanitize_aspect(cfg_.custom_aspect);
        default:
            return kGxBaseAspect4x3;
    }
}

bool VjLiftGameCameraWidescreen::seed_verified_rodata_constants(
    vj::runtime::Memory& mem,
    bool apply_target_aspect
) {
    using namespace camera_widescreen_anchors;
    const float active_3d_aspect = (apply_target_aspect && cfg_.enable_widescreen_3d)
        ? target_aspect()
        : kDefaultAspect4x3;
    const float active_light_aspect = (apply_target_aspect && cfg_.enable_widescreen_3d && cfg_.widen_light_perspective)
        ? target_aspect()
        : kDefaultAspect4x3;

    bool ok = true;
    ok = mem.write_f32(kAddrPerspAspectMain, active_3d_aspect) && ok;
    ok = mem.write_f32(kAddrPerspZNear, kDefaultPerspZNear) && ok;
    ok = mem.write_f32(kAddrPerspZFar, kDefaultPerspZFar) && ok;

    ok = mem.write_f32(kAddrLightScaleS, kDefaultLightScaleS) && ok;
    ok = mem.write_f32(kAddrLightAspect, active_light_aspect) && ok;
    ok = mem.write_f32(kAddrLightScaleT, kDefaultLightScaleT) && ok;

    ok = mem.write_f32(kAddrFontOrthoTopLeft, kDefaultFontZNear) && ok;
    ok = mem.write_f32(kAddrFontOrthoBottom, cfg_.font_logical_height) && ok;
    ok = mem.write_f32(kAddrFontOrthoRight, cfg_.font_logical_width) && ok;
    ok = mem.write_f32(kAddrFontOrthoZFar, kDefaultFontZFar) && ok;
    ok = mem.write_f32(kAddrFontTexMtxScale, kDefaultFontTexScale) && ok;
    ok = mem.write_f32(kAddrFontTexMtxScaleZ, 1.0f) && ok;
    ok = mem.write_f32(kAddrFontGlyphHalfAdv, 0.5f) && ok;

    if (ok) {
        stats_.aspect_const_writes += 2ull;
    }
    return ok;
}

bool VjLiftGameCameraWidescreen::sync_aspect_constants_to_mem1(vj::runtime::Memory& mem) {
    using namespace camera_widescreen_anchors;
    const float main_aspect = cfg_.enable_widescreen_3d ? target_aspect() : kDefaultAspect4x3;
    const float light_aspect = (cfg_.enable_widescreen_3d && cfg_.widen_light_perspective)
        ? target_aspect()
        : kDefaultAspect4x3;

    const bool ok_main  = mem.write_f32(kAddrPerspAspectMain, main_aspect);
    const bool ok_light = mem.write_f32(kAddrLightAspect, light_aspect);
    if (ok_main && ok_light) {
        stats_.aspect_const_writes += 2ull;
        return true;
    }
    return false;
}

BeMtx44 VjLiftGameCameraWidescreen::build_dolphin_perspective(
    float fovy_deg,
    float aspect,
    float z_near,
    float z_far
) noexcept {
    BeMtx44 out{};
    const float safe_fovy   = sanitize_fovy(fovy_deg, 45.0f);
    const float safe_aspect = sanitize_aspect(aspect);
    const float safe_near   = (std::isfinite(z_near) && z_near > 0.0f) ? z_near : 1.0f;
    const float safe_far    = (std::isfinite(z_far) && z_far > safe_near) ? z_far : (safe_near + 1000.0f);

    const float half_rad = (safe_fovy * 0.5f) * (kPiFloat / 180.0f);
    const float cot      = 1.0f / std::tan(half_rad);
    const float inv_span = 1.0f / (safe_far - safe_near);

    out.m[0][0] = cot / safe_aspect;
    out.m[1][1] = cot;
    out.m[2][2] = -safe_near * inv_span;
    out.m[2][3] = -(safe_far * safe_near) * inv_span;
    out.m[3][2] = -1.0f;
    return out;
}

BeMtx34 VjLiftGameCameraWidescreen::build_dolphin_light_perspective(
    float fovy_deg,
    float aspect,
    float scale_s,
    float scale_t,
    float trans_s,
    float trans_t
) noexcept {
    BeMtx34 out{};
    const float safe_fovy   = sanitize_fovy(fovy_deg, 45.0f);
    const float safe_aspect = sanitize_aspect(aspect);
    const float half_rad    = (safe_fovy * 0.5f) * (kPiFloat / 180.0f);
    const float cot         = 1.0f / std::tan(half_rad);

    out.m[0][0] = (cot / safe_aspect) * scale_s;
    out.m[0][2] = -trans_s;
    out.m[1][1] = cot * scale_t;
    out.m[1][2] = -trans_t;
    out.m[2][2] = -1.0f;
    return out;
}

BeMtx44 VjLiftGameCameraWidescreen::build_dolphin_ortho(
    float top_y,
    float bottom_y,
    float left_x,
    float right_x,
    float z_near,
    float z_far
) noexcept {
    BeMtx44 out{};
    const float dx = right_x - left_x;
    const float dy = top_y - bottom_y;
    const float dz = z_far - z_near;

    if (std::fabs(dx) < 1e-6f || std::fabs(dy) < 1e-6f || std::fabs(dz) < 1e-6f) {
        return BeMtx44::identity();
    }

    out.m[0][0] = 2.0f / dx;
    out.m[0][3] = -(right_x + left_x) / dx;
    out.m[1][1] = 2.0f / dy;
    out.m[1][3] = -(top_y + bottom_y) / dy;
    out.m[2][2] = -1.0f / dz;
    out.m[2][3] = -z_far / dz;
    out.m[3][3] = 1.0f;
    return out;
}

LiftFontOrthoBounds VjLiftGameCameraWidescreen::compute_font_ortho_bounds() const noexcept {
    using namespace camera_widescreen_anchors;
    LiftFontOrthoBounds b{};
    const float logical_w = (cfg_.font_logical_width > 1.0f) ? cfg_.font_logical_width : kDefaultFontLogicalW;
    const float logical_h = (cfg_.font_logical_height > 1.0f) ? cfg_.font_logical_height : kDefaultFontLogicalH;

    b.top_y    = 0.0f;
    b.bottom_y = logical_h;
    b.z_near   = kDefaultFontZNear;
    b.z_far    = kDefaultFontZFar;

    const float tgt = target_aspect();
    if (!cfg_.center_2d_font_ortho || tgt <= kDefaultAspect4x3 + 1e-4f) {
        b.left_x         = 0.0f;
        b.right_x        = logical_w;
        b.safe_ndc_left  = -1.0f;
        b.safe_ndc_right = 1.0f;
        return b;
    }

    const float ratio      = tgt / kDefaultAspect4x3;
    const float half_base  = logical_w * 0.5f;
    const float half_wide  = half_base * ratio;
    b.left_x               = half_base - half_wide;
    b.right_x              = half_base + half_wide;
    const float inv_ratio  = 1.0f / ratio;
    b.safe_ndc_left        = -inv_ratio;
    b.safe_ndc_right       = inv_ratio;
    return b;
}

bool VjLiftGameCameraWidescreen::lift_primary_3d_perspective(
    vj::runtime::Memory& mem,
    float fovy_override_deg,
    uint32_t out_mtx_va
) {
    using namespace camera_widescreen_anchors;
    if (!sync_aspect_constants_to_mem1(mem)) {
        return false;
    }

    GSysView gsys = GSysView::resolve_from_globals(mem);
    float fovy_deg = cfg_.default_fovy_deg;
    if (fovy_override_deg > 0.0f && std::isfinite(fovy_override_deg)) {
        fovy_deg = sanitize_fovy(fovy_override_deg, cfg_.default_fovy_deg);
        if (gsys.is_valid()) {
            (void)gsys.set_camera_fovy_deg(fovy_deg);
        }
    } else if (gsys.is_valid()) {
        const float stored_fovy = gsys.camera_fovy_deg();
        fovy_deg = sanitize_fovy(stored_fovy, cfg_.default_fovy_deg);
        if (!(stored_fovy >= kMinFovyDeg && stored_fovy <= kMaxFovyDeg)) {
            (void)gsys.set_camera_fovy_deg(fovy_deg);
        }
    }

    const float aspect = sanitize_aspect(mem.read_f32(kAddrPerspAspectMain));
    float z_near = mem.read_f32(kAddrPerspZNear);
    float z_far  = mem.read_f32(kAddrPerspZFar);
    if (!std::isfinite(z_near) || z_near <= 0.0f) {
        z_near = kDefaultPerspZNear;
    }
    if (!std::isfinite(z_far) || z_far <= z_near) {
        z_far = kDefaultPerspZFar;
    }

    const BeMtx44 proj = build_dolphin_perspective(fovy_deg, aspect, z_near, z_far);
    last_3d_proj_ = proj;

    bool ok = true;
    if (gsys.is_valid()) {
        ok = gsys.write_cached_3d_proj_mtx(proj) && ok;
    }
    if (out_mtx_va != 0u) {
        ok = proj.write_to(mem, out_mtx_va) && ok;
    }

    if (ok) {
        ++stats_.persp_3d_calls;
    }
    return ok;
}

bool VjLiftGameCameraWidescreen::lift_light_texture_perspective(
    vj::runtime::Memory& mem,
    uint32_t out_mtx_va
) {
    using namespace camera_widescreen_anchors;
    if (!sync_aspect_constants_to_mem1(mem)) {
        return false;
    }

    GSysView gsys = GSysView::resolve_from_globals(mem);
    float fovy_deg = cfg_.default_fovy_deg;
    if (gsys.is_valid()) {
        fovy_deg = sanitize_fovy(gsys.camera_fovy_deg(), cfg_.default_fovy_deg);
    }

    const float aspect = sanitize_aspect(mem.read_f32(kAddrLightAspect));
    float scale_s = mem.read_f32(kAddrLightScaleS);
    float scale_t = mem.read_f32(kAddrLightScaleT);
    if (!std::isfinite(scale_s) || std::fabs(scale_s) < 1e-6f) {
        scale_s = kDefaultLightScaleS;
    }
    if (!std::isfinite(scale_t) || std::fabs(scale_t) < 1e-6f) {
        scale_t = kDefaultLightScaleT;
    }

    const BeMtx34 light_mtx = build_dolphin_light_perspective(fovy_deg, aspect, scale_s, scale_t);
    last_light_proj_ = light_mtx;

    bool ok = true;
    if (out_mtx_va != 0u) {
        ok = light_mtx.write_to(mem, out_mtx_va);
    }
    if (ok) {
        ++stats_.light_persp_calls;
    }
    return ok;
}

bool VjLiftGameCameraWidescreen::lift_font_2d_ortho_setup(
    vj::runtime::Memory& mem,
    uint32_t out_mtx_va
) {
    using namespace camera_widescreen_anchors;
    const LiftFontOrthoBounds b = compute_font_ortho_bounds();

    // Also inspect MEM1 z_far/bottom if seeded; keep centered horizontal bounds invariant.
    float mem_z_far = mem.read_f32(kAddrFontOrthoZFar);
    if (!std::isfinite(mem_z_far) || std::fabs(mem_z_far - b.z_near) < 1e-3f) {
        mem_z_far = b.z_far;
    }

    const BeMtx44 ortho = build_dolphin_ortho(
        b.top_y,
        b.bottom_y,
        b.left_x,
        b.right_x,
        b.z_near,
        mem_z_far
    );
    last_font_ortho_ = ortho;

    bool ok = true;
    if (out_mtx_va != 0u) {
        ok = ortho.write_to(mem, out_mtx_va);
    }
    if (ok) {
        ++stats_.font_ortho_calls;
    }
    return ok;
}

bool VjLiftGameCameraWidescreen::lift_font_glyph_extract(
    vj::runtime::Memory& mem,
    uint32_t glyph_index,
    LiftFontGlyphMetrics& out_metrics
) {
    using namespace camera_widescreen_anchors;
    const uint32_t slot = glyph_index % kMaxGlyphSlots;
    const uint32_t ptr_va   = kAddrProgGlyphPtrTable + (slot * 4u);
    const uint32_t width_va = kAddrProgGlyphWidthTable + (slot * 4u);

    const uint32_t glyph_ptr = mem.read_u32(ptr_va);
    const uint32_t raw_width = mem.read_u32(width_va);
    float half_adv = mem.read_f32(kAddrFontGlyphHalfAdv);
    if (!std::isfinite(half_adv) || half_adv <= 0.0f) {
        half_adv = 0.5f;
    }

    const uint32_t logical_w = (raw_width > 0u && raw_width <= 64u) ? raw_width : kFontQuadWidthPx;
    out_metrics.glyph_index       = glyph_index;
    out_metrics.glyph_ptr_va      = glyph_ptr;
    out_metrics.logical_width_px  = logical_w;
    out_metrics.logical_height_px = kFontQuadHeightPx;
    out_metrics.advance_x_px      = static_cast<float>(logical_w) * (2.0f * half_adv);
    out_metrics.tex_scale_xy      = kDefaultFontTexScale;
    out_metrics.tex_scale_z       = 1.0f;
    out_metrics.s16_tex_u_max     = static_cast<int16_t>(kFontTexelCellPx << kFontTexCoordFracBits);
    out_metrics.s16_tex_v_max     = static_cast<int16_t>(kFontTexelCellPx << kFontTexCoordFracBits);

    last_glyph_ = out_metrics;
    ++stats_.font_glyph_calls;
    return true;
}

bool VjLiftGameCameraWidescreen::lift_font_tex_and_vtx_setup(
    vj::runtime::Memory& mem,
    uint32_t glyph_index,
    uint32_t out_tex_mtx_va
) {
    using namespace camera_widescreen_anchors;
    float tex_scale = mem.read_f32(kAddrFontTexMtxScale);
    float tex_scale_z = mem.read_f32(kAddrFontTexMtxScaleZ);
    if (!std::isfinite(tex_scale) || tex_scale <= 0.0f) {
        tex_scale = kDefaultFontTexScale;
    }
    if (!std::isfinite(tex_scale_z) || tex_scale_z <= 0.0f) {
        tex_scale_z = 1.0f;
    }

    BeMtx34 tex_mtx = BeMtx34::identity();
    tex_mtx.m[0][0] = tex_scale;
    tex_mtx.m[1][1] = tex_scale;
    tex_mtx.m[2][2] = tex_scale_z;
    last_font_tex_mtx_ = tex_mtx;

    LiftFontGlyphMetrics metrics{};
    (void)lift_font_glyph_extract(mem, glyph_index, metrics);
    metrics.tex_scale_xy = tex_scale;
    metrics.tex_scale_z  = tex_scale_z;
    last_glyph_ = metrics;

    bool ok = true;
    if (out_tex_mtx_va != 0u) {
        ok = tex_mtx.write_to(mem, out_tex_mtx_va);
    }
    if (ok) {
        ++stats_.font_tex_vtx_calls;
    }
    return ok;
}

bool VjLiftGameCameraWidescreen::register_hooks(
    DecompDispatchRegistry& registry,
    bool allow_override
) {
    using namespace camera_widescreen_anchors;
    const DispatchRegisterStatus s1 = registry.register_handler(
        kFnPrimary3dPerspective, "lift_primary_3d_perspective", &trampoline_primary_3d_perspective, allow_override);
    const DispatchRegisterStatus s2 = registry.register_handler(
        kFnLightTexturePersp, "lift_light_texture_perspective", &trampoline_light_texture_perspective, allow_override);
    const DispatchRegisterStatus s3 = registry.register_handler(
        kFnFont2dOrthoSetup, "lift_font_2d_ortho_setup", &trampoline_font_2d_ortho_setup, allow_override);
    const DispatchRegisterStatus s4 = registry.register_handler(
        kFnFontGlyphExtract, "lift_font_glyph_extract", &trampoline_font_glyph_extract, allow_override);
    const DispatchRegisterStatus s5 = registry.register_handler(
        kFnFontTexAndVtxSetup, "lift_font_tex_and_vtx_setup", &trampoline_font_tex_vtx_setup, allow_override);

    return s1 == DispatchRegisterStatus::Ok &&
           s2 == DispatchRegisterStatus::Ok &&
           s3 == DispatchRegisterStatus::Ok &&
           s4 == DispatchRegisterStatus::Ok &&
           s5 == DispatchRegisterStatus::Ok;
}

} // namespace vj::decompiled
