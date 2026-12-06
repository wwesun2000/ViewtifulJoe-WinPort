#include "vj_widescreen_scissor_guard.hpp"

#include <algorithm>
#include <cmath>

namespace vj::gfx {

float VjWidescreenScissorGuard::target_aspect_ratio(WsGuardAspectMode mode) noexcept {
    switch (mode) {
        case WsGuardAspectMode::Original43:    return 4.0f / 3.0f;
        case WsGuardAspectMode::Widescreen169: return 16.0f / 9.0f;
        case WsGuardAspectMode::Ultrawide219:  return 21.0f / 9.0f;
    }
    return 4.0f / 3.0f;
}

float VjWidescreenScissorGuard::widescreen_expand_factor(WsGuardAspectMode mode) noexcept {
    return target_aspect_ratio(mode) / kWsGuardBaseAspect43;
}

WsGuardProjectionKind VjWidescreenScissorGuard::classify_projection(const WsGuardMtx44& proj) noexcept {
    // Dolphin GX Perspective: m[3][2] == -1.0f and m[3][3] == 0.0f
    if (std::fabs(proj.m[3][2] + 1.0f) < 1e-3f && std::fabs(proj.m[3][3]) < 1e-3f) {
        return WsGuardProjectionKind::Perspective3D;
    }
    // Dolphin GX Ortho: m[3][2] == 0.0f and m[3][3] == 1.0f
    if (std::fabs(proj.m[3][2]) < 1e-3f && std::fabs(proj.m[3][3] - 1.0f) < 1e-3f) {
        return WsGuardProjectionKind::Ortho2D;
    }
    return WsGuardProjectionKind::Unknown;
}

WsGuardMtx44 VjWidescreenScissorGuard::adapt_projection(const WsGuardMtx44& src_proj) const noexcept {
    WsGuardMtx44 out = src_proj;
    const float expand = widescreen_expand_factor(mode_);
    if (std::fabs(expand - 1.0f) < 1e-5f) {
        return out;
    }

    const WsGuardProjectionKind kind = classify_projection(src_proj);
    if (kind == WsGuardProjectionKind::Perspective3D) {
        // Hor+ 3D expansion: widen horizontal FOV cleanly
        out.m[0][0] = src_proj.m[0][0] / expand;
    } else if (kind == WsGuardProjectionKind::Ortho2D) {
        // Center 2D HUD without horizontal stretching: scale X NDC by 1/expand around center
        out.m[0][0] = src_proj.m[0][0] / expand;
        out.m[0][3] = src_proj.m[0][3] / expand;
    }
    return out;
}

WsGuardOrthoBounds VjWidescreenScissorGuard::compute_centered_hud_ortho() const noexcept {
    WsGuardOrthoBounds b{};
    const float expand       = widescreen_expand_factor(mode_);
    const float widened_w    = kWsGuardHudWidth * expand;
    const float half_margin  = 0.5f * (widened_w - kWsGuardHudWidth);
    b.left                   = -half_margin;
    b.right                  = kWsGuardHudWidth + half_margin;
    b.top                    = 0.0f;
    b.bottom                 = kWsGuardHudHeight;
    b.hud_pixel_aspect_ratio = 1.0f;
    return b;
}

WsGuardRect VjWidescreenScissorGuard::compute_fmv_43_rect(uint32_t surface_w, uint32_t surface_h) noexcept {
    WsGuardRect r{};
    if (surface_w == 0u || surface_h == 0u) {
        return r;
    }
    const uint64_t ideal_w = (static_cast<uint64_t>(surface_h) * 4ull) / 3ull;
    if (ideal_w <= static_cast<uint64_t>(surface_w)) {
        r.width  = static_cast<uint32_t>(ideal_w);
        r.height = surface_h;
        r.x      = (surface_w - r.width) / 2u;
        r.y      = 0u;
    } else {
        const uint64_t ideal_h = (static_cast<uint64_t>(surface_w) * 3ull) / 4ull;
        r.width  = surface_w;
        r.height = static_cast<uint32_t>(ideal_h);
        r.x      = 0u;
        r.y      = (surface_h - r.height) / 2u;
    }
    return r;
}

WsGuardScissorResult VjWidescreenScissorGuard::adapt_scissor_box(
    const WsGuardRect& gc_scissor_640x480,
    uint32_t surface_w,
    uint32_t surface_h,
    bool is_fmv_active,
    bool is_2d_vfx_mask
) const noexcept {
    WsGuardScissorResult res{};
    if (surface_w == 0u || surface_h == 0u) {
        return res;
    }

    if (is_fmv_active) {
        res.clamped_rect     = compute_fmv_43_rect(surface_w, surface_h);
        res.fmv_locked_43    = true;
        res.pillarbox_active = (res.clamped_rect.width < surface_w);
        return res;
    }

    if (is_2d_vfx_mask || mode_ == WsGuardAspectMode::Original43) {
        // Map GC [0..640]x[0..480] scissor inside centered 4:3 safe box
        const WsGuardRect box43 = compute_fmv_43_rect(surface_w, surface_h);
        const float sx = static_cast<float>(box43.width) / kWsGuardHudWidth;
        const float sy = static_cast<float>(box43.height) / kWsGuardHudHeight;

        const uint32_t x0 = box43.x + static_cast<uint32_t>(std::lround(static_cast<float>(gc_scissor_640x480.x) * sx));
        const uint32_t y0 = box43.y + static_cast<uint32_t>(std::lround(static_cast<float>(gc_scissor_640x480.y) * sy));
        const uint32_t w0 = static_cast<uint32_t>(std::lround(static_cast<float>(gc_scissor_640x480.width) * sx));
        const uint32_t h0 = static_cast<uint32_t>(std::lround(static_cast<float>(gc_scissor_640x480.height) * sy));

        const uint32_t cx = std::min<uint32_t>(x0, surface_w);
        const uint32_t cy = std::min<uint32_t>(y0, surface_h);
        res.clamped_rect.x      = cx;
        res.clamped_rect.y      = cy;
        res.clamped_rect.width  = std::min<uint32_t>(w0, surface_w - cx);
        res.clamped_rect.height = std::min<uint32_t>(h0, surface_h - cy);
        res.pillarbox_active    = (box43.width < surface_w);
        return res;
    }

    // Full-width 3D scissor scaling with strict surface edge clamping
    const float sx = static_cast<float>(surface_w) / kWsGuardHudWidth;
    const float sy = static_cast<float>(surface_h) / kWsGuardHudHeight;
    const uint32_t x0 = static_cast<uint32_t>(std::lround(static_cast<float>(gc_scissor_640x480.x) * sx));
    const uint32_t y0 = static_cast<uint32_t>(std::lround(static_cast<float>(gc_scissor_640x480.y) * sy));
    const uint32_t w0 = static_cast<uint32_t>(std::lround(static_cast<float>(gc_scissor_640x480.width) * sx));
    const uint32_t h0 = static_cast<uint32_t>(std::lround(static_cast<float>(gc_scissor_640x480.height) * sy));

    const uint32_t cx = std::min<uint32_t>(x0, surface_w);
    const uint32_t cy = std::min<uint32_t>(y0, surface_h);
    res.clamped_rect.x      = cx;
    res.clamped_rect.y      = cy;
    res.clamped_rect.width  = std::min<uint32_t>(w0, surface_w - cx);
    res.clamped_rect.height = std::min<uint32_t>(h0, surface_h - cy);
    res.pillarbox_active    = false;
    return res;
}

} // namespace vj::gfx
