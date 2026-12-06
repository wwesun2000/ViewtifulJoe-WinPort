#include "vj_card_multislot_broker.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <system_error>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_dual_slot_isolation_and_block_geometry() {
    vj::runtime::VjCardMultislotBroker broker;

    // Mount Slot A as 59-block card, Slot B as 1019-block card
    VJ_EXPECT(broker.mount_slot(0u, vj::runtime::CardBrokerCapacity::Blocks59) == vj::runtime::CardBrokerStatus::Ready);
    VJ_EXPECT(broker.mount_slot(1u, vj::runtime::CardBrokerCapacity::Blocks1019) == vj::runtime::CardBrokerStatus::Ready);

    const auto snap_a = broker.slot_snapshot(0u);
    const auto snap_b = broker.slot_snapshot(1u);
    VJ_EXPECT(snap_a.mounted && snap_a.geometry.user_blocks == 59u && snap_a.geometry.total_blocks == 64u);
    VJ_EXPECT(snap_b.mounted && snap_b.geometry.user_blocks == 1019u && snap_b.geometry.total_blocks == 1024u);

    // Write 16 KiB (2 blocks) save file to Slot A
    vj::runtime::CardBrokerFileMetadata meta{};
    meta.game_id           = "GVFJ08";
    meta.filename          = "VJ_SAVE_01";
    meta.banner_title_utf8 = "Viewtiful Joe";
    meta.comment_utf8      = "Stage 03 Adult";
    meta.mod_time          = 1700000000u;

    std::vector<uint8_t> payload(16384u, uint8_t{0x5Au});
    VJ_EXPECT(broker.write_file(0u, meta, payload) == vj::runtime::CardBrokerStatus::Ready);

    // Slot A free blocks decreased by 2 (59 -> 57); Slot B remains untouched (1019)
    VJ_EXPECT(broker.slot_snapshot(0u).geometry.used_blocks == 2u);
    VJ_EXPECT(broker.slot_snapshot(0u).geometry.free_blocks == 57u);
    VJ_EXPECT(broker.slot_snapshot(1u).geometry.free_blocks == 1019u);

    // Readback from Slot A matches; Slot B reports NoFile
    std::vector<uint8_t> readback;
    vj::runtime::CardBrokerFileMetadata rb_meta{};
    VJ_EXPECT(broker.read_file(0u, "VJ_SAVE_01", readback, &rb_meta) == vj::runtime::CardBrokerStatus::Ready);
    VJ_EXPECT(readback == payload);
    VJ_EXPECT(rb_meta.block_count == 2u);
    VJ_EXPECT(broker.read_file(1u, "VJ_SAVE_01", readback) == vj::runtime::CardBrokerStatus::NoFile);

    // Oversized write (>57 remaining blocks on Slot A) returns InsSpace
    std::vector<uint8_t> huge(58u * 8192u, uint8_t{0x11u});
    vj::runtime::CardBrokerFileMetadata meta2 = meta;
    meta2.filename = "TOO_BIG";
    VJ_EXPECT(broker.write_file(0u, meta2, huge) == vj::runtime::CardBrokerStatus::InsSpace);

    // Delete restores free blocks to 59
    VJ_EXPECT(broker.delete_file(0u, "VJ_SAVE_01") == vj::runtime::CardBrokerStatus::Ready);
    VJ_EXPECT(broker.slot_snapshot(0u).geometry.free_blocks == 59u);
}

