#include "decompiled/vj_lift_game_vfx_shader_hooks.hpp"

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
    using namespace vj::decompiled::vfx_shader_anchors;
    using vj::runtime::Memory;

    Memory mem;
    constexpr uint32_t kFakeGSysBase    = 0x80400000u;
    constexpr uint32_t kVfxOrthoOutVa   = 0x80420000u;

    check_true(mem.write_u32(abi_anchors::kGSysPtrAddr, kFakeGSysBase), "seed g_sys ptr");
    GSysView gsys = GSysView::resolve_from_globals(mem);
    check_true(gsys.is_valid(), "resolve g_sys view");

    VjLiftGameVfxShaderHooks lifter;
    check_true(lifter.seed_verified_rodata_constants(mem), "seed verified VFX rodata constants");
    check_near(mem.read_f32(kAddrVfxZoomRotScale), 1.01f, 1e-4f, "0x8020DE68 zoom rot scale == 1.01");

    // ---- 1. Register Pass 0/1/2 & Ortho Hooks via DecompDispatchRegistry ----
    DecompDispatchRegistry reg(0x80003100u, 0x801F6760u);
    check_true(reg.register_known_entry_point(kFnVfxPass0Dispatcher, "sub_801AA990"), "reg 0x801AA990");
    check_true(reg.register_known_entry_point(kFnVfxPass1Dispatcher, "sub_801AAA30"), "reg 0x801AAA30");
    check_true(reg.register_known_entry_point(kFnVfxPass2Dispatcher, "sub_801AAAD0"), "reg 0x801AAAD0");
    check_true(reg.register_known_entry_point(kFnVfxOrthoSetup, "sub_801AACE8"), "reg 0x801AACE8");
    check_true(lifter.register_hooks(reg), "register all 4 VFX hooks");

    LiftVfxDispatchCtx dctx{&lifter, &mem};
    int32_t rc = -99;

    // ---- 2. Slow + Zoom in 16:9 via Pass 0/1/2 Dispatch ----
    lifter.set_aspect_mode(vj::gfx::VfxAspectMode::Ratio16x9);
    const uint32_t slow_zoom_mask = VjLiftGameVfxShaderHooks::combine_gsys_bitmask(true, false, true, true);
    check_true(gsys.set_vfx_active_bitmask(slow_zoom_mask), "write Slow+Zoom to g_sys+0xAB8");

    check_true(reg.dispatch(kFnVfxPass0Dispatcher, &dctx, 10u, 0u, rc) && rc == 0, "dispatch Pass 0 (0x801AA990)");
    check_true(reg.dispatch(kFnVfxPass1Dispatcher, &dctx, 10u, 0u, rc) && rc == 0, "dispatch Pass 1 (0x801AAA30)");
    check_true(reg.dispatch(kFnVfxPass2Dispatcher, &dctx, 10u, 0u, rc) && rc == 0, "dispatch Pass 2 (0x801AAAD0)");
    check_true(reg.dispatch(kFnVfxOrthoSetup, &dctx, kVfxOrthoOutVa, 0u, rc) && rc == 0, "dispatch Ortho (0x801AACE8)");

    const LiftVfxRenderHints h16 = lifter.hints();
    check_true(h16.slow_active && h16.zoom_active && !h16.mach_active && h16.film_frame_active, "Slow+Zoom flags decoded");
    check_true((h16.gfx_vfx_bits & vj::gfx::kVfxBitSlow) != 0u && (h16.gfx_vfx_bits & vj::gfx::kVfxBitZoom) != 0u, "gfx bitmask parity");
    check_true(h16.sepia_weight > 0.5f && h16.film_grain_amount > 0.1f, "Slow sepia + film grain active");
    check_near(h16.zoom_rot_scale, 1.01f, 1e-4f, "Zoom rot scale read from 0x8020DE68");
    check_true(h16.vignette_strength > 0.5f && h16.spotlight_radius_x > 0.0f && h16.spotlight_radius_x < h16.spotlight_radius_y,
               "16:9 aspect-compensated spotlight radius");
    check_true(h16.sprocket_band_height >= 0.06f && h16.sprocket_band_height <= 0.14f, "16:9 sprocket band clamped");
    check_true(h16.sprocket_uv_repeat_x > 10.0f, "16:9 sprocket UV repeat widened");
    check_true(h16.covers_full_ndc_width && h16.ndc_cover_left == -1.0f && h16.ndc_cover_right == 1.0f, "full NDC coverage");

    BeMtx44 vfx_ortho{};
    check_true(BeMtx44::read_from(mem, kVfxOrthoOutVa, vfx_ortho), "read VFX ortho BeMtx44 from MEM1");
    check_near(vfx_ortho.m[0][0] * 0.0f + vfx_ortho.m[0][3], -1.0f, 1e-5f, "VFX ortho x=0 -> NDC -1");
    check_near(vfx_ortho.m[0][0] * 512.0f + vfx_ortho.m[0][3], 1.0f, 1e-5f, "VFX ortho x=512 -> NDC +1");

    // ---- 3. Mach Speed in 21:9 Ultrawide Sprocket Clamp ----
    lifter.set_aspect_mode(vj::gfx::VfxAspectMode::Ratio21x9);
    CombatFrameResult mach_frame{};
    mach_frame.vfx_bitmask = kVfxMaskMachSpeed | kVfxMaskFilmFrame;
    mach_frame.burned_out = false;
    check_true(lifter.sync_from_combat_frame(mem, mach_frame), "sync Mach combat frame to g_sys+0xAB8");
    check_true(reg.dispatch(kFnVfxPass0Dispatcher, &dctx, 20u, 0u, rc) && rc == 0, "dispatch Pass 0 (Mach)");
    check_true(reg.dispatch(kFnVfxPass1Dispatcher, &dctx, 20u, 0u, rc) && rc == 0, "dispatch Pass 1 (Mach)");
    check_true(reg.dispatch(kFnVfxPass2Dispatcher, &dctx, 20u, 0u, rc) && rc == 0, "dispatch Pass 2 (Mach)");

    const LiftVfxRenderHints h21 = lifter.hints();
    check_true(h21.mach_active && !h21.slow_active && !h21.zoom_active, "Mach flag active");
    check_true(h21.warm_afterimage_weight > 0.5f && h21.speedline_density > 0.5f, "Mach afterimage & speedlines active");
    check_true(h21.sprocket_band_height >= 0.06f && h21.sprocket_band_height <= 0.14f, "21:9 sprocket band clamped");
    check_true(h21.sprocket_band_height <= h16.sprocket_band_height, "21:9 sprocket band <= 16:9 sprocket band");
    check_true(h21.sprocket_uv_repeat_x > h16.sprocket_uv_repeat_x, "21:9 sprocket UV repeat > 16:9 UV repeat");

    // ---- 4. Burnout Reset Clears g_sys+0xAB8 & Neutralizes All Render Hints ----
    CombatFrameResult burnout_frame{};
    burnout_frame.burned_out = true;
    burnout_frame.burnout_triggered_this_frame = true;
    burnout_frame.vfx_bitmask = kVfxMaskNone;
    check_true(lifter.sync_from_combat_frame(mem, burnout_frame), "sync Burnout frame triggers reset");
    check_true(gsys.vfx_active_bitmask() == kVfxMaskNone, "g_sys+0xAB8 cleared to 0 on Burnout");
    check_true(lifter.hints().burned_out_cleared, "burned_out_cleared flag set");
    check_true(!lifter.hints().slow_active && !lifter.hints().mach_active && !lifter.hints().zoom_active, "all VFX flags cleared");
    check_near(lifter.hints().sepia_weight, 0.0f, 1e-5f, "sepia reset to 0");
    check_near(lifter.hints().sprocket_band_height, 0.0f, 1e-5f, "sprocket band reset to 0");
    check_true(lifter.stats().burnout_resets == 1ull && lifter.stats().pass2_calls == 2ull, "VFX stats tracked");

    std::cout << "test_lift_game_vfx_shader_hooks: PASS=" << g_pass << " FAIL=" << g_fail << "\n";
    return (g_fail == 0) ? 0 : 1;
}
