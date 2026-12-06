#include "decompiled/vj_lift_game_vfx_shader_hooks.hpp"

#include <algorithm>
#include <cmath>

namespace vj::decompiled {

namespace {

constexpr float kMinSafeAspect = 0.5f;
constexpr float kMaxSafeAspect = 4.0f;

[[nodiscard]] float sanitize_vfx_aspect(float raw) noexcept {
    if (!std::isfinite(raw) || raw <= 0.0f) {
        return vj::gfx::kBaseAspect4x3;
    }
    return std::clamp<float>(raw, kMinSafeAspect, kMaxSafeAspect);
}

int32_t trampoline_vfx_pass0(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftVfxDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_vfx_pass0(*ctx->memory, arg0) ? 0 : -2;
}

int32_t trampoline_vfx_pass1(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftVfxDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_vfx_pass1(*ctx->memory, arg0) ? 0 : -2;
}

int32_t trampoline_vfx_pass2(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftVfxDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_vfx_pass2(*ctx->memory, arg0) ? 0 : -2;
}

int32_t trampoline_vfx_ortho(void* user_ctx, uint32_t arg0, uint32_t /*arg1*/) noexcept {
    auto* ctx = static_cast<LiftVfxDispatchCtx*>(user_ctx);
    if (!ctx || !ctx->lifter || !ctx->memory) {
        return -1;
    }
    return ctx->lifter->lift_vfx_ortho_setup(*ctx->memory, arg0) ? 0 : -2;
}

} // namespace

VjLiftGameVfxShaderHooks::VjLiftGameVfxShaderHooks(const LiftVfxShaderConfig& cfg) noexcept
    : cfg_(cfg),
      last_vfx_ortho_(BeMtx44::identity()) {
    hints_.active_aspect = target_aspect();
}

void VjLiftGameVfxShaderHooks::configure(const LiftVfxShaderConfig& cfg) noexcept {
    cfg_ = cfg;
    hints_.active_aspect = target_aspect();
}

void VjLiftGameVfxShaderHooks::set_aspect_mode(vj::gfx::VfxAspectMode mode, float custom_aspect) noexcept {
    cfg_.aspect_mode = mode;
    if (mode == vj::gfx::VfxAspectMode::Custom) {
        cfg_.custom_aspect = sanitize_vfx_aspect(custom_aspect);
    }
    hints_.active_aspect = target_aspect();
}

void VjLiftGameVfxShaderHooks::reset_stats() noexcept {
    stats_ = LiftVfxShaderStats{};
}

float VjLiftGameVfxShaderHooks::target_aspect() const noexcept {
    switch (cfg_.aspect_mode) {
        case vj::gfx::VfxAspectMode::Ratio4x3:
            return vj::gfx::kBaseAspect4x3;
        case vj::gfx::VfxAspectMode::Ratio16x9:
            return vj::gfx::kBaseAspect16x9;
        case vj::gfx::VfxAspectMode::Ratio21x9:
            return vj::gfx::kBaseAspect21x9;
        case vj::gfx::VfxAspectMode::Custom:
            return sanitize_vfx_aspect(cfg_.custom_aspect);
        default:
            return vj::gfx::kBaseAspect4x3;
    }
}

uint32_t VjLiftGameVfxShaderHooks::normalize_to_gfx_bits(uint32_t gsys_bitmask) noexcept {
    uint32_t out = vj::gfx::kVfxBitNone;
    if ((gsys_bitmask & (kVfxMaskSlow | vj::gfx::kVfxBitSlow)) != 0u) {
        out |= vj::gfx::kVfxBitSlow;
    }
    if ((gsys_bitmask & (kVfxMaskMachSpeed | vj::gfx::kVfxBitMachSpeed)) != 0u) {
        out |= vj::gfx::kVfxBitMachSpeed;
    }
    if ((gsys_bitmask & (kVfxMaskZoomIn | vj::gfx::kVfxBitZoom)) != 0u) {
        out |= vj::gfx::kVfxBitZoom;
    }
    return out;
}

uint32_t VjLiftGameVfxShaderHooks::combine_gsys_bitmask(
    bool slow,
    bool mach,
    bool zoom,
    bool film_frame
) noexcept {
    uint32_t mask = kVfxMaskNone;
    if (slow) {
        mask |= kVfxMaskSlow | vj::gfx::kVfxBitSlow;
    }
    if (mach) {
        mask |= kVfxMaskMachSpeed | vj::gfx::kVfxBitMachSpeed;
    }
    if (zoom) {
        mask |= kVfxMaskZoomIn | vj::gfx::kVfxBitZoom;
    }
    if (film_frame || slow || mach || zoom) {
        mask |= kVfxMaskFilmFrame;
    }
    return mask;
}

bool VjLiftGameVfxShaderHooks::seed_verified_rodata_constants(vj::runtime::Memory& mem) {
    using namespace vfx_shader_anchors;
    bool ok = true;
    ok = mem.write_f32(kAddrVfxOrthoTopLeft, 0.0f) && ok;
    ok = mem.write_f32(kAddrVfxOrthoBottom, kDefaultVfxQuadH) && ok;
    ok = mem.write_f32(kAddrVfxOrthoRight, kDefaultVfxQuadW) && ok;
    ok = mem.write_f32(kAddrVfxOrthoZFar, kDefaultVfxZFar) && ok;
    ok = mem.write_f32(kAddrVfxZoomRotScale, kDefaultZoomRotScale) && ok;
    ok = mem.write_f32(kAddrVfxFilmQuadHeight, kDefaultVfxQuadH) && ok;
    ok = mem.write_f32(kAddrVfxFilmQuadWidth, kDefaultVfxQuadW) && ok;
    return ok;
}

uint32_t VjLiftGameVfxShaderHooks::read_gsys_bitmask(vj::runtime::Memory& mem) const noexcept {
    GSysView gsys = GSysView::resolve_from_globals(mem);
    if (!gsys.is_valid()) {
        return 0u;
    }
    return gsys.vfx_active_bitmask();
}

void VjLiftGameVfxShaderHooks::decode_bitmask_flags(uint32_t raw_mask) noexcept {
    hints_.raw_gsys_bitmask  = raw_mask;
    hints_.gfx_vfx_bits      = normalize_to_gfx_bits(raw_mask);
    hints_.slow_active       = (hints_.gfx_vfx_bits & vj::gfx::kVfxBitSlow) != 0u;
    hints_.mach_active       = (hints_.gfx_vfx_bits & vj::gfx::kVfxBitMachSpeed) != 0u;
    hints_.zoom_active       = (hints_.gfx_vfx_bits & vj::gfx::kVfxBitZoom) != 0u;
    hints_.film_frame_active = ((raw_mask & kVfxMaskFilmFrame) != 0u) ||
                               hints_.slow_active || hints_.mach_active || hints_.zoom_active;
}

bool VjLiftGameVfxShaderHooks::apply_burnout_reset(vj::runtime::Memory& mem) {
    GSysView gsys = GSysView::resolve_from_globals(mem);
    bool ok = true;
    if (gsys.is_valid()) {
        ok = gsys.set_vfx_active_bitmask(kVfxMaskNone);
    }

    const float aspect = target_aspect();
    hints_ = LiftVfxRenderHints{};
    hints_.active_aspect      = aspect;
    hints_.burned_out_cleared = true;
    hints_.zoom_rot_scale     = 1.0f;
    hints_.ndc_cover_left     = -1.0f;
    hints_.ndc_cover_right    = 1.0f;
    hints_.covers_full_ndc_width = true;

    ++stats_.burnout_resets;
    return ok;
}

bool VjLiftGameVfxShaderHooks::sync_from_combat_frame(
    vj::runtime::Memory& mem,
    const CombatFrameResult& frame
) {
    if (frame.burned_out || frame.burnout_triggered_this_frame) {
        return apply_burnout_reset(mem);
    }

    const bool slow = (frame.vfx_bitmask & kVfxMaskSlow) != 0u;
    const bool mach = (frame.vfx_bitmask & kVfxMaskMachSpeed) != 0u;
    const bool zoom = (frame.vfx_bitmask & kVfxMaskZoomIn) != 0u;
    const bool film = (frame.vfx_bitmask & kVfxMaskFilmFrame) != 0u;
    const uint32_t combined = combine_gsys_bitmask(slow, mach, zoom, film);

    GSysView gsys = GSysView::resolve_from_globals(mem);
    if (!gsys.is_valid()) {
        return false;
    }
    hints_.burned_out_cleared = false;
    return gsys.set_vfx_active_bitmask(combined);
}

bool VjLiftGameVfxShaderHooks::lift_vfx_pass0(vj::runtime::Memory& mem, uint32_t frame_counter) {
    const uint32_t raw_mask = read_gsys_bitmask(mem);
    decode_bitmask_flags(raw_mask);
    hints_.frame_counter = frame_counter;
    hints_.active_aspect = target_aspect();
    if (raw_mask != 0u) {
        hints_.burned_out_cleared = false;
    }

    if (hints_.slow_active) {
        hints_.sepia_weight      = 0.72f;
        hints_.film_grain_amount = 0.28f;
    } else {
        hints_.sepia_weight      = 0.0f;
        hints_.film_grain_amount = hints_.film_frame_active ? 0.08f : 0.0f;
    }

    ++stats_.pass0_calls;
    return true;
}

bool VjLiftGameVfxShaderHooks::lift_vfx_pass1(vj::runtime::Memory& mem, uint32_t frame_counter) {
    using namespace vfx_shader_anchors;
    const uint32_t raw_mask = read_gsys_bitmask(mem);
    decode_bitmask_flags(raw_mask);
    hints_.frame_counter = frame_counter;
    hints_.active_aspect = target_aspect();

    if (hints_.mach_active) {
        hints_.warm_afterimage_weight = 0.65f;
        hints_.speedline_density      = 0.80f;
    } else {
        hints_.warm_afterimage_weight = 0.0f;
        hints_.speedline_density      = 0.0f;
    }

    if (hints_.zoom_active) {
        float rot_scale = mem.read_f32(kAddrVfxZoomRotScale);
        if (!std::isfinite(rot_scale) || rot_scale < 0.5f || rot_scale > 2.0f) {
            rot_scale = kDefaultZoomRotScale;
        }
        hints_.zoom_rot_scale     = rot_scale;
        hints_.vignette_strength  = 0.68f;
        hints_.spotlight_radius_y = 0.58f;
        hints_.spotlight_radius_x = hints_.spotlight_radius_y * (vj::gfx::kBaseAspect4x3 / hints_.active_aspect);
    } else {
        hints_.zoom_rot_scale     = 1.0f;
        hints_.vignette_strength  = hints_.slow_active ? 0.25f : 0.0f;
        hints_.spotlight_radius_x = 0.0f;
        hints_.spotlight_radius_y = 0.0f;
    }

    ++stats_.pass1_calls;
    return true;
}

bool VjLiftGameVfxShaderHooks::lift_vfx_pass2(vj::runtime::Memory& mem, uint32_t frame_counter) {
    const uint32_t raw_mask = read_gsys_bitmask(mem);
    decode_bitmask_flags(raw_mask);
    hints_.frame_counter = frame_counter;
    hints_.active_aspect = target_aspect();

    const float aspect_ratio_scale = hints_.active_aspect / vj::gfx::kBaseAspect4x3;
    hints_.ndc_cover_left        = -1.0f;
    hints_.ndc_cover_right       = 1.0f;
    hints_.covers_full_ndc_width = true;

    if (hints_.film_frame_active) {
        // Clamp film sprocket height so 16:9 and 21:9 never eat excessive vertical playfield.
        const float raw_band = 0.11f / std::sqrt(std::max<float>(1.0f, aspect_ratio_scale));
        hints_.sprocket_band_height = std::clamp<float>(raw_band, cfg_.min_sprocket_band, cfg_.max_sprocket_band);
        hints_.sprocket_uv_repeat_x = cfg_.base_sprocket_uv_x * std::max<float>(1.0f, aspect_ratio_scale);
        const float scroll_speed = hints_.mach_active ? 0.06f : (hints_.slow_active ? 0.015f : 0.03f);
        hints_.sprocket_scroll_u = std::fmod(static_cast<float>(frame_counter) * scroll_speed, 1.0f);
    } else {
        hints_.sprocket_band_height = 0.0f;
        hints_.sprocket_uv_repeat_x = cfg_.base_sprocket_uv_x;
        hints_.sprocket_scroll_u    = 0.0f;
    }

    if (hints_.slow_active) {
        hints_.primary_tint_rgba = { 0.85f, 0.72f, 0.48f, 0.35f };
    } else if (hints_.mach_active) {
        hints_.primary_tint_rgba = { 1.00f, 0.45f, 0.18f, 0.30f };
    } else if (hints_.zoom_active) {
        hints_.primary_tint_rgba = { 0.96f, 0.92f, 0.80f, 0.22f };
    } else {
        hints_.primary_tint_rgba = { 1.0f, 1.0f, 1.0f, 0.0f };
    }

    ++stats_.pass2_calls;
    return true;
}

bool VjLiftGameVfxShaderHooks::lift_vfx_ortho_setup(vj::runtime::Memory& mem, uint32_t out_mtx_va) {
    using namespace vfx_shader_anchors;
    float quad_w = mem.read_f32(kAddrVfxFilmQuadWidth);
    float quad_h = mem.read_f32(kAddrVfxFilmQuadHeight);
    float z_far  = mem.read_f32(kAddrVfxOrthoZFar);
    if (!std::isfinite(quad_w) || quad_w < 1.0f) quad_w = kDefaultVfxQuadW;
    if (!std::isfinite(quad_h) || quad_h < 1.0f) quad_h = kDefaultVfxQuadH;
    if (!std::isfinite(z_far) || std::fabs(z_far) < 1e-3f) z_far = kDefaultVfxZFar;

    // Fullscreen VFX ortho maps [0, quad_w] x [0, quad_h] directly to NDC [-1, +1] x [+1, -1]
    // so film strips and tint quads always span full width on 16:9 and 21:9 without pillarbox seams.
    BeMtx44 ortho{};
    ortho.m[0][0] = 2.0f / quad_w;
    ortho.m[0][3] = -1.0f;
    ortho.m[1][1] = -2.0f / quad_h;
    ortho.m[1][3] = 1.0f;
    ortho.m[2][2] = -1.0f / z_far;
    ortho.m[2][3] = -1.0f;
    ortho.m[3][3] = 1.0f;
    last_vfx_ortho_ = ortho;

    bool ok = true;
    if (out_mtx_va != 0u) {
        ok = ortho.write_to(mem, out_mtx_va);
    }
    if (ok) {
        ++stats_.ortho_setup_calls;
    }
    return ok;
}

bool VjLiftGameVfxShaderHooks::register_hooks(
    DecompDispatchRegistry& registry,
    bool allow_override
) {
    using namespace vfx_shader_anchors;
    const DispatchRegisterStatus s0 = registry.register_handler(
        kFnVfxPass0Dispatcher, "lift_vfx_pass0", &trampoline_vfx_pass0, allow_override);
    const DispatchRegisterStatus s1 = registry.register_handler(
        kFnVfxPass1Dispatcher, "lift_vfx_pass1", &trampoline_vfx_pass1, allow_override);
    const DispatchRegisterStatus s2 = registry.register_handler(
        kFnVfxPass2Dispatcher, "lift_vfx_pass2", &trampoline_vfx_pass2, allow_override);
    const DispatchRegisterStatus s3 = registry.register_handler(
        kFnVfxOrthoSetup, "lift_vfx_ortho_setup", &trampoline_vfx_ortho, allow_override);

    return s0 == DispatchRegisterStatus::Ok &&
           s1 == DispatchRegisterStatus::Ok &&
           s2 == DispatchRegisterStatus::Ok &&
           s3 == DispatchRegisterStatus::Ok;
}

} // namespace vj::decompiled
