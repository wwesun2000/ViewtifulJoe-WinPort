#include "../../src/runtime/vj_v7_quick_savestate_mgr.hpp"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

int main() {
    using namespace vj;

    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "vj_v7_savestate_test";
    std::filesystem::remove_all(tmp_dir);

    VjV7QuickSavestateMgr mgr(tmp_dir.string(), "GVFJ08");
    VjV7SavestateSnapshot snap{};
    snap.game_id = "GVFJ08";
    snap.frame_counter = 12345ull;
    snap.pc = 0x800E1D58u;
    snap.vfx_flags = 0x00200300u;
    snap.gpr[3] = 0x80338F90u;
    snap.mem1_raw.assign(4096u, 0x00u);
    for (size_t i = 0u; i < 64u; ++i) snap.mem1_raw[i] = static_cast<uint8_t>(i & 0xFFu);

    // 1. Save slot 5 & verify default Read-Only Shadow Mode load does not mutate live MEM1
    assert(mgr.save_slot(5u, snap) == VjV7SavestateError::Ok);
    std::vector<uint8_t> live_mem1(4096u, 0xAAu);
    const auto shadow_res = mgr.load_slot(5u, &live_mem1, false);
    assert(shadow_res.error == VjV7SavestateError::Ok);
    assert(shadow_res.shadow_dry_run);
    assert(!shadow_res.live_mem1_mutated);
    assert(live_mem1[0] == 0xAAu);
    assert(shadow_res.snapshot.frame_counter == 12345ull);

    // 2. Explicit apply_restore=true mutates live MEM1 accurately
    const auto live_res = mgr.load_slot(5u, &live_mem1, true);
    assert(live_res.error == VjV7SavestateError::Ok);
    assert(!live_res.shadow_dry_run);
    assert(live_res.live_mem1_mutated);
    assert(live_mem1 == snap.mem1_raw);

    // 3. GameID mismatch rejected
    VjV7QuickSavestateMgr pal_mgr(tmp_dir.string(), "GVFP08");
    const auto gid_res = pal_mgr.load_slot(5u, &live_mem1, false);
    assert(gid_res.error == VjV7SavestateError::GameIdMismatch);

    // 4. Corrupt CRC32 detected (close stream scope before removing file!)
    const std::string slot_path = mgr.slot_file_path(5u);
    {
        std::fstream fs(slot_path, std::ios::binary | std::ios::in | std::ios::out);
        assert(fs.is_open());
        fs.seekp(20, std::ios::beg);
        char flipped = 0x5Au;
        fs.write(&flipped, 1);
    }
    const auto crc_res = mgr.load_slot(5u, &live_mem1, false);
    assert(crc_res.error == VjV7SavestateError::CrcMismatch);

    std::filesystem::remove_all(tmp_dir);
    std::cout << "[PASS] test_v7_quick_savestate_mgr\n";
    return 0;
}
