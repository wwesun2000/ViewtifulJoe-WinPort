#include "vj_controller_remap_model.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

void test_radial_vs_axial_deadzone_and_vfx_trigger_curve() {
    using namespace vj::launcher;

    StickCurveConfig radial{};
    radial.shape             = DeadzoneShape::Radial;
    radial.inner_deadzone    = 0.20f;
    radial.outer_deadzone    = 0.90f;
    radial.response_exponent = 1.0f;

    // Inside radial circle: (0.12, 0.12) -> hypot ~ 0.17 < 0.20 -> deadzoned to 0
    const auto r_in = ControllerRemapModel::evaluate_stick(0.12f, 0.12f, radial);
    VJ_CHECK(!r_in.active && r_in.x == 0.0f && r_in.y == 0.0f);

    // Outside radial circle: (0.55, 0.0) -> (0.55 - 0.20) / (0.90 - 0.20) = 0.50
    const auto r_mid = ControllerRemapModel::evaluate_stick(0.55f, 0.0f, radial);
    VJ_CHECK(r_mid.active && std::abs(r_mid.x - 0.50f) < 1e-4f && r_mid.y == 0.0f);

    // Axial deadzone keeps X active while zeroing small Y drift
    StickCurveConfig axial = radial;
    axial.shape = DeadzoneShape::Axial;
    const auto a_res = ControllerRemapModel::evaluate_stick(0.55f, 0.10f, axial);
    VJ_CHECK(a_res.active && std::abs(a_res.x - 0.50f) < 1e-4f && a_res.y == 0.0f);

    // VFX Slow/Mach trigger ramp
    TriggerCurveConfig trig{};
    trig.actuation_threshold  = 0.20f;
    trig.full_press_threshold = 0.90f;
    trig.curve_gamma          = 1.0f;
    const auto t_off  = ControllerRemapModel::evaluate_trigger(0.15f, trig);
    const auto t_half = ControllerRemapModel::evaluate_trigger(0.55f, trig);
    const auto t_full = ControllerRemapModel::evaluate_trigger(0.95f, trig);
    VJ_CHECK(!t_off.digital_pressed && t_off.analog == 0.0f);
    VJ_CHECK(t_half.digital_pressed && std::abs(t_half.analog - 0.50f) < 1e-4f);
    VJ_CHECK(t_full.digital_pressed && std::abs(t_full.analog - 1.0f) < 1e-4f);
}

void test_presets_conflict_detection_and_roundtrip() {
    using namespace vj::launcher;

    ControllerRemapModel model;
    for (auto p : { InputPresetKind::TypeA_Classic, InputPresetKind::TypeB_Swapped, InputPresetKind::TypeC_Modern }) {
        model.apply_preset(p);
        VJ_CHECK(!model.has_conflicts());
    }

    // Create deliberate keyboard & XInput conflicts
    model.apply_preset(InputPresetKind::TypeA_Classic);
    const uint32_t jump_vk = model.binding_for(GcAction::JumpA).keyboard_vk;
    VJ_CHECK(model.set_keyboard_bind(GcAction::PunchY, jump_vk));
    VJ_CHECK(model.active_preset() == InputPresetKind::Custom);
    const auto conflicts = model.detect_conflicts();
    VJ_CHECK(conflicts.size() == 1u && !conflicts[0].is_xinput && conflicts[0].host_code == jump_vk);

    // Serialize & deserialize roundtrip preserves Custom preset, curves, and bindings
    StickCurveConfig sc{};
    sc.shape = DeadzoneShape::Axial;
    sc.inner_deadzone = 0.22f;
    model.set_stick_curve(sc);
    const std::string text = model.serialize_text();

    ControllerRemapModel restored;
    VJ_CHECK(restored.deserialize_text(text));
    VJ_CHECK(restored.active_preset() == InputPresetKind::Custom);
    VJ_CHECK(restored.stick_curve().shape == DeadzoneShape::Axial);
    VJ_CHECK(std::abs(restored.stick_curve().inner_deadzone - 0.22f) < 1e-4f);
    VJ_CHECK(restored.detect_conflicts().size() == 1u);

    // Malformed text rejected cleanly
    VJ_CHECK(!restored.deserialize_text("garbage_without_equals"));
}

} // namespace

int main() {
    test_radial_vs_axial_deadzone_and_vfx_trigger_curve();
    test_presets_conflict_detection_and_roundtrip();

    std::cout << "test_controller_remap_model: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
