#include "../../src/launcher/vj_v8_launcher_settings_model.hpp"

#include <cassert>
#include <filesystem>
#include <iostream>

int main() {
    using namespace vj;

    const auto defaults = VjV8LauncherSettingsModel::make_clean_defaults();
    assert(defaults.iso_path.empty()); // Rule 1
    assert(defaults.fps_lock == 60u);
    assert(!defaults.playability_guard_opt_in);
    assert(VjV8LauncherSettingsModel::validate(defaults).valid);

    VjV8LauncherSettings custom = defaults;
    custom.backend = VjV8RenderBackend::D3D11;
    custom.aspect = VjV8AspectMode::Aspect21x9;
    custom.resolution_scale = 4u;
    custom.fxaa_enabled = false;
    custom.input_preset = VjV8InputPreset::ModernActionGamepad;
    custom.playability_guard_opt_in = true;
    custom.locale = VjV8LocaleCode::JaJP;
    custom.iso_path = "sample_user_disc.iso";

    const std::filesystem::path tmp_path = std::filesystem::temp_directory_path() / "vj_v8_settings_test.json";
    {
        assert(VjV8LauncherSettingsModel::save_to_file(tmp_path.string(), custom));
        VjV8LauncherSettings loaded{};
        assert(VjV8LauncherSettingsModel::load_from_file(tmp_path.string(), loaded));
        assert(loaded.backend == VjV8RenderBackend::D3D11);
        assert(loaded.aspect == VjV8AspectMode::Aspect21x9);
        assert(loaded.resolution_scale == 4u);
        assert(!loaded.fxaa_enabled);
        assert(loaded.input_preset == VjV8InputPreset::ModernActionGamepad);
        assert(loaded.playability_guard_opt_in);
        assert(loaded.locale == VjV8LocaleCode::JaJP);
        assert(loaded.iso_path == "sample_user_disc.iso");
    }
    std::error_code ec;
    std::filesystem::remove(tmp_path, ec);

    // Invalid scale must fail validation
    VjV8LauncherSettings bad = defaults;
    bad.resolution_scale = 8u;
    assert(!VjV8LauncherSettingsModel::validate(bad).valid);

    std::cout << "[PASS] test_v8_launcher_settings_model (all checks OK)\n";
    return 0;
}
