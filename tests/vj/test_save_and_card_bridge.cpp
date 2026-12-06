// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for VjSaveAndCardBridge
// ============================================================================

#include "runtime/vj_save_and_card_bridge.hpp"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <system_error>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::runtime::SaveCardBridgeConfig;
using vj::runtime::SaveCardSyncReport;
using vj::runtime::VjDifficulty;
using vj::runtime::VjSaveAndCardBridge;
using vj::runtime::VjSaveSlot;
using vj::runtime::kCharFlagAlastor;
using vj::runtime::kCharFlagJoe;

void test_commit_remount_and_crc32_verification() {
    const std::filesystem::path tmp_root =
        std::filesystem::temp_directory_path() / "vj_save_card_bridge_test_1";
    std::error_code ec;
    std::filesystem::remove_all(tmp_root, ec);

    SaveCardBridgeConfig cfg{};
    cfg.saves_root = tmp_root;
    cfg.game_id = "GVFJ08";
    cfg.card_slot_chan = 0;

    {
        VjSaveAndCardBridge bridge(cfg);
        const SaveCardSyncReport init = bridge.mount_and_load();
        VJ_CHECK(init.ok);
        VJ_CHECK(init.card_checked_ok);

        VjSaveSlot slot0{};
        slot0.occupied = true;
        slot0.label = "JOE_EP4";
        slot0.episode = 4u;
        slot0.scene = 2u;
        slot0.active_difficulty = VjDifficulty::Adults;
        slot0.v_points = 45000u;
        slot0.unlocked_characters = static_cast<uint8_t>(kCharFlagJoe | kCharFlagAlastor);
        VJ_CHECK(bridge.save_manager().create_or_update_slot(0u, slot0));

        const SaveCardSyncReport commit = bridge.commit_to_card();
        VJ_CHECK(commit.ok);
        VJ_CHECK(commit.payload_bytes > 0u);
        VJ_CHECK(commit.payload_crc32 != 0u);

        // Remount from disk and confirm slot data + CRC32 survived intact
        bridge.reset_slots();
        const SaveCardSyncReport verify = bridge.remount_and_verify();
        VJ_CHECK(verify.ok);
        VJ_CHECK(!verify.recovered_from_backup);
        VJ_CHECK(verify.payload_crc32 == commit.payload_crc32);

        const VjSaveSlot* loaded = bridge.save_manager().get_slot(0u);
        VJ_CHECK(loaded != nullptr);
        VJ_CHECK(loaded->occupied);
        VJ_CHECK(loaded->label == "JOE_EP4");
        VJ_CHECK(loaded->episode == 4u);
        VJ_CHECK(loaded->v_points == 45000u);
        VJ_CHECK(bridge.unmount());
    }

    std::filesystem::remove_all(tmp_root, ec);
    VJ_CHECK(!ec);
}

void test_corrupted_primary_rolls_back_from_bak() {
    const std::filesystem::path tmp_root =
        std::filesystem::temp_directory_path() / "vj_save_card_bridge_test_bak";
    std::error_code ec;
    std::filesystem::remove_all(tmp_root, ec);

    SaveCardBridgeConfig cfg{};
    cfg.saves_root = tmp_root;
    cfg.game_id = "GVFE08";
    cfg.card_slot_chan = 0;

    std::filesystem::path img_path;
    {
        VjSaveAndCardBridge bridge(cfg);
        VJ_CHECK(bridge.mount_and_load().ok);

        VjSaveSlot slot1{};
        slot1.occupied = true;
        slot1.label = "HERO_BAK";
        slot1.episode = 6u;
        slot1.v_points = 99000u;
        VJ_CHECK(bridge.save_manager().create_or_update_slot(1u, slot1));

        // Commit twice so .bak holds the healthy VJOE_SAVE image
        VJ_CHECK(bridge.commit_to_card().ok);
        VJ_CHECK(bridge.commit_to_card().ok);
        img_path = bridge.resolved_card_path();
        VJ_CHECK(bridge.unmount());
    }

    // Corrupt the primary .raw image on disk (close stream before remounting!)
    {
        std::ofstream corrupt(img_path, std::ios::binary | std::ios::trunc);
        VJ_CHECK(corrupt.is_open());
        const std::vector<uint8_t> garbage(1024u, uint8_t{0xFFu});
        corrupt.write(reinterpret_cast<const char*>(garbage.data()), static_cast<std::streamsize>(garbage.size()));
        corrupt.close();
    }

    {
        VjSaveAndCardBridge bridge(cfg);
        const SaveCardSyncReport rec = bridge.mount_and_load();
        VJ_CHECK(rec.ok);
        VJ_CHECK(rec.recovered_from_backup);

        const VjSaveSlot* loaded = bridge.save_manager().get_slot(1u);
        VJ_CHECK(loaded != nullptr);
        VJ_CHECK(loaded->occupied);
        VJ_CHECK(loaded->label == "HERO_BAK");
        VJ_CHECK(loaded->v_points == 99000u);
        VJ_CHECK(bridge.unmount());
    }

    std::filesystem::remove_all(tmp_root, ec);
    VJ_CHECK(!ec);
}

} // namespace

int main() {
    test_commit_remount_and_crc32_verification();
    test_corrupted_primary_rolls_back_from_bak();

    if (g_failures != 0) {
        std::cerr << "test_save_and_card_bridge FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_save_and_card_bridge PASSED (all 2 test suites).\n";
    return EXIT_SUCCESS;
}
