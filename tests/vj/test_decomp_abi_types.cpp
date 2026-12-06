// ============================================================================
// Viewtiful Joe WinPort — 35+ Roundtrip Assertions for Decompiled ABI Views
// (GSysView, GTitleCtxView, GcPadStateView, BeMtx34, BeMtx44)
// ============================================================================

#include "decompiled/vj_decomp_abi_types.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>

namespace {

int g_failures = 0;
int g_assertions = 0;

void check_impl(bool condition, const char* expr, int line) {
    ++g_assertions;
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::decompiled::BeMtx34;
using vj::decompiled::BeMtx44;
using vj::decompiled::GSysView;
using vj::decompiled::GTitleCtxView;
using vj::decompiled::GcPadStateView;
namespace anchors = vj::decompiled::abi_anchors;

void test_g_sys_view_roundtrip() {
    vj::runtime::Memory mem{};
    const uint32_t g_sys_base = vj::runtime::kGcRamBase | 0x00400000u;
    VJ_CHECK(mem.write_u32(anchors::kGSysPtrAddr, g_sys_base));

    GSysView sys = GSysView::resolve_from_globals(mem);
    VJ_CHECK(sys.is_valid());
    VJ_CHECK(sys.base_vaddr() == g_sys_base);

    VJ_CHECK(sys.set_viewport(0u, 16u, 640u, 448u));
    VJ_CHECK(sys.viewport_x() == 0u);
    VJ_CHECK(sys.viewport_y() == 16u);
    VJ_CHECK(sys.viewport_w() == 640u);
    VJ_CHECK(sys.viewport_h() == 448u);

    VJ_CHECK(sys.set_main_loop_frame_counter(12345u));
    VJ_CHECK(sys.main_loop_frame_counter() == 12345u);
    // Verify big-endian byte layout directly in MEM1 RAM
    const uint8_t* raw = mem.raw_ram() + 0x00400000u + GSysView::kOffMainLoopFrameCounter;
    VJ_CHECK(raw[0] == 0x00u && raw[1] == 0x00u && raw[2] == 0x30u && raw[3] == 0x39u);

    const uint32_t xfb_a = vj::runtime::kGcRamBase | 0x01000000u;
    const uint32_t xfb_b = vj::runtime::kGcRamBase | 0x01100000u;
    VJ_CHECK(sys.set_xfb_front_ptr(xfb_a));
    VJ_CHECK(sys.set_xfb_back_ptr(xfb_b));
    VJ_CHECK(sys.set_xfb_active_draw_ptr(xfb_b));
    VJ_CHECK(sys.xfb_front_ptr() == xfb_a);
    VJ_CHECK(sys.xfb_back_ptr() == xfb_b);
    VJ_CHECK(sys.xfb_active_draw_ptr() == xfb_b);

    VJ_CHECK(sys.set_last_vi_retrace_count(777u));
    VJ_CHECK(sys.last_vi_retrace_count() == 777u);

    VJ_CHECK(sys.set_difficulty_unlock_flags(0x03u));
    VJ_CHECK(sys.v_rated_unlocked());
    VJ_CHECK(sys.ultra_v_rated_unlocked());

    VJ_CHECK(sys.set_vfx_active_bitmask(0x00018000u));
    VJ_CHECK(sys.vfx_active_bitmask() == 0x00018000u);

    VJ_CHECK(sys.set_display_fade_or_clear_state(0x02u));
    VJ_CHECK(sys.display_fade_or_clear_state() == 0x02u);

    VJ_CHECK(sys.set_camera_fovy_deg(45.5f));
    VJ_CHECK(std::fabs(sys.camera_fovy_deg() - 45.5f) < 1e-5f);

    BeMtx44 proj = BeMtx44::identity();
    proj.m[0][0] = 1.81066f;
    proj.m[1][1] = 2.41421f;
    proj.m[2][3] = -1.0001f;
    VJ_CHECK(sys.write_cached_3d_proj_mtx(proj));

    BeMtx44 proj_back{};
    VJ_CHECK(sys.read_cached_3d_proj_mtx(proj_back));
    VJ_CHECK(proj_back.is_finite());
    VJ_CHECK(std::fabs(proj_back.m[0][0] - 1.81066f) < 1e-5f);
    VJ_CHECK(std::fabs(proj_back.m[1][1] - 2.41421f) < 1e-5f);
    VJ_CHECK(std::fabs(proj_back.m[2][3] - (-1.0001f)) < 1e-5f);

    VJ_CHECK(GSysView::write_global_flags(mem, anchors::kGSysSoftResetTarget));
    VJ_CHECK(GSysView::is_soft_reset_requested(GSysView::read_global_flags(mem)));
}

void test_g_title_ctx_view_roundtrip() {
    vj::runtime::Memory mem{};
    // With null g_title_ctx_ptr_addr, falls back cleanly to verified BSS address
    GTitleCtxView title = GTitleCtxView::resolve_from_globals(mem);
    VJ_CHECK(title.is_valid());
    VJ_CHECK(title.base_vaddr() == anchors::kGTitleCtxBssAddr);

    VJ_CHECK(title.set_major_state(6));
    VJ_CHECK(title.set_sub_state(2));
    VJ_CHECK(title.set_prog_scan_state(1u));
    VJ_CHECK(title.set_prog_scan_cursor(1u));
    VJ_CHECK(title.set_difficulty_cursor_or_ready(3u));
    VJ_CHECK(title.set_prog_scan_timer_frames(180u));
    VJ_CHECK(title.set_title_transition_param(0.75f));
    VJ_CHECK(title.set_intro_frame_counter(90u));
    VJ_CHECK(title.set_async_dat_req_handle(0x11223344u));
    VJ_CHECK(title.set_title_menu_phase(10));

    VJ_CHECK(title.major_state() == 6);
    VJ_CHECK(title.sub_state() == 2);
    VJ_CHECK(title.prog_scan_state() == 1u);
    VJ_CHECK(title.prog_scan_cursor() == 1u);
    VJ_CHECK(title.difficulty_cursor_or_ready() == 3u);
    VJ_CHECK(title.prog_scan_timer_frames() == 180u);
    VJ_CHECK(std::fabs(title.title_transition_param() - 0.75f) < 1e-5f);
    VJ_CHECK(title.intro_frame_counter() == 90u);
    VJ_CHECK(title.async_dat_req_handle() == 0x11223344u);
    VJ_CHECK(title.title_menu_phase() == 10);

    const uint32_t obj_base = vj::runtime::kGcRamBase | 0x00500000u;
    VJ_CHECK(title.set_logo_root_obj(obj_base));
    VJ_CHECK(title.logo_root_obj() == obj_base);
    for (size_t i = 0u; i < GTitleCtxView::kLogoLayerObjCount; ++i) {
        const uint32_t layer_ptr = obj_base + static_cast<uint32_t>((i + 1u) * 0x100u);
        VJ_CHECK(title.set_logo_layer_obj(i, layer_ptr));
        VJ_CHECK(title.logo_layer_obj(i) == layer_ptr);
    }
    VJ_CHECK(title.set_title_menu_panel_obj(obj_base + 0x1000u));
    VJ_CHECK(title.title_menu_panel_obj() == obj_base + 0x1000u);
    VJ_CHECK(title.set_difficulty_header_obj(obj_base + 0x2000u));
    VJ_CHECK(title.difficulty_header_obj() == obj_base + 0x2000u);
    VJ_CHECK(title.difficulty_slot_a_vaddr() == anchors::kGTitleCtxBssAddr + 0x01E4u);
    VJ_CHECK(title.difficulty_slot_b_vaddr() == anchors::kGTitleCtxBssAddr + 0x0220u);
}

void test_pad_and_mtx34_roundtrip() {
    vj::runtime::Memory mem{};
    GcPadStateView pad = GcPadStateView::port0(mem);
    VJ_CHECK(pad.is_valid());

    // Frame 1: press A (0x0100) + L (0x0040)
    VJ_CHECK(pad.update_from_held(0x0140u));
    VJ_CHECK(pad.held() == 0x0140u);
    VJ_CHECK(pad.trig() == 0x0140u);
    VJ_CHECK(pad.release() == 0u);

    // Frame 2: release A, hold L, press R (0x0020)
    VJ_CHECK(pad.update_from_held(0x0060u));
    VJ_CHECK(pad.held() == 0x0060u);
    VJ_CHECK(pad.trig() == 0x0020u);
    VJ_CHECK(pad.release() == 0x0100u);

    VJ_CHECK(pad.set_repeat(0x0040u));
    VJ_CHECK(pad.repeat() == 0x0040u);

    BeMtx34 m34 = BeMtx34::identity();
    m34.m[0][3] = 12.5f;
    m34.m[1][3] = -3.25f;
    m34.m[2][3] = 99.0f;
    const uint32_t mtx_addr = vj::runtime::kGcRamBase | 0x00600000u;
    VJ_CHECK(m34.write_to(mem, mtx_addr));

    BeMtx34 m34_back{};
    VJ_CHECK(BeMtx34::read_from(mem, mtx_addr, m34_back));
    VJ_CHECK(m34_back.is_finite());
    VJ_CHECK(std::fabs(m34_back.m[0][3] - 12.5f) < 1e-5f);
    VJ_CHECK(std::fabs(m34_back.m[1][3] - (-3.25f)) < 1e-5f);
    VJ_CHECK(std::fabs(m34_back.m[2][3] - 99.0f) < 1e-5f);
}

} // namespace

int main() {
    test_g_sys_view_roundtrip();
    test_g_title_ctx_view_roundtrip();
    test_pad_and_mtx34_roundtrip();

    if (g_failures != 0) {
        std::cerr << "test_decomp_abi_types FAILED with " << g_failures
                  << " failure(s) out of " << g_assertions << " assertions.\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_decomp_abi_types PASSED (" << g_assertions << " assertions verified).\n";
    return EXIT_SUCCESS;
}
