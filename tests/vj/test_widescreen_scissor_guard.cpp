#include "vj_widescreen_scissor_guard.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_projection_classification_and_3d_2d_split() {
    vj::gfx::WsGuardMtx44 persp{};
    persp.m[0][0] = 1.299f;
    persp.m[1][1] = 1.732f;
    persp.m[2][2] = -0.001f;
    persp.m[2][3] = -1.001f;
    persp.m[3][2] = -1.0f;
    persp.m[3][3] = 0.0f;

    vj::gfx::WsGuardMtx44 ortho{};
    ortho.m[0][0] = 2.0f / 640.0f;
    ortho.m[0][3] = -1.0f;
    ortho.m[1][1] = -2.0f / 480.0f;
    ortho.m[1][3] = 1.0f;
    ortho.m[2][2] = -0.01f;
    ortho.m[3][3] = 1.0f;

    VJ_EXPECT(vj::gfx::VjWidescreenScissorGuard::classify_projection(persp) == vj::gfx::WsGuardProjectionKind::Perspective3D);
    VJ_EXPECT(vj::gfx::VjWidescreenScissorGuard::classify_projection(ortho) == vj::gfx::WsGuardProjectionKind::Ortho2D);

    // 16:9 expand factor = (16/9) / (4/3) = 4/3 = 1.33333
    vj::gfx::VjWidescreenScissorGuard guard;
    guard.set_aspect_mode(vj::gfx::WsGuardAspectMode::Widescreen169);
    const float exp169 = vj::gfx::VjWidescreenScissorGuard::widescreen_expand_factor(vj::gfx::WsGuardAspectMode::Widescreen169);
    VJ_EXPECT(std::fabs(exp169 - (4.0f / 3.0f)) < 1e-5f);

    // 3D perspective widens X FOV while keeping Y FOV identical
    const auto p169 = guard.adapt_projection(persp);
    VJ_EXPECT(std::fabs(p169.m[0][0] - (persp.m[0][0] / exp169)) < 1e-5f);
    VJ_EXPECT(std::fabs(p169.m[1][1] - persp.m[1][1]) < 1e-5f);

    // 2D HUD ortho widens symmetric clip bounds with zero horizontal stretch
    const auto hud169 = guard.compute_centered_hud_ortho();
    VJ_EXPECT(std::fabs(hud169.hud_pixel_aspect_ratio - 1.0f) < 1e-6f);
    VJ_EXPECT(std::fabs((hud169.right - hud169.left) - (640.0f * exp169)) < 1e-3f);
    VJ_EXPECT(std::fabs((hud169.left + hud169.right) - 640.0f) < 1e-3f); // Centered around x=320

    // Verify 2D ortho matrix maps HUD center x=320 -> NDC 0.0 and x=0 -> NDC -0.75 (not stretched to -1.0!)
    const auto o169 = guard.adapt_projection(ortho);
    const float ndc_center = o169.m[0][0] * 320.0f + o169.m[0][3];
    const float ndc_left   = o169.m[0][0] * 0.0f   + o169.m[0][3];
    VJ_EXPECT(std::fabs(ndc_center - 0.0f) < 1e-5f);
    VJ_EXPECT(std::fabs(ndc_left - (-0.75f)) < 1e-5f);

    // 21:9 expand factor = (21/9) / (4/3) = 1.75
    guard.set_aspect_mode(vj::gfx::WsGuardAspectMode::Ultrawide219);
    const auto hud219 = guard.compute_centered_hud_ortho();
    VJ_EXPECT(std::fabs((hud219.right - hud219.left) - (640.0f * 1.75f)) < 1e-3f);
    VJ_EXPECT(std::fabs(hud219.hud_pixel_aspect_ratio - 1.0f) < 1e-6f);
}

void test_fmv_43_pillarbox_and_scissor_edge_clamping() {
    vj::gfx::VjWidescreenScissorGuard guard;
    guard.set_aspect_mode(vj::gfx::WsGuardAspectMode::Widescreen169);

    const vj::gfx::WsGuardRect full_gc{0u, 0u, 640u, 480u};

    // FMV mode locks strictly to 4:3 pillarbox on 1920x1080 -> 1440x1080 @ x=240
    const auto fmv = guard.adapt_scissor_box(full_gc, 1920u, 1080u, true, false);
    VJ_EXPECT(fmv.fmv_locked_43);
    VJ_EXPECT(fmv.pillarbox_active);
    VJ_EXPECT(fmv.clamped_rect.x == 240u && fmv.clamped_rect.y == 0u);
    VJ_EXPECT(fmv.clamped_rect.width == 1440u && fmv.clamped_rect.height == 1080u);

    // 2D VFX film mask centers inside 4:3 safe box
    const auto vfx2d = guard.adapt_scissor_box(full_gc, 1920u, 1080u, false, true);
    VJ_EXPECT(!vfx2d.fmv_locked_43);
    VJ_EXPECT(vfx2d.pillarbox_active);
    VJ_EXPECT(vfx2d.clamped_rect.x == 240u && vfx2d.clamped_rect.width == 1440u);

    // 3D widescreen scissor expands to full 1920x1080
    const auto sc3d = guard.adapt_scissor_box(full_gc, 1920u, 1080u, false, false);
    VJ_EXPECT(!sc3d.pillarbox_active);
    VJ_EXPECT(sc3d.clamped_rect.x == 0u && sc3d.clamped_rect.width == 1920u);
    VJ_EXPECT(sc3d.clamped_rect.height == 1080u);

    // Oversized GC scissor is safely clamped to surface bounds (never exceeds surface_w/surface_h)
    const vj::gfx::WsGuardRect oob_gc{500u, 400u, 400u, 300u};
    const auto clamped = guard.adapt_scissor_box(oob_gc, 1920u, 1080u, false, false);
    VJ_EXPECT(clamped.clamped_rect.x + clamped.clamped_rect.width <= 1920u);
    VJ_EXPECT(clamped.clamped_rect.y + clamped.clamped_rect.height <= 1080u);

    // 21:9 FMV pillarbox on 2560x1080 -> 1440x1080 @ x=560
    const auto fmv219 = vj::gfx::VjWidescreenScissorGuard::compute_fmv_43_rect(2560u, 1080u);
    VJ_EXPECT(fmv219.x == 560u && fmv219.y == 0u);
    VJ_EXPECT(fmv219.width == 1440u && fmv219.height == 1080u);

    // Original 4:3 mode leaves projection unchanged and HUD ortho at [0..640]
    guard.set_aspect_mode(vj::gfx::WsGuardAspectMode::Original43);
    const auto hud43 = guard.compute_centered_hud_ortho();
    VJ_EXPECT(std::fabs(hud43.left - 0.0f) < 1e-5f);
    VJ_EXPECT(std::fabs(hud43.right - 640.0f) < 1e-5f);
    VJ_EXPECT(std::fabs(vj::gfx::VjWidescreenScissorGuard::widescreen_expand_factor(vj::gfx::WsGuardAspectMode::Original43) - 1.0f) < 1e-5f);
    vj::gfx::WsGuardMtx44 unknown_mtx{};
    VJ_EXPECT(vj::gfx::VjWidescreenScissorGuard::classify_projection(unknown_mtx) == vj::gfx::WsGuardProjectionKind::Unknown);
}

} // namespace

int main() {
    test_projection_classification_and_3d_2d_split();
    test_fmv_43_pillarbox_and_scissor_edge_clamping();

    std::cout << "test_widescreen_scissor_guard: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