void test_hotswap_cooldown_and_corruption_fallback() {
    vj::runtime::VjCardMultislotBroker broker;
    broker.set_hotswap_cooldown_frames(3u);

    VJ_EXPECT(broker.mount_slot(0u, vj::runtime::CardBrokerCapacity::Blocks59) == vj::runtime::CardBrokerStatus::Ready);
    // Hot-swap Slot A to 251-block card -> Busy for 3 frames
    VJ_EXPECT(broker.hotswap_slot(0u, vj::runtime::CardBrokerCapacity::Blocks251) == vj::runtime::CardBrokerStatus::Busy);
    VJ_EXPECT(broker.slot_snapshot(0u).cooldown_frames == 3u);

    vj::runtime::CardBrokerFileMetadata meta{};
    meta.filename = "SLOT_SWAP_TEST";
    std::vector<uint8_t> data(1024u, uint8_t{0x33u});
    VJ_EXPECT(broker.write_file(0u, meta, data) == vj::runtime::CardBrokerStatus::Busy);

    broker.step_frame();
    broker.step_frame();
    VJ_EXPECT(broker.slot_snapshot(0u).cooldown_frames == 1u);
    VJ_EXPECT(broker.write_file(0u, meta, data) == vj::runtime::CardBrokerStatus::Busy);

    broker.step_frame();
    VJ_EXPECT(broker.slot_snapshot(0u).cooldown_frames == 0u);
    VJ_EXPECT(broker.slot_snapshot(0u).geometry.user_blocks == 251u);
    VJ_EXPECT(broker.write_file(0u, meta, data) == vj::runtime::CardBrokerStatus::Ready);

    // Inject corruption -> reads/writes fail with Broken; recovery restores Ready state
    VJ_EXPECT(broker.inject_slot_corruption(0u));
    std::vector<uint8_t> out;
    VJ_EXPECT(broker.read_file(0u, "SLOT_SWAP_TEST", out) == vj::runtime::CardBrokerStatus::Broken);
    VJ_EXPECT(broker.recover_corrupted_slot(0u) == vj::runtime::CardBrokerStatus::Ready);
    VJ_EXPECT(!broker.slot_snapshot(0u).corrupted);
    VJ_EXPECT(broker.slot_snapshot(0u).geometry.free_blocks == 251u);
}

void test_atomic_gci_export_import_and_crc_tamper() {
    vj::runtime::VjCardMultislotBroker broker;
    VJ_EXPECT(broker.mount_slot(0u, vj::runtime::CardBrokerCapacity::Blocks59) == vj::runtime::CardBrokerStatus::Ready);
    VJ_EXPECT(broker.mount_slot(1u, vj::runtime::CardBrokerCapacity::Blocks251) == vj::runtime::CardBrokerStatus::Ready);

    vj::runtime::CardBrokerFileMetadata meta{};
    meta.game_id  = "GVFJ08";
    meta.filename = "VJ_GCI_SYNC";
    meta.mod_time = 1712345678u;
    std::vector<uint8_t> payload(4096u, uint8_t{0xA5u});
    payload[0]    = 0x12u;
    payload[4095] = 0x34u;
    VJ_EXPECT(broker.write_file(0u, meta, payload) == vj::runtime::CardBrokerStatus::Ready);

    const auto tmp_gci = std::filesystem::temp_directory_path() / "vj_test_card_broker_sync.gci";
    VJ_EXPECT(broker.export_file_gci(0u, "VJ_GCI_SYNC", tmp_gci) == vj::runtime::CardBrokerStatus::Ready);

    // Import into Slot B and verify exact byte-for-byte payload match
    VJ_EXPECT(broker.import_file_gci(1u, tmp_gci, true) == vj::runtime::CardBrokerStatus::Ready);
    std::vector<uint8_t> imported;
    VJ_EXPECT(broker.read_file(1u, "VJ_GCI_SYNC", imported) == vj::runtime::CardBrokerStatus::Ready);
    VJ_EXPECT(imported == payload);

    // Tamper with last byte of .gci -> import rejects with Broken (CRC mismatch)
    {
        std::fstream fs(tmp_gci, std::ios::binary | std::ios::in | std::ios::out);
        VJ_EXPECT(fs.is_open());
        fs.seekp(-1, std::ios::end);
        const char bad_byte = 0x7F;
        fs.write(&bad_byte, 1);
        fs.flush();
        fs.close(); // Explicitly closed before re-reading/removing
    }
    VJ_EXPECT(broker.import_file_gci(1u, tmp_gci, true) == vj::runtime::CardBrokerStatus::Broken);

    std::error_code ec;
    std::filesystem::remove(tmp_gci, ec);
}

} // namespace

int main() {
    test_dual_slot_isolation_and_block_geometry();
    test_hotswap_cooldown_and_corruption_fallback();
    test_atomic_gci_export_import_and_crc_tamper();

    std::cout << "test_card_multislot_broker: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
