#include "vj_card_memcard.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check_true(bool cond, const char* expr, int line) {
    if (!cond) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define CHECK(expr) check_true((expr), #expr, __LINE__)

void test_create_overwrite_and_cross_instance_remount() {
    namespace fs = std::filesystem;
    const fs::path saves_root = fs::temp_directory_path() / "vj_w30_card_tests";
    std::error_code ec;
    fs::remove_all(saves_root, ec);

    const std::string card_path = vj::runtime::resolve_card_save_path(saves_root.string(), "GVFJ08", 0);
    CHECK(card_path.find("GVFJ08/card_a.raw") != std::string::npos);

    // Instance 1: Mount, ProbeEx, Create multi-block save (20 KiB = 3 blocks), Write, Overwrite
    vj::runtime::VjCardMemCard card1;
    CHECK(card1.mount(card_path, "GVFJ08", true) == vj::runtime::CardResult::Ready);

    int32_t mbits = 0;
    int32_t sector_sz = 0;
    CHECK(card1.probe_ex(mbits, sector_sz) == vj::runtime::CardResult::Ready);
    CHECK(mbits == 4 && sector_sz == 8192);

    int32_t free_bytes_0 = 0;
    int32_t free_files_0 = 0;
    CHECK(card1.free_blocks(free_bytes_0, free_files_0) == vj::runtime::CardResult::Ready);
    CHECK(free_bytes_0 == 59 * 8192 && free_files_0 == 127);

    vj::runtime::CardFileHandle h{};
    CHECK(card1.create("VJOE_SAVE", 20480u, h) == vj::runtime::CardResult::Ready);
    CHECK(h.is_open && h.byte_size == 20480u);

    // Duplicate create for same GameID must fail with Exist
    vj::runtime::CardFileHandle h_dup{};
    CHECK(card1.create("VJOE_SAVE", 8192u, h_dup) == vj::runtime::CardResult::Exist);

    // Write Stage 1 Sweet progress, then overwrite with Stage 5 ADULT progress across block boundary
    vj::runtime::VjProgressRecord prog_s1{};
    prog_s1.game_id       = "GVFJ08";
    prog_s1.difficulty    = vj::runtime::VjDifficulty::Sweet;
    prog_s1.cleared_stage = 1u;
    prog_s1.v_points      = 12500u;
    prog_s1.lives         = 4u;
    prog_s1.vfx_gauge_max = 10u;
    prog_s1.unlock_flags  = 0x00u;
    prog_s1.play_time_sec = 940u;

    const auto blob_s1 = vj::runtime::serialize_vj_progress_record(prog_s1);
    CHECK(card1.write(h, blob_s1.data(), static_cast<uint32_t>(blob_s1.size()), 0u) == vj::runtime::CardResult::Ready);

    vj::runtime::VjProgressRecord prog_s5{};
    prog_s5.game_id       = "GVFJ08";
    prog_s5.difficulty    = vj::runtime::VjDifficulty::Adult;
    prog_s5.cleared_stage = 5u;
    prog_s5.v_points      = 184200u;
    prog_s5.lives         = 6u;
    prog_s5.vfx_gauge_max = 15u;
    prog_s5.unlock_flags  = 0x01u;
    prog_s5.play_time_sec = 7420u;

    const auto blob_s5 = vj::runtime::serialize_vj_progress_record(prog_s5);
    // Overwrite at offset 0 and also write a secondary copy straddling the 8192-byte sector boundary
    CHECK(card1.write(h, blob_s5.data(), static_cast<uint32_t>(blob_s5.size()), 0u) == vj::runtime::CardResult::Ready);
    CHECK(card1.write(h, blob_s5.data(), static_cast<uint32_t>(blob_s5.size()), 8180u) == vj::runtime::CardResult::Ready);

    CHECK(card1.close(h) == vj::runtime::CardResult::Ready);
    CHECK(card1.unmount() == vj::runtime::CardResult::Ready);
    CHECK(fs::exists(card_path) && fs::file_size(card_path) == 64u * 8192u);

    // Instance 2: Remount fresh instance from disk and verify readback integrity
    vj::runtime::VjCardMemCard card2;
    CHECK(card2.mount(card_path, "GVFJ08", false) == vj::runtime::CardResult::Ready);

    int32_t free_bytes_1 = 0;
    int32_t free_files_1 = 0;
    CHECK(card2.free_blocks(free_bytes_1, free_files_1) == vj::runtime::CardResult::Ready);
    CHECK(free_bytes_1 == (59 - 3) * 8192 && free_files_1 == 126);

    vj::runtime::CardFileHandle h2{};
    CHECK(card2.open("VJOE_SAVE", h2) == vj::runtime::CardResult::Ready);

    std::vector<uint8_t> rd_buf0(blob_s5.size(), 0u);
    std::vector<uint8_t> rd_buf1(blob_s5.size(), 0u);
    CHECK(card2.read(h2, rd_buf0.data(), static_cast<uint32_t>(rd_buf0.size()), 0u) == vj::runtime::CardResult::Ready);
    CHECK(card2.read(h2, rd_buf1.data(), static_cast<uint32_t>(rd_buf1.size()), 8180u) == vj::runtime::CardResult::Ready);

    const auto dec0 = vj::runtime::deserialize_vj_progress_record(rd_buf0);
    const auto dec1 = vj::runtime::deserialize_vj_progress_record(rd_buf1);
    CHECK(dec0.has_value() && dec1.has_value());
    if (dec0.has_value() && dec1.has_value()) {
        CHECK(dec0->difficulty == vj::runtime::VjDifficulty::Adult);
        CHECK(dec0->cleared_stage == 5u && dec0->v_points == 184200u && dec0->unlock_flags == 0x01u);
        CHECK(dec1->cleared_stage == 5u && dec1->play_time_sec == 7420u);
    }

    // Tampered progress payload must fail checksum verification
    rd_buf0[0x13u] ^= 0x01u;
    CHECK(!vj::runtime::deserialize_vj_progress_record(rd_buf0).has_value());

    CHECK(card2.unmount() == vj::runtime::CardResult::Ready);
}

void test_multi_region_gameid_isolation() {
    namespace fs = std::filesystem;
    const fs::path card_path = fs::temp_directory_path() / "vj_w30_card_tests" / "shared_multiregion.raw";

    vj::runtime::VjCardMemCard card;
    CHECK(card.mount(card_path.string(), "GVFJ08", true) == vj::runtime::CardResult::Ready);

    const std::array<std::pair<const char*, vj::runtime::VjDifficulty>, 3> regions = {{
        {"GVFJ08", vj::runtime::VjDifficulty::Sweet},
        {"GVFE08", vj::runtime::VjDifficulty::Kids},
        {"GVFP08", vj::runtime::VjDifficulty::Adult}
    }};

    for (size_t i = 0u; i < regions.size(); ++i) {
        CHECK(card.set_active_game_id(regions[i].first));
        vj::runtime::CardFileHandle h{};
        // All 3 regions use the exact same filename "VJOE_SAVE" without colliding
        CHECK(card.create("VJOE_SAVE", 8192u, h) == vj::runtime::CardResult::Ready);
        vj::runtime::VjProgressRecord rec{};
        rec.game_id       = regions[i].first;
        rec.difficulty    = regions[i].second;
        rec.cleared_stage = static_cast<uint8_t>(i + 2u);
        rec.v_points      = static_cast<uint32_t>((i + 1u) * 50000u);
        const auto blob = vj::runtime::serialize_vj_progress_record(rec);
        CHECK(card.write(h, blob.data(), static_cast<uint32_t>(blob.size()), 0u) == vj::runtime::CardResult::Ready);
        CHECK(card.close(h) == vj::runtime::CardResult::Ready);
    }

    // Verify all 3 regions exist on card, while per-region list_files sees only 1
    CHECK(card.list_files(true).size() == 3u);
    CHECK(card.list_files(false).size() == 1u);

    // Delete GVFE08's save and verify GVFJ08 & GVFP08 remain completely intact
    CHECK(card.set_active_game_id("GVFE08"));
    CHECK(card.delete_file("VJOE_SAVE") == vj::runtime::CardResult::Ready);
    CHECK(card.list_files(false).empty());
    CHECK(card.list_files(true).size() == 2u);

    CHECK(card.set_active_game_id("GVFJ08"));
    vj::runtime::CardFileHandle hj{};
    CHECK(card.open("VJOE_SAVE", hj) == vj::runtime::CardResult::Ready);
    std::vector<uint8_t> buf_j(32u, 0u);
    CHECK(card.read(hj, buf_j.data(), 32u, 0u) == vj::runtime::CardResult::Ready);
    const auto rec_j = vj::runtime::deserialize_vj_progress_record(buf_j);
    CHECK(rec_j.has_value() && rec_j->game_id == "GVFJ08" && rec_j->difficulty == vj::runtime::VjDifficulty::Sweet);

    CHECK(card.set_active_game_id("GVFP08"));
    vj::runtime::CardFileHandle hp{};
    CHECK(card.open("VJOE_SAVE", hp) == vj::runtime::CardResult::Ready);
    std::vector<uint8_t> buf_p(32u, 0u);
    CHECK(card.read(hp, buf_p.data(), 32u, 0u) == vj::runtime::CardResult::Ready);
    const auto rec_p = vj::runtime::deserialize_vj_progress_record(buf_p);
    CHECK(rec_p.has_value() && rec_p->game_id == "GVFP08" && rec_p->difficulty == vj::runtime::VjDifficulty::Adult);

    CHECK(card.unmount() == vj::runtime::CardResult::Ready);
}

void test_bad_block_isolation_and_header_auto_recovery() {
    namespace fs = std::filesystem;
    const fs::path card_path = fs::temp_directory_path() / "vj_w30_card_tests" / "badblock_recovery.raw";

    vj::runtime::VjCardMemCard card;
    CHECK(card.mount(card_path.string(), "GVFJ08", true) == vj::runtime::CardResult::Ready);

    // Isolate blocks 5 and 6 as bad blocks; allocator must skip them and start at block 7
    CHECK(card.mark_bad_block(5u) == vj::runtime::CardResult::Ready);
    CHECK(card.mark_bad_block(6u) == vj::runtime::CardResult::Ready);
    CHECK(card.bad_block_count() == 2u);

    int32_t free_bytes = 0;
    int32_t free_files = 0;
    CHECK(card.free_blocks(free_bytes, free_files) == vj::runtime::CardResult::Ready);
    CHECK(free_bytes == (59 - 2) * 8192);

    vj::runtime::CardFileHandle h{};
    CHECK(card.create("STAGE7_SAVE", 16384u, h) == vj::runtime::CardResult::Ready);
    const auto files = card.list_files(false);
    CHECK(files.size() == 1u && files[0].first_block == 7u && files[0].block_count == 2u);

    // Write KIDS Stage 7 progress
    vj::runtime::VjProgressRecord rec{};
    rec.game_id       = "GVFJ08";
    rec.difficulty    = vj::runtime::VjDifficulty::Kids;
    rec.cleared_stage = 7u;
    rec.v_points      = 999999u;
    const auto blob = vj::runtime::serialize_vj_progress_record(rec);
    CHECK(card.write(h, blob.data(), static_cast<uint32_t>(blob.size()), 0u) == vj::runtime::CardResult::Ready);
    CHECK(card.close(h) == vj::runtime::CardResult::Ready);

    // Inject single-copy corruption into Primary Header (+0x0000), Dir A (Block 1), and FAT A (Block 3)
    auto& raw = card.raw_image_mutable();
    raw[0x0010u] ^= 0xFFu;                                    // Primary Header corrupted
    raw[1u * vj::runtime::VjCardMemCard::kSectorSize + 4u] ^= 0xAAu; // Dir A corrupted
    raw[3u * vj::runtime::VjCardMemCard::kSectorSize + 12u] ^= 0x55u; // FAT A corrupted

    vj::runtime::CardCheckReport rep{};
    CHECK(card.check(&rep) == vj::runtime::CardResult::Ready);
    CHECK(rep.header_recovered && rep.dir_recovered && rep.fat_recovered);
    CHECK(rep.bad_blocks == 2u && rep.valid_file_entries == 1u);

    // Re-open and verify saved KIDS Stage 7 data survived recovery cleanly
    vj::runtime::CardFileHandle h_after{};
    CHECK(card.open("STAGE7_SAVE", h_after) == vj::runtime::CardResult::Ready);
    std::vector<uint8_t> rd(32u, 0u);
    CHECK(card.read(h_after, rd.data(), 32u, 0u) == vj::runtime::CardResult::Ready);
    const auto dec = vj::runtime::deserialize_vj_progress_record(rd);
    CHECK(dec.has_value() && dec->cleared_stage == 7u && dec->v_points == 999999u);

    // Corrupt BOTH primary and backup headers -> check must report Broken
    raw[0x0010u] ^= 0xFFu;
    raw[0x0210u] ^= 0xFFu;
    CHECK(card.check(nullptr) == vj::runtime::CardResult::Broken);

    // Format with preserve_bad_blocks=true restores healthy card while keeping isolated bad blocks
    CHECK(card.format(true) == vj::runtime::CardResult::Ready);
    CHECK(card.check(nullptr) == vj::runtime::CardResult::Ready);
    CHECK(card.bad_block_count() == 2u);

    CHECK(card.unmount() == vj::runtime::CardResult::Ready);
    std::error_code ec;
    fs::remove_all(fs::temp_directory_path() / "vj_w30_card_tests", ec);
}

} // namespace

int main() {
    test_create_overwrite_and_cross_instance_remount();
    test_multi_region_gameid_isolation();
    test_bad_block_isolation_and_header_auto_recovery();

    if (g_failures == 0) {
        std::cout << "[PASS] test_card_memcard_persistence: all checks passed.\n";
        return 0;
    }
    std::cerr << "[FAIL] test_card_memcard_persistence: " << g_failures << " failure(s).\n";
    return 1;
}
