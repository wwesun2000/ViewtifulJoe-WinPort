#include "vj_cheat_and_unlock_panel.hpp"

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

void test_gecko_validation_and_mem1_bounds_rejection() {
    using namespace vj::launcher;

    // Valid 32-bit, 16-bit, and 8-bit MEM1 RAM write codes
    const std::string valid_block =
        "# User-supplied synthetic test codes\n"
        "04123450 000F423F\n"
        "02123456 00000064\n"
        "00123459 00000001\n";
    const auto ok = VjCheatAndUnlockModel::validate_gecko_code_block(valid_block);
    VJ_CHECK(ok.ok);
    VJ_CHECK(ok.lines.size() == 3u);
    VJ_CHECK(ok.lines[0].width == GeckoWriteWidth::Write32 && ok.lines[0].mem1_offset == 0x00123450u);
    VJ_CHECK(ok.lines[1].width == GeckoWriteWidth::Write16 && ok.lines[1].mem1_offset == 0x00123456u);
    VJ_CHECK(ok.lines[2].width == GeckoWriteWidth::Write8  && ok.lines[2].mem1_offset == 0x00123459u);

    // Reject below safe MEM1 floor (< 0x00003100 kernel vector region)
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("04000100 12345678").ok);

    // Reject above 24 MiB MEM1 ceiling (>= 0x01800000)
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("05800000 12345678").ok);
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("05FFFFFC 12345678").ok);

    // Reject unsafe ASM injection / non-RAM opcodes (C2 / C0 / 06)
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("C2123450 00000002").ok);
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("06123450 00000008").ok);

    // Reject misaligned 32-bit or 16-bit writes
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("04123452 12345678").ok);
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("02123453 00001234").ok);

    // Reject malformed hex length / syntax
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("041234 12345678").ok);
    VJ_CHECK(!VjCheatAndUnlockModel::validate_gecko_code_block("ZZZZZZZZ 12345678").ok);
}

void test_trainer_toggles_master_gate_and_serialization() {
    using namespace vj::launcher;

    VjCheatAndUnlockModel model;
    std::string err;
    VJ_CHECK(model.add_user_cheat("vp_max", "Max V-Points Test", "04100020 000F423F", true, err));
    VJ_CHECK(!model.add_user_cheat("vp_max", "Duplicate", "04100020 00000001", true, err));

    // Master gecko safety gate defaults to OFF -> zero active writes
    VJ_CHECK(model.collect_active_writes().empty());

    TrainerToggleState st{};
    st.infinite_vfx          = true;
    st.unlock_sweet_mode     = true;
    st.unlock_v_rated        = true;
    st.unlock_all_characters = true;
    st.enable_gecko_engine   = true;
    model.set_toggles(st);

    const auto active = model.collect_active_writes();
    VJ_CHECK(active.size() == 1u && active[0].mem1_offset == 0x00100020u);

    // Roundtrip config serialization & deserialization
    const std::string cfg_text = model.serialize_config_text();
    VjCheatAndUnlockModel restored;
    VJ_CHECK(restored.deserialize_config_text(cfg_text, err));
    VJ_CHECK(restored.toggles().infinite_vfx);
    VJ_CHECK(restored.toggles().unlock_sweet_mode);
    VJ_CHECK(restored.toggles().unlock_v_rated);
    VJ_CHECK(restored.toggles().enable_gecko_engine);
    VJ_CHECK(restored.cheats().size() == 1u && restored.cheats()[0].id == "vp_max");
    VJ_CHECK(restored.collect_active_writes().size() == 1u);

    // Disabling cheat suppresses writes while keeping toggle intact
    VJ_CHECK(restored.set_cheat_enabled("vp_max", false));
    VJ_CHECK(restored.collect_active_writes().empty());
}

} // namespace

int main() {
    test_gecko_validation_and_mem1_bounds_rejection();
    test_trainer_toggles_master_gate_and_serialization();

    std::cout << "test_cheat_and_unlock_panel: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
