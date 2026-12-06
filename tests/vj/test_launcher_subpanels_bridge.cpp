// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for VjLauncherSubpanelsBridge
// (DEC-004 Strictly Static Multi-Tab State Machine & Conflict-Free JSON Tests)
// ============================================================================

#include "launcher/vj_launcher_subpanels_bridge.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::launcher::FocusNavDirection;
using vj::launcher::GcAction;
using vj::launcher::InputPresetKind;
using vj::launcher::LauncherSubpanelTab;
using vj::launcher::StickCurveConfig;
using vj::launcher::SubpanelSyncResult;
using vj::launcher::TrainerToggleState;
using vj::launcher::TriggerCurveConfig;
using vj::launcher::VjLauncherSubpanelsBridge;

void test_multi_tab_state_machine_and_focus_navigation() {
    VjLauncherSubpanelsBridge bridge("config/test_launcher_subpanels.json");

    VJ_CHECK(bridge.active_tab() == LauncherSubpanelTab::General);
    VJ_CHECK(bridge.cycle_tab(+1) == LauncherSubpanelTab::InputRemap);
    VJ_CHECK(bridge.cycle_tab(+1) == LauncherSubpanelTab::CheatsAndUnlocks);
    VJ_CHECK(bridge.cycle_tab(+1) == LauncherSubpanelTab::General);
    VJ_CHECK(bridge.cycle_tab(-1) == LauncherSubpanelTab::CheatsAndUnlocks);

    // Keyboard focus navigation on CheatsAndUnlocks tab
    bridge.set_focused_item_index(0u);
    VJ_CHECK(bridge.focused_item_index() == 0u);
    VJ_CHECK(bridge.navigate_focus(FocusNavDirection::Next) == 1u);
    VJ_CHECK(bridge.navigate_focus(FocusNavDirection::Prev) == 0u);
    VJ_CHECK(bridge.navigate_focus(FocusNavDirection::Last) == bridge.current_tab_item_count() - 1u);
    VJ_CHECK(bridge.navigate_focus(FocusNavDirection::First) == 0u);

    // Keyboard focus navigation on InputRemap tab
    bridge.set_active_tab(LauncherSubpanelTab::InputRemap);
    VJ_CHECK(bridge.current_tab_item_count() == VjLauncherSubpanelsBridge::kRemapBaseFocusItems);
    VJ_CHECK(bridge.navigate_focus(FocusNavDirection::Down) == 1u);
    VJ_CHECK(bridge.navigate_focus(FocusNavDirection::Up) == 0u);
}

void test_conflict_detection_blocks_serialization() {
    VjLauncherSubpanelsBridge bridge{};
    bridge.remap().apply_preset(InputPresetKind::TypeA_Classic);

    // Deliberately create a duplicate keyboard VK conflict
    const uint32_t jump_vk = bridge.remap().binding_for(GcAction::JumpA).keyboard_vk;
    VJ_CHECK(bridge.remap().set_keyboard_bind(GcAction::KickX, jump_vk));

    const SubpanelSyncResult bad = bridge.validate_and_serialize_json();
    VJ_CHECK(!bad.ok);
    VJ_CHECK(bad.has_input_conflicts);
    VJ_CHECK(!bad.conflicts.empty());
    VJ_CHECK(bad.serialized_json.empty());

    // Resolve conflict by restoring clean preset
    bridge.remap().apply_preset(InputPresetKind::TypeB_Swapped);
    const SubpanelSyncResult good = bridge.validate_and_serialize_json();
    VJ_CHECK(good.ok);
    VJ_CHECK(!good.has_input_conflicts);
    VJ_CHECK(good.conflicts.empty());
    VJ_CHECK(!good.serialized_json.empty());
}

void test_json_roundtrip_and_runtime_config_sync() {
    VjLauncherSubpanelsBridge src{};
    src.set_active_tab(LauncherSubpanelTab::CheatsAndUnlocks);
    src.remap().apply_preset(InputPresetKind::TypeC_Modern);

    StickCurveConfig stick{};
    stick.inner_deadzone = 0.22f;
    stick.outer_deadzone = 0.94f;
    stick.response_exponent = 1.4f;
    src.remap().set_stick_curve(stick);

    TriggerCurveConfig trig{};
    trig.actuation_threshold = 0.25f;
    src.remap().set_trigger_curve(trig);

    TrainerToggleState tr{};
    tr.god_mode = true;
    tr.infinite_vfx = true;
    tr.unlock_all_characters = true;
    tr.enable_gecko_engine = true;
    src.cheats().set_toggles(tr);

    std::string cheat_err;
    VJ_CHECK(src.cheats().add_user_cheat(
        "vfx_test",
        "Synthetic MEM1 Test Write",
        "04004000 00000001",
        true,
        cheat_err
    ));

    src.sync_subpanels_to_runtime_config();
    VJ_CHECK(src.launcher().config().cheat_god_mode);
    VJ_CHECK(src.launcher().config().cheat_infinite_energy);
    VJ_CHECK(src.launcher().config().cheat_unlock_all);
    VJ_CHECK(std::fabs(src.launcher().config().left_stick_deadzone - 0.22f) < 0.001f);
    VJ_CHECK(std::fabs(src.launcher().config().trigger_threshold - 0.25f) < 0.001f);

    const SubpanelSyncResult ser = src.validate_and_serialize_json();
    VJ_CHECK(ser.ok);
    VJ_CHECK(!ser.serialized_json.empty());

    VjLauncherSubpanelsBridge dst{};
    std::string err;
    VJ_CHECK(dst.deserialize_json(ser.serialized_json, err));
    VJ_CHECK(err.empty());
    VJ_CHECK(dst.active_tab() == LauncherSubpanelTab::CheatsAndUnlocks);
    VJ_CHECK(dst.remap().active_preset() == InputPresetKind::TypeC_Modern);
    VJ_CHECK(dst.cheats().toggles().god_mode);
    VJ_CHECK(dst.cheats().toggles().infinite_vfx);
    VJ_CHECK(dst.cheats().collect_active_writes().size() == 1u);

    dst.reset_all();
    VJ_CHECK(dst.active_tab() == LauncherSubpanelTab::General);
    VJ_CHECK(!dst.cheats().toggles().god_mode);
    VJ_CHECK(dst.cheats().collect_active_writes().empty());
}

} // namespace

int main() {
    test_multi_tab_state_machine_and_focus_navigation();
    test_conflict_detection_blocks_serialization();
    test_json_roundtrip_and_runtime_config_sync();

    if (g_failures != 0) {
        std::cerr << "test_launcher_subpanels_bridge FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_launcher_subpanels_bridge PASSED (all 3 test suites).\n";
    return EXIT_SUCCESS;
}
