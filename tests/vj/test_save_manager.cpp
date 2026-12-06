#include "vj_save_manager.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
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

void test_slot_progression_and_unlocks() {
    using namespace vj::runtime;

    VjSaveManager mgr;
    VjSaveSlot s0{};
    s0.label             = "Joe_Revival";
    s0.episode           = 3u;
    s0.scene             = 2u;
    s0.active_difficulty = VjDifficulty::Adults;
    s0.v_points          = 12500u;
    s0.play_time_seconds = 3600u;
    VJ_CHECK(mgr.create_or_update_slot(0u, s0));
    VJ_CHECK(!mgr.create_or_update_slot(3u, s0)); // Out-of-bounds slot rejected

    // Clear Adults -> unlocks Sylvia; clear V-Rated -> unlocks Alastor; clear Ultra V-Rated -> Captain Blue + Super Joe
    VJ_CHECK(mgr.mark_difficulty_cleared(0u, VjDifficulty::Adults));
    VJ_CHECK((mgr.get_slot(0u)->clear_flags & kClearFlagAdults) != 0u);
    VJ_CHECK((mgr.get_slot(0u)->unlocked_characters & kCharFlagSylvia) != 0u);

    VJ_CHECK(mgr.mark_difficulty_cleared(0u, VjDifficulty::VRated));
    VJ_CHECK((mgr.get_slot(0u)->unlocked_characters & kCharFlagAlastor) != 0u);

    VJ_CHECK(mgr.mark_difficulty_cleared(0u, VjDifficulty::UltraVRated));
    VJ_CHECK((mgr.get_slot(0u)->unlocked_characters & kCharFlagCaptainBlue) != 0u);
    VJ_CHECK((mgr.get_slot(0u)->unlocked_characters & kCharFlagSuperJoe) != 0u);

    VJ_CHECK(mgr.set_sweet_mode_unlocked(0u, true));
    VJ_CHECK(mgr.get_slot(0u)->sweet_mode_unlocked);

    // V-Points arithmetic & clamping
    VJ_CHECK(mgr.spend_v_points(0u, 2500u));
    VJ_CHECK(mgr.get_slot(0u)->v_points == 10000u);
    VJ_CHECK(!mgr.spend_v_points(0u, 50000u));
    VJ_CHECK(mgr.add_v_points(0u, 50000000u));
    VJ_CHECK(mgr.get_slot(0u)->v_points == kVjMaxVPoints);

    // Copy slot 0 -> slot 1, erase slot 0
    VJ_CHECK(mgr.copy_slot(0u, 1u));
    VJ_CHECK(mgr.get_slot(1u)->occupied && mgr.get_slot(1u)->label == "Joe_Revival");
    VJ_CHECK(mgr.erase_slot(0u));
    VJ_CHECK(!mgr.get_slot(0u)->occupied);
}

void test_atomic_persistence_bak_rotation_and_corruption_recovery() {
    using namespace vj::runtime;

    const auto tmp_dir      = std::filesystem::current_path() / "build" / "w67_tmp_save";
    const auto primary_path = tmp_dir / "vj_revival.sav";
    const auto bak_path     = VjSaveManager::backup_path_for(primary_path);
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);

    VjSaveManager mgr;
    VjSaveSlot s0{};
    s0.label    = "SlotA_v1";
    s0.episode  = 2u;
    s0.v_points = 5000u;
    VJ_CHECK(mgr.create_or_update_slot(0u, s0));

    std::string err;
    // First save creates primary (no .bak yet)
    VJ_CHECK(mgr.save_to_file(primary_path, err));
    VJ_CHECK(std::filesystem::exists(primary_path));
    VJ_CHECK(!std::filesystem::exists(bak_path));

    // Second save rotates v1 to .bak and writes v2 to primary
    s0.label    = "SlotA_v2";
    s0.episode  = 5u;
    s0.v_points = 42000u;
    VJ_CHECK(mgr.create_or_update_slot(0u, s0));
    VJ_CHECK(mgr.save_to_file(primary_path, err));
    VJ_CHECK(std::filesystem::exists(bak_path));

    // Normal load returns v2 without backup recovery
    VjSaveManager loader;
    const auto rep_ok = loader.load_from_file(primary_path);
    VJ_CHECK(rep_ok.ok && !rep_ok.recovered_from_backup);
    VJ_CHECK(loader.get_slot(0u)->label == "SlotA_v2");
    VJ_CHECK(loader.get_slot(0u)->episode == 5u);
    VJ_CHECK(loader.get_slot(0u)->v_points == 42000u);

    // Corrupt primary save file -> loader must automatically recover valid v1 from .bak!
    {
        std::fstream fs(primary_path, std::ios::binary | std::ios::in | std::ios::out);
        fs.seekp(20, std::ios::beg);
        const char bad_byte = static_cast<char>(0xFF);
        fs.write(&bad_byte, 1);
    }

    VjSaveManager recovered;
    const auto rep_bak = recovered.load_from_file(primary_path);
    VJ_CHECK(rep_bak.ok && rep_bak.recovered_from_backup);
    VJ_CHECK(recovered.get_slot(0u)->label == "SlotA_v1");
    VJ_CHECK(recovered.get_slot(0u)->episode == 2u);
    VJ_CHECK(recovered.get_slot(0u)->v_points == 5000u);

    // Corrupt .bak as well -> load must fail cleanly
    {
        std::ofstream ofs(bak_path, std::ios::binary | std::ios::trunc);
        ofs << "CORRUPTED";
    }
    VjSaveManager both_bad;
    VJ_CHECK(!both_bad.load_from_file(primary_path).ok);

    std::filesystem::remove_all(tmp_dir, ec);
}

} // namespace

int main() {
    test_slot_progression_and_unlocks();
    test_atomic_persistence_bak_rotation_and_corruption_recovery();

    std::cout << "test_save_manager: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
