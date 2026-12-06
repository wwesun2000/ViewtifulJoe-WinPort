#include "runtime/vj_host_input_ergonomics_adapter.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_pass_count = 0;
int g_fail_count = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass_count;
    } else {
        ++g_fail_count;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

uint32_t read_be32(const uint8_t* ptr) noexcept {
    return (static_cast<uint32_t>(ptr[0]) << 24u) |
           (static_cast<uint32_t>(ptr[1]) << 16u) |
           (static_cast<uint32_t>(ptr[2]) << 8u)  |
           static_cast<uint32_t>(ptr[3]);
}

} // namespace

int main() {
    using namespace vj::runtime;

    VjHostInputErgonomicsAdapter adapter;

    // 1. Hot-apply launcher ControllerRemapModel (curve + threshold)
    vj::launcher::ControllerRemapModel remap;
    remap.apply_preset(vj::launcher::InputPresetKind::TypeB_Swapped);
    vj::launcher::StickCurveConfig sc{};
    sc.shape = vj::launcher::DeadzoneShape::Radial;
    sc.inner_deadzone = 0.10f;
    sc.outer_deadzone = 0.95f;
    sc.response_exponent = 2.0f;
    remap.set_stick_curve(sc);

    vj::launcher::TriggerCurveConfig tc{};
    tc.actuation_threshold = 0.50f;
    remap.set_trigger_curve(tc);

    VJ_CHECK(adapter.hot_apply_remap_model(remap));
    VJ_CHECK(adapter.hot_applies_count() == 1ull);
    VJ_CHECK(adapter.input_mapper().settings().preset == ControlSchemePreset::BumperVfx);
    VJ_CHECK(std::fabs(adapter.macro_binder(0u).active_profile().stick_exponent - 2.0f) < 1e-4f);

    // 2. Configure Toggle-Slow + 1-key Zoom+Slow macro profile on Port 0
    MacroBindProfile prof{};
    prof.name = "ergo_toggle";
    prof.slow_mode = MacroBindTriggerMode::Toggle;
    prof.mach_mode = MacroBindTriggerMode::Hold;
    prof.zoom_mode = MacroBindTriggerMode::Hold;
    prof.enable_zoom_slow_macro = true;
    prof.stick_deadzone = 0.10f;
    prof.stick_exponent = 2.0f;
    prof.trigger_threshold = 128u;
    VJ_CHECK(adapter.set_port_macro_profile(0u, prof, true));
    VJ_CHECK(adapter.macro_binder(0u).active_profile().name == "ergo_toggle");

    std::vector<uint8_t> mem1(0x1000u, uint8_t{0});
    constexpr size_t kPort0Off = 0x0200u;

    // 3. Frame 1: Press LB (Slow under TypeB_Swapped / BumperVfx) -> Toggle-Slow latches ON + Port 0 MEM1 writeback
    InputErgoFrameInput f1{};
    f1.ports[0].connected = true;
    f1.ports[0].xinput.connected = true;
    f1.ports[0].xinput.buttons = static_cast<uint16_t>(xinput_button::kA | xinput_button::kLeftShoulder);
    f1.ports[0].xinput.thumb_lx = 32767;
    f1.ports[0].xinput.thumb_ly = 32767; // Diagonal full tilt -> octagonal PADClamp test
    f1.ports[1].connected = true;
    f1.ports[1].xinput.connected = true;
    f1.ports[1].xinput.buttons = xinput_button::kB;
    f1.mem1_buffer = std::span<uint8_t>(mem1);
    f1.port0_mem1_offset = kPort0Off;
    f1.write_port0_mem1 = true;

    const InputErgoFrameOutput o1 = adapter.step_frame(f1);
    VJ_CHECK(o1.frame_index == 1ull);
    VJ_CHECK(o1.connected_ports == 2u);
    VJ_CHECK(o1.port0_mem1_written);
    VJ_CHECK(o1.ports[0].latches.slow_latched);
    VJ_CHECK((o1.ports[0].macro_pad.buttons & kMacroBindBtnL) != 0u);
    VJ_CHECK((o1.ports[0].edges.held & gc_button::kA) != 0u);
    VJ_CHECK((o1.ports[0].edges.held & kMacroBindBtnL) != 0u);
    VJ_CHECK((o1.ports[0].edges.trig & kMacroBindBtnL) != 0u);

    // Verify MEM1 big-endian Port0PadView mirror matches edges.held & edges.trig
    VJ_CHECK(read_be32(mem1.data() + kPort0Off) == o1.ports[0].edges.held);
    VJ_CHECK(read_be32(mem1.data() + kPort0Off + 4u) == o1.ports[0].edges.trig);

    // Verify octagonal PADClamp constrained full diagonal (stick_x + stick_y <= max + xy)
    const SiPadCtrlClampRegion& reg = adapter.si_pad().clamp_region();
    VJ_CHECK(o1.ports[0].clamped_status.stick_x > 0);
    VJ_CHECK(o1.ports[0].clamped_status.stick_y > 0);
    VJ_CHECK(o1.ports[0].clamped_status.stick_x <= reg.max_stick);
    VJ_CHECK(o1.ports[0].clamped_status.stick_y <= reg.max_stick);
    VJ_CHECK(static_cast<int>(o1.ports[0].clamped_status.stick_x) +
             static_cast<int>(o1.ports[0].clamped_status.stick_y) <=
             static_cast<int>(reg.xy_stick) * 2 + 2);

    // 4. Frame 2: Release LB -> Toggle-Slow stays latched ON
    InputErgoFrameInput f2{};
    f2.ports[0].connected = true;
    f2.ports[0].xinput.connected = true;
    f2.ports[0].xinput.buttons = 0u;
    f2.mem1_buffer = std::span<uint8_t>(mem1);
    f2.port0_mem1_offset = kPort0Off;
    const InputErgoFrameOutput o2 = adapter.step_frame(f2);
    VJ_CHECK(o2.ports[0].latches.slow_latched);
    VJ_CHECK((o2.ports[0].edges.held & kMacroBindBtnL) != 0u);
    VJ_CHECK((o2.ports[0].edges.trig & kMacroBindBtnL) == 0u);
    VJ_CHECK((o2.ports[0].edges.release & gc_button::kA) != 0u);
    VJ_CHECK(read_be32(mem1.data() + kPort0Off + 8u) == o2.ports[0].edges.release);

    // 5. Frame 3: Press LB again -> Toggle-Slow latches OFF
    InputErgoFrameInput f3 = f2;
    f3.ports[0].xinput.buttons = xinput_button::kLeftShoulder;
    const InputErgoFrameOutput o3 = adapter.step_frame(f3);
    VJ_CHECK(!o3.ports[0].latches.slow_latched);
    VJ_CHECK((o3.ports[0].edges.held & kMacroBindBtnL) == 0u);
    VJ_CHECK((o3.ports[0].edges.release & kMacroBindBtnL) != 0u);

    // 6. Frame 4: 1-key Zoom+Slow macro sets both Z and L + full trigger_l simultaneously
    InputErgoFrameInput f4 = f2;
    f4.ports[0].macro_zoom_slow_pressed = true;
    const InputErgoFrameOutput o4 = adapter.step_frame(f4);
    VJ_CHECK((o4.ports[0].macro_pad.buttons & kMacroBindBtnZ) != 0u);
    VJ_CHECK((o4.ports[0].macro_pad.buttons & kMacroBindBtnL) != 0u);
    VJ_CHECK(o4.ports[0].macro_pad.trigger_l >= 220u);
    VJ_CHECK((o4.ports[0].edges.held & kMacroBindBtnZ) != 0u);
    VJ_CHECK((o4.ports[0].edges.held & kMacroBindBtnL) != 0u);

    // 7. Frame 5: Stick curve exponent=2.0 attenuates mid-tilt more than linear
    InputErgoFrameInput f5 = f2;
    f5.ports[0].xinput.thumb_lx = 16384; // ~0.5 raw
    const InputErgoFrameOutput o5 = adapter.step_frame(f5);
    VJ_CHECK(o5.ports[0].macro_pad.stick_x > 0.0f);
    VJ_CHECK(o5.ports[0].macro_pad.stick_x < 0.45f);

    // 8. Verify conflict-containing remap model is cleanly rejected
    vj::launcher::ControllerRemapModel bad_remap;
    bad_remap.set_keyboard_bind(vj::launcher::GcAction::JumpA, 0x41u);
    bad_remap.set_keyboard_bind(vj::launcher::GcAction::BombB, 0x41u);
    VJ_CHECK(bad_remap.has_conflicts());
    VJ_CHECK(!adapter.hot_apply_remap_model(bad_remap));
    VJ_CHECK(adapter.hot_applies_count() == 1ull);

    std::cout << "test_host_input_ergonomics_adapter: " << g_pass_count
              << " passed, " << g_fail_count << " failed.\n";
    return (g_fail_count == 0) ? 0 : 1;
}
