#include "decompiled/vj_lift_sdk_vi_video_out.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::decompiled;
    using namespace vj::runtime;

    DecompDispatchRegistry registry(
        VjLiftSdkViVideoOut::kTextStart,
        VjLiftSdkViVideoOut::kTextEnd
    );

    // 1. Register all 17 verified entry points & handlers
    VJ_CHECK(VjLiftSdkViVideoOut::register_known_entries(registry) == 17u);
    VJ_CHECK(VjLiftSdkViVideoOut::register_all_handlers(registry, false) == 17u);

    // Reject non-entry mid-function address inside VIConfigure
    const auto non_entry = registry.register_handler(
        VjLiftSdkViVideoOut::kVaVIConfigure + 8u,
        "BadMidVi",
        VjLiftSdkViVideoOut::descriptors()[0u].handler,
        false
    );
    VJ_CHECK(non_entry == DispatchRegisterStatus::NonEntryHookRejected);

    VjLiftSdkViVideoOut vi{};
    int32_t rc = 0;

    // 2. VIInit (NTSC 480i) + VIBlack + XFB swap via registry dispatch
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIInit, &vi, 0u, 0u, rc));
    VJ_CHECK(vi.state().initialized);
    VJ_CHECK(vi.state().black_screen);
    VJ_CHECK(vi.state().timing.total_lines == 525u);
    VJ_CHECK(vi.state().timing.active_lines == 480u);
    VJ_CHECK(vi.state().timing.vi_tv_format == 0u);
    VJ_CHECK(vi.state().fb_width == 640u && vi.state().fb_height == 480u);

    // Set XFB and un-black, verify latched only after VIFlush / retrace
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVISetNextFrameBuffer, &vi, 0x0040001Fu, 0u, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVISetBlack, &vi, 0u, 0u, rc));
    VJ_CHECK(vi.state().black_screen); // Not flushed yet
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIFlush, &vi, 0u, 0u, rc));
    VJ_CHECK(!vi.state().black_screen);
    VJ_CHECK(vi.state().active_xfb_addr == 0x00400000u); // 32B aligned
    VJ_CHECK(vi.state().fbb_reg_top == 0x00400000u);

    // 3. Interlaced field parity & scanline retrace
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaGetCurrentFieldEvenOdd, &vi, 0u, 0u, rc));
    VJ_CHECK(rc == 0);
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIGetNextField, &vi, 0u, 0u, rc));
    VJ_CHECK(rc == 1);

    // Advance 490 lines -> inside VBlank (>= 480)
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIRetraceHandler, &vi, 490u, 0u, rc));
    VJ_CHECK(rc == 0);
    VJ_CHECK(vi.is_in_vblank());
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIGetCurrentLine, &vi, 0u, 0u, rc));
    VJ_CHECK(rc == 490);

    // VIWaitForRetrace completes frame and toggles interlaced field
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIWaitForRetrace, &vi, 0u, 0u, rc));
    VJ_CHECK(rc == 1);
    VJ_CHECK(vi.get_current_field_even_odd() == 1u);
    VJ_CHECK(vi.get_current_line() == 0u);

    // 4. Switch to PAL 50 Hz (625 lines, 528 active, 50.0 Hz)
    const uint32_t pal_dims = (640u << 16u) | 528u;
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIConfigure, &vi, 2u, pal_dims, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIFlush, &vi, 0u, 0u, rc));
    VJ_CHECK(vi.state().active_mode == ViMode::Pal50Interlaced);
    VJ_CHECK(vi.state().timing.total_lines == 625u);
    VJ_CHECK(vi.state().timing.active_lines == 528u);
    VJ_CHECK(std::fabs(vi.state().timing.refresh_hz - 50.0) < 0.001);
    VJ_CHECK(vi.state().fb_height == 528u);

    // 5. Switch to EURGB60 Progressive (480p, DTV connected -> progressive active, field stays 0)
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIGetDTVStatus, &vi, 0u, 0u, rc));
    VJ_CHECK(rc == 1);
    const uint32_t prog_dims = (640u << 16u) | 480u;
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIConfigure, &vi, 4u, prog_dims, rc));
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaVIFlush, &vi, 0u, 0u, rc));
    VJ_CHECK(vi.state().active_mode == ViMode::Pal60Progressive);
    VJ_CHECK(vi.state().timing.progressive);
    VJ_CHECK(vi.state().timing.vi_tv_format == 5u);
    VJ_CHECK(vi.get_current_field_even_odd() == 0u && vi.get_next_field() == 0u);

    // Disconnect DTV cable -> automatically clamps to interlaced
    vi.vi_set_dtv_connected(false);
    VJ_CHECK(vi.get_dtv_status() == 0u);
    VJ_CHECK(!vi.state().timing.progressive);
    VJ_CHECK(vi.state().active_mode == ViMode::Pal60Interlaced);

    // 6. OSSync / OSLink / OSReboot lifted hooks
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaOSInitSystemCall, &vi, 0u, 0u, rc));
    VJ_CHECK(vi.state().syscall_initialized);
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaOSModuleInit, &vi, 0u, 0u, rc));
    VJ_CHECK(vi.state().os_module_init_done);
    VJ_CHECK(registry.dispatch(VjLiftSdkViVideoOut::kVaOSReboot, &vi, 0x00000001u, 0u, rc));
    VJ_CHECK(vi.state().reboot_requested && vi.state().reboot_reset_code == 1u && vi.state().black_screen);

    std::cout << "test_lift_sdk_vi_video_out: "
              << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
