#include "vj_launcher_first_run_wizard.hpp"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL line " << line << ": " << expr << '\n';
    }
}

#define CHECK(x) check((x), #x, __LINE__)

bool write_synthetic_header(const std::filesystem::path& p, const char* game_id, bool valid_magic) {
    std::array<uint8_t, 32> buf{};
    for (std::size_t i = 0u; i < 6u; ++i) {
        buf[i] = static_cast<uint8_t>(game_id[i]);
    }
    if (valid_magic) {
        buf[28u] = 0xC2u;
        buf[29u] = 0x33u;
        buf[30u] = 0x9Fu;
        buf[31u] = 0x3Du;
    }
    {
        std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        ofs.write(reinterpret_cast<const char*>(buf.data()),
                  static_cast<std::streamsize>(buf.size()));
        ofs.flush();
    } // stream strictly closed
    return true;
}

} // namespace

int main() {
    using namespace vj::launcher;
    namespace fs = std::filesystem;

    // 1. DEC-004 zero-motion static compliance
    constexpr auto comp = VjLauncherFirstRunWizard::static_compliance();
    CHECK(comp.zero_motion_static_only);
    CHECK(!comp.uses_timers);
    CHECK(!comp.uses_animations);
    CHECK(!comp.uses_win32_headers);

    // 2. Step gating without valid ISO
    VjLauncherFirstRunWizard wizard;
    CHECK(wizard.current_step() == WizardStep::Step1SelectLegalIso);
    CHECK(!wizard.can_advance());
    CHECK(!wizard.can_go_back());
    CHECK(!wizard.can_launch());
    CHECK(!wizard.next_step());
    CHECK(!wizard.jump_to_step(WizardStep::Step2DisplayBackend));
    CHECK(!wizard.jump_to_step(WizardStep::Step3ControlsLanguage));
    CHECK(wizard.current_step() == WizardStep::Step1SelectLegalIso);

    // 3. Synthetic header files under temp_directory_path()
    const auto stamp = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const fs::path root = fs::temp_directory_path() / ("vj_work65_wizard_" + std::to_string(stamp));
    std::error_code ec;
    fs::create_directories(root, ec);
    CHECK(!ec);

    const fs::path bad_magic_file = root / "bad_magic.bin";
    const fs::path bad_gid_file   = root / "bad_gid.bin";
    const fs::path valid_jp_file  = root / "synthetic_gvfj08.bin";
    const fs::path template_file  = root / "game_settings.template.json";

    CHECK(write_synthetic_header(bad_magic_file, "GVFJ08", false));
    CHECK(write_synthetic_header(bad_gid_file,   "GALE01", true));
    CHECK(write_synthetic_header(valid_jp_file,  "GVFJ08", true));

    // Invalid magic rejected
    const auto v_bad_magic = wizard.select_and_validate_iso_file(bad_magic_file);
    CHECK(!v_bad_magic.valid);
    CHECK(!wizard.can_advance());
    CHECK(!wizard.can_launch());

    // Wrong GameID rejected
    const auto v_bad_gid = wizard.select_and_validate_iso_file(bad_gid_file);
    CHECK(!v_bad_gid.valid);
    CHECK(!wizard.can_advance());

    // Valid GVFJ08 header unlocks Step 2 and Step 3
    const auto v_ok = wizard.select_and_validate_iso_file(valid_jp_file);
    CHECK(v_ok.valid);
    CHECK(v_ok.game_id == "GVFJ08");
    CHECK(v_ok.sweet_mode_detected);
    CHECK(wizard.can_advance());
    CHECK(!wizard.can_launch()); // Still on Step 1

    // 4. Static Back/Next and Direct Jump transitions
    CHECK(wizard.next_step());
    CHECK(wizard.current_step() == WizardStep::Step2DisplayBackend);
    CHECK(wizard.can_go_back());
    CHECK(!wizard.can_launch());

    wizard.set_display_settings(WizardDisplaySettings{2560u, 1440u, 4u, WizardBackendChoice::Vulkan13, true});
    CHECK(wizard.next_step());
    CHECK(wizard.current_step() == WizardStep::Step3ControlsLanguage);
    CHECK(wizard.can_launch());
    CHECK(!wizard.next_step()); // Already at final step

    wizard.set_controls_language(WizardControlsLanguage{WizardInputPreset::XInputController, "zh_CN"});
    CHECK(wizard.prev_step());
    CHECK(wizard.current_step() == WizardStep::Step2DisplayBackend);
    CHECK(wizard.jump_to_step(WizardStep::Step3ControlsLanguage));
    CHECK(wizard.current_step() == WizardStep::Step3ControlsLanguage);
    CHECK(wizard.can_launch());

    // 5. Clean game_settings.template.json isolation (iso_path ALWAYS "")
    std::string err;
    CHECK(wizard.write_template_file(template_file, err));
    CHECK(err.empty());

    std::string template_content;
    {
        std::ifstream ifs(template_file, std::ios::binary);
        std::ostringstream oss;
        oss << ifs.rdbuf();
        template_content = oss.str();
    } // stream closed
    CHECK(template_content.find("\"iso_path\": \"\"") != std::string::npos);
    CHECK(template_content.find("synthetic_gvfj08.bin") == std::string::npos);
    CHECK(template_content.find("\"backend\": \"vulkan\"") != std::string::npos);
    CHECK(template_content.find("\"ui_locale\": \"zh_CN\"") != std::string::npos);

    // Local user settings JSON DOES contain validated local iso_path
    const std::string user_json = wizard.export_user_settings_json();
    CHECK(user_json.find("synthetic_gvfj08.bin") != std::string::npos);
    CHECK(user_json.find("\"game_id\": \"GVFJ08\"") != std::string::npos);

    // Clearing ISO resets back to Step 1 and locks Launch again
    wizard.clear_iso_selection();
    CHECK(wizard.current_step() == WizardStep::Step1SelectLegalIso);
    CHECK(!wizard.can_launch());

    // Clean up temp files (all streams strictly closed)
    fs::remove_all(root, ec);
    CHECK(!fs::exists(root, ec));

    std::cout << "VjLauncherFirstRunWizard tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 24) ? 0 : 1;
}
