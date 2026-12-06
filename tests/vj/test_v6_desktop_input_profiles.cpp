#include "../../src/launcher/vj_v6_desktop_input_profiles.hpp"

#include <cassert>
#include <filesystem>
#include <iostream>

namespace {

void test_all_four_presets_are_valid() {
    const vj::VjV6InputPresetKind presets[] = {
        vj::VjV6InputPresetKind::GameCubeClassicGamepad,
        vj::VjV6InputPresetKind::ModernActionGamepad,
        vj::VjV6InputPresetKind::KeyboardActionWASD,
        vj::VjV6InputPresetKind::KeyboardArrowClassic
    };
    for (auto kind : presets) {
        const auto profile = vj::VjV6DesktopInputProfiles::make_preset(kind);
        const auto rep = vj::VjV6DesktopInputProfiles::validate_profile(profile);
        assert(rep.valid);
        assert(rep.missing_actions.empty());
        assert(rep.conflict_messages.empty());
    }
}

void test_conflict_and_missing_detection() {
    auto profile = vj::VjV6DesktopInputProfiles::make_preset(vj::VjV6InputPresetKind::KeyboardActionWASD);
    // Duplicate key collision between Punch and Kick
    profile.bindings[static_cast<size_t>(vj::VjV6GameAction::Kick)].primary_code = "KEY_J";
    // Missing Jump binding
    profile.bindings[static_cast<size_t>(vj::VjV6GameAction::Jump)].primary_code.clear();

    const auto rep = vj::VjV6DesktopInputProfiles::validate_profile(profile);
    assert(!rep.valid);
    assert(rep.missing_actions.size() == 1u);
    assert(rep.conflict_messages.size() == 1u);
}

void test_json_and_file_roundtrip_with_handle_hygiene() {
    const auto orig = vj::VjV6DesktopInputProfiles::make_preset(vj::VjV6InputPresetKind::ModernActionGamepad);
    const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "vj_v6_test_input_profile.json";

    assert(vj::VjV6DesktopInputProfiles::save_profile_file(tmp.string(), orig));

    vj::VjV6InputProfile loaded{};
    assert(vj::VjV6DesktopInputProfiles::load_profile_file(tmp.string(), loaded));
    assert(loaded.profile_name == orig.profile_name);
    assert(loaded.is_gamepad == orig.is_gamepad);
    assert(loaded.bindings[static_cast<size_t>(vj::VjV6GameAction::SlowL)].primary_code == "PAD_LT");
    assert(loaded.bindings[static_cast<size_t>(vj::VjV6GameAction::ZoomZ)].primary_code == "PAD_RB");

    // Stream handles are already closed inside save/load helpers before remove()
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    assert(!ec);
}

} // namespace

int main() {
    test_all_four_presets_are_valid();
    test_conflict_and_missing_detection();
    test_json_and_file_roundtrip_with_handle_hygiene();
    std::cout << "[PASS] test_v6_desktop_input_profiles (all assertions passed)\n";
    return 0;
}
