#include "vj_prod_save_card_recovery_host.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_assertions_passed = 0;
int g_assertions_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_assertions_passed;
    } else {
        ++g_assertions_failed;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

void cleanup_dir(const std::filesystem::path& dir) {
    std::error_code ec{};
    std::filesystem::remove_all(dir, ec);
}

} // namespace

int main() {
    using namespace vj::runtime;
    using namespace vj::decompiled;

    const std::filesystem::path temp_dir =
        std::filesystem::temp_directory_path() / "vj_prod_save_card_recovery_host_test";
    cleanup_dir(temp_dir);

    ProdSaveCardConfig cfg{};
    cfg.saves_root              = temp_dir;
    cfg.game_id                 = "GVFJ08";
    cfg.save_filename           = "VJOE_SAVE";
    cfg.primary_slot            = 0u;
    cfg.hotswap_cooldown_frames = 4u;
    cfg.rewind_ring_capacity    = 120u;

    VjProdSaveCardRecoveryHost host(cfg);

    // 1. Dual-slot Memory Card mount & Slot A/B hot-swap cooldown
    VJ_CHECK(host.mount_slot(0u, CardBrokerCapacity::Blocks59) == CardBrokerStatus::Ready);
    VJ_CHECK(host.mount_slot(1u, CardBrokerCapacity::Blocks251) == CardBrokerStatus::Ready);
    VJ_CHECK(host.mount_slot(2u, CardBrokerCapacity::Blocks59) == CardBrokerStatus::InvalidArg);

    const ProdCardSlotInfo slot_a = host.slot_info(0u);
    const ProdCardSlotInfo slot_b = host.slot_info(1u);
    VJ_CHECK(slot_a.mounted && slot_a.geometry.user_blocks == 59u && slot_a.geometry.total_blocks == 64u);
    VJ_CHECK(slot_b.mounted && slot_b.geometry.user_blocks == 251u && slot_b.geometry.total_blocks == 256u);

    // Hot-swap Slot B to 1019 blocks -> enters 4-frame cooldown
    VJ_CHECK(host.hotswap_slot(1u, CardBrokerCapacity::Blocks1019) == CardBrokerStatus::Ready);
    VJ_CHECK(host.slot_info(1u).cooldown_frames == 4u);

    CardBrokerFileMetadata dummy_meta{};
    dummy_meta.game_id  = "GVFJ08";
    dummy_meta.filename = "SLOTB_TEST";
    const std::vector<uint8_t> small_payload(128u, 0x5Au);
    VJ_CHECK(host.write_slot_file(1u, dummy_meta, small_payload) == CardBrokerStatus::Busy);
    VJ_CHECK(host.hotswap_slot(1u, CardBrokerCapacity::Blocks59) == CardBrokerStatus::Busy);

    for (int f = 0; f < 4; ++f) {
        host.step_frame();
    }
    VJ_CHECK(host.slot_info(1u).cooldown_frames == 0u);
    VJ_CHECK(host.write_slot_file(1u, dummy_meta, small_payload) == CardBrokerStatus::Ready);
    VJ_CHECK(host.slot_info(1u).geometry.used_blocks == 1u);
    VJ_CHECK(host.slot_info(1u).geometry.free_blocks == 1018u);

    std::vector<uint8_t> read_back{};
    CardBrokerFileMetadata out_meta{};
    VJ_CHECK(host.read_slot_file(1u, "SLOTB_TEST", read_back, &out_meta) == CardBrokerStatus::Ready);
    VJ_CHECK(read_back == small_payload);
    VJ_CHECK(out_meta.payload_crc == VjProdSaveCardRecoveryHost::compute_crc32(small_payload));

    // Slot B corruption injection & recovery
    VJ_CHECK(host.inject_slot_corruption(1u));
    VJ_CHECK(host.read_slot_file(1u, "SLOTB_TEST", read_back) == CardBrokerStatus::Broken);
    VJ_CHECK(host.recover_corrupted_slot(1u) == CardBrokerStatus::Ready);
    VJ_CHECK(host.read_slot_file(1u, "SLOTB_TEST", read_back) == CardBrokerStatus::NoFile);

    // 2. GVFJ08 3-slot checkpoint encoding, atomic .tmp/.bak persistence, and corruption auto-recovery
    CkptSaveSlotData s0{};
    s0.slot_index            = 0u;
    s0.hero                  = CkptSaveHero::Joe;
    s0.cleared_episodes_mask = 0x1Fu;
    s0.v_watch_heart_level   = 6u;
    s0.v_watch_vfx_level     = 5u;
    s0.current_episode       = 6u;
    s0.v_watch_moves_mask    = 0x00FFu;
    s0.difficulty_flags      = kCkptFlagSweetCleared | kCkptFlagVRatedUnlocked;
    s0.v_points              = 42000u;
    s0.playtime_seconds      = 7200u;
    s0.save_timestamp_sec    = 1700000100u;
    s0.best_ranks            = {
        CkptSaveRank::V, CkptSaveRank::A, CkptSaveRank::RainbowV,
        CkptSaveRank::V, CkptSaveRank::B, CkptSaveRank::None, CkptSaveRank::None
    };
    VJ_CHECK(host.set_checkpoint_slot(0u, s0));

    // Invalid heart level must be rejected
    CkptSaveSlotData bad_slot = s0;
    bad_slot.v_watch_heart_level = 0u;
    VJ_CHECK(!host.set_checkpoint_slot(1u, bad_slot));

    // First atomic commit creates primary save
    const ProdSaveSyncReport commit1 = host.commit_atomic_save();
    VJ_CHECK(commit1.ok && commit1.atomic_tmp_committed);
    VJ_CHECK(std::filesystem::exists(host.primary_save_path()));
    VJ_CHECK(!std::filesystem::exists(host.temp_save_path()));

    // Update slot 0 and commit again -> rotates previous healthy primary into .bak
    s0.v_points        = 88000u;
    s0.current_episode = 7u;
    VJ_CHECK(host.set_checkpoint_slot(0u, s0));
    const ProdSaveSyncReport commit2 = host.commit_atomic_save();
    VJ_CHECK(commit2.ok && commit2.atomic_tmp_committed);
    VJ_CHECK(std::filesystem::exists(host.backup_save_path()));
    VJ_CHECK(commit2.payload_crc32 != commit1.payload_crc32);

    // Corrupt primary save on disk (flip payload bytes) while keeping .bak healthy (with v_points = 42000)
    {
        std::vector<uint8_t> raw{};
        {
            std::ifstream ifs(host.primary_save_path(), std::ios::binary | std::ios::ate);
            VJ_CHECK(ifs.is_open());
            const auto sz = ifs.tellg();
            ifs.seekg(0, std::ios::beg);
            raw.resize(static_cast<std::size_t>(sz));
            ifs.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(sz));
            ifs.close();
        }
        VJ_CHECK(raw.size() > 32u);
        raw[30u] ^= 0xFFu;
        raw[31u] ^= 0xAAu;
        {
            std::ofstream ofs(host.primary_save_path(), std::ios::binary | std::ios::trunc);
            VJ_CHECK(ofs.is_open());
            ofs.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
            ofs.flush();
            ofs.close();
        }
    }

    // Load must auto-recover from .bak and restore primary on disk
    const ProdSaveSyncReport recov = host.load_or_recover_save();
    VJ_CHECK(recov.ok && recov.recovered_from_backup);
    VJ_CHECK(host.checkpoint_bank()[0].v_points == 42000u);
    VJ_CHECK(host.checkpoint_bank()[0].current_episode == 6u);
    VJ_CHECK(recov.payload_crc32 == commit1.payload_crc32);

    // Subsequent load must succeed directly from restored primary (not backup)
    const ProdSaveSyncReport clean_load = host.load_or_recover_save();
    VJ_CHECK(clean_load.ok && !clean_load.recovered_from_backup);
    VJ_CHECK(clean_load.payload_crc32 == commit1.payload_crc32);

    // High-watermark merge test
    CkptSaveSlotData s_alt = s0;
    s_alt.v_points = 99999u;
    s_alt.best_ranks[1] = CkptSaveRank::RainbowV;
    s_alt.difficulty_flags = kCkptFlagUltraVRated;
    const CkptSaveSlotData merged = host.merge_checkpoint_slots(host.checkpoint_bank()[0], s_alt);
    VJ_CHECK(merged.v_points == 99999u);
    VJ_CHECK(merged.best_ranks[1] == CkptSaveRank::RainbowV);
    VJ_CHECK((merged.difficulty_flags & kCkptFlagUltraVRated) != 0u);

    // Dual-corruption negative test: remove primary & corrupt backup (streams closed before remove)
    {
        std::error_code rm_ec{};
        std::filesystem::remove(host.primary_save_path(), rm_ec);
        {
            std::ofstream ofs(host.backup_save_path(), std::ios::binary | std::ios::trunc);
            const char junk[] = "CORRUPT_BAK";
            ofs.write(junk, sizeof(junk) - 1u);
            ofs.close();
        }
        const ProdSaveSyncReport both_bad = host.load_or_recover_save();
        VJ_CHECK(!both_bad.ok);
    }

    // 3. 100-frame MEM1 TAS Savestate Rewind Supervisor
    constexpr std::size_t kTestMem1Size = 4096u;
    std::vector<uint8_t> mem1(kTestMem1Size, 0x00u);
    ProdRewindCpuState cpu{};
    cpu.pc = 0x80003100u;
    cpu.lr = 0x80003140u;
    cpu.gpr_head[0] = 0u;

    VJ_CHECK(host.begin_rewind_session(mem1, cpu, 0ull));
    const uint32_t frame0_crc = VjProdSaveCardRecoveryHost::compute_crc32(mem1);
    std::vector<uint32_t> frame_crcs{};
    frame_crcs.push_back(frame0_crc);

    // Simulate 105 frames of deterministic MEM1 mutations
    for (uint64_t f = 1ull; f <= 105ull; ++f) {
        for (std::size_t idx = 0u; idx < 32u; ++idx) {
            const std::size_t pos = ((static_cast<std::size_t>(f) * 37u) + idx) % kTestMem1Size;
            mem1[pos] = static_cast<uint8_t>((f * 13u + idx * 7u) & 0xFFu);
        }
        ProdTasPadSample pad{};
        pad.buttons = static_cast<uint16_t>(f & 0x0FFFu);
        pad.stick_x = static_cast<int8_t>((static_cast<int>(f) % 100) - 50);
        cpu.pc = 0x80003100u + static_cast<uint32_t>(f * 4u);
        cpu.gpr_head[0] = static_cast<uint32_t>(f);

        VJ_CHECK(host.capture_rewind_frame(f, pad, cpu, mem1));
        frame_crcs.push_back(VjProdSaveCardRecoveryHost::compute_crc32(mem1));
    }

    VJ_CHECK(host.rewind_ring_size() == 106u);
    VJ_CHECK(host.oldest_rewind_frame() == 0ull);
    VJ_CHECK(host.latest_rewind_frame() == 105ull);
    VJ_CHECK(host.verify_frame_mem1_crc(105ull, mem1));

    // Rewind exactly 100 frames (105 -> 5)
    std::vector<uint8_t> restored_mem1{};
    ProdRewindCpuState restored_cpu{};
    ProdTasPadSample restored_pad{};
    const ProdRewindResult rw100 = host.rewind_by_frames(100u, restored_mem1, restored_cpu, &restored_pad);
    VJ_CHECK(rw100.ok);
    VJ_CHECK(rw100.restored_frame == 5ull);
    VJ_CHECK(rw100.restored_crc32 == frame_crcs[5]);
    VJ_CHECK(VjProdSaveCardRecoveryHost::compute_crc32(restored_mem1) == frame_crcs[5]);
    VJ_CHECK(restored_cpu.gpr_head[0] == 5u);
    VJ_CHECK(restored_pad.buttons == 5u);
    VJ_CHECK(host.rewind_ring_size() == 6u);
    VJ_CHECK(host.latest_rewind_frame() == 5ull);

    // Rewind to frame 0
    const ProdRewindResult rw0 = host.rewind_to_frame(0ull, restored_mem1, restored_cpu, &restored_pad);
    VJ_CHECK(rw0.ok && rw0.restored_frame == 0ull);
    VJ_CHECK(rw0.restored_crc32 == frame0_crc);
    VJ_CHECK(host.rewind_ring_size() == 1u);

    cleanup_dir(temp_dir);

    std::cout << "test_prod_save_card_recovery_host: passed=" << g_assertions_passed
              << " failed=" << g_assertions_failed << "\n";
    return (g_assertions_failed == 0 && g_assertions_passed >= 28) ? 0 : 1;
}
