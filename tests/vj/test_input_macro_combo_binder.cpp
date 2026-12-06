#include "runtime/vj_input_macro_combo_binder.hpp"

#include <cmath>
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

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_toggle_latch_and_zoom_slow_macro() {
    using namespace vj::runtime;
    VjInputMacroComboBinder binder;

    MacroBindProfile acc{};
    acc.name = "accessible";
    acc.slow_mode = MacroBindTriggerMode::Toggle;
    acc.mach_mode = MacroBindTriggerMode::Toggle;
    acc.zoom_mode = MacroBindTriggerMode::Hold;
    acc.enable_zoom_slow_macro = true;
    binder.add_or_update_profile(acc);
    CHECK(binder.select_profile("accessible"));
    CHECK(!binder.select_profile("nonexistent"));
    CHECK(binder.profile_count() == 2u);

    // Rising edge on L toggles Slow ON
    MacroBindPadState in{};
    in.trigger_l = 200u;
    auto o1 = binder.process_frame(in);
    CHECK((o1.buttons & kMacroBindBtnL) != 0u);
    CHECK(o1.trigger_l >= 220u);
    CHECK(binder.latch_state().slow_latched);

    // Releasing L keeps Slow latched ON
    in.trigger_l = 0u;
    auto o2 = binder.process_frame(in);
    CHECK((o2.buttons & kMacroBindBtnL) != 0u);
    CHECK(binder.latch_state().slow_latched);

    // Pressing R toggles Mach ON and automatically clears Slow latch
    in.trigger_r = 210u;
    auto o3 = binder.process_frame(in);
    CHECK(binder.latch_state().mach_latched);
    CHECK(!binder.latch_state().slow_latched);
    CHECK((o3.buttons & kMacroBindBtnR) != 0u);
    CHECK((o3.buttons & kMacroBindBtnL) == 0u);

    // Pressing R again (after release) toggles Mach OFF
    in.trigger_r = 0u;
    (void)binder.process_frame(in);
    in.trigger_r = 210u;
    auto o4 = binder.process_frame(in);
    CHECK(!binder.latch_state().mach_latched);
    CHECK((o4.buttons & kMacroBindBtnR) == 0u);
    CHECK(o4.trigger_r == 0u);

    // 1-key Zoom+Slow macro activates both Z and L, then clears cleanly on release
    in.trigger_r = 0u;
    in.macro_zoom_slow = true;
    auto om1 = binder.process_frame(in);
    CHECK((om1.buttons & kMacroBindBtnL) != 0u);
    CHECK((om1.buttons & kMacroBindBtnZ) != 0u);
    CHECK(om1.trigger_l >= 220u);

    in.macro_zoom_slow = false;
    auto om2 = binder.process_frame(in);
    CHECK((om2.buttons & kMacroBindBtnL) == 0u);
    CHECK((om2.buttons & kMacroBindBtnZ) == 0u);
}

void test_curve_monotonicity_and_profile_serialization() {
    using namespace vj::runtime;

    // Inside deadzone -> 0.0
    CHECK(VjInputMacroComboBinder::apply_stick_curve(0.10f, 0.15f, 2.0f) == 0.0f);
    CHECK(VjInputMacroComboBinder::apply_stick_curve(-0.10f, 0.15f, 2.0f) == 0.0f);

    // Full deflection -> +/-1.0
    CHECK(std::fabs(VjInputMacroComboBinder::apply_stick_curve(1.0f, 0.15f, 2.0f) - 1.0f) < 1e-5f);
    CHECK(std::fabs(VjInputMacroComboBinder::apply_stick_curve(-1.0f, 0.15f, 2.0f) - (-1.0f)) < 1e-5f);

    // Strict monotonicity across [0.2 .. 1.0]
    float prev = 0.0f;
    bool mono = true;
    for (int i = 2; i <= 10; ++i) {
        const float x = static_cast<float>(i) * 0.1f;
        const float y = VjInputMacroComboBinder::apply_stick_curve(x, 0.15f, 1.8f);
        if (y <= prev) mono = false;
        prev = y;
    }
    CHECK(mono);

    // Profile serialization roundtrip
    MacroBindProfile p{};
    p.name = "speedrun_vfx";
    p.slow_mode = MacroBindTriggerMode::Toggle;
    p.mach_mode = MacroBindTriggerMode::Hold;
    p.zoom_mode = MacroBindTriggerMode::Toggle;
    p.enable_zoom_slow_macro = false;
    p.stick_deadzone = 0.08f;
    p.stick_exponent = 1.25f;
    p.trigger_threshold = 96u;

    const std::string ini = VjInputMacroComboBinder::serialize_profile(p);
    MacroBindProfile out{};
    CHECK(VjInputMacroComboBinder::deserialize_profile(ini, out));
    CHECK(out.name == "speedrun_vfx");
    CHECK(out.slow_mode == MacroBindTriggerMode::Toggle);
    CHECK(out.mach_mode == MacroBindTriggerMode::Hold);
    CHECK(out.zoom_mode == MacroBindTriggerMode::Toggle);
    CHECK(!out.enable_zoom_slow_macro);
    CHECK(std::fabs(out.stick_deadzone - 0.08f) < 1e-4f);
    CHECK(std::fabs(out.stick_exponent - 1.25f) < 1e-4f);
    CHECK(out.trigger_threshold == 96u);
    CHECK(!VjInputMacroComboBinder::deserialize_profile("invalid_no_name=1\n", out));
}

} // namespace

int main() {
    test_toggle_latch_and_zoom_slow_macro();
    test_curve_monotonicity_and_profile_serialization();

    std::cout << "VjInputMacroComboBinder tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
