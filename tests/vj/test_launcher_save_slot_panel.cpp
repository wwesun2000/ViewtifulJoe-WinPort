#include "vj_launcher_save_slot_panel.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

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

bool write_raw(const std::filesystem::path& p, const std::vector<uint8_t>& data) {
    {
        std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        if (!data.empty()) {
            ofs.write(reinterpret_cast<const char*>(data.data()),
                      static_cast<std::streamsize>(data.size()));
        }
        ofs.flush();
    } // stream strictly closed before returning
    return true;
}

} // namespace

int main() {
    using namespace vj::launcher;
    namespace fs = std::filesystem;

    // 1. DEC-004 zero-motion static compliance verification
    constexpr auto comp = VjLauncherSaveSlotPanel::static_compliance();
    CHECK(comp.zero_motion_static_only);
    CHECK(!comp.uses_timers);
    CHECK(!comp.uses_animations);
    CHECK(!comp.uses_win32_headers);

    // 2. Create isolated temp directory under temp_directory_path()
    const auto stamp = static_cast<uint64_t>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    const fs::path root = fs::temp_directory_path() / ("vj_work61_save_panel_" + std::to_string(stamp));
    const fs::path slot_a = root / "SlotA";
    const fs::path slot_b = root / "SlotB";
    const fs::path export_dir = root / "Exports";

    std::error_code ec;
    fs::create_directories(slot_a, ec);
    fs::create_directories(slot_b, ec);
    fs::create_directories(export_dir, ec);
    CHECK(!ec);

    // Build healthy, corrupt-with-backup, and corrupt-without-backup saves
    const std::vector<uint8_t> payload_a1 = {'J', 'O', 'E', '_', 'E', 'P', '1', '_', 'O', 'K'};
    const std::vector<uint8_t> payload_a2 = {'J', 'O', 'E', '_', 'E', 'P', '2', '_', 'B', 'A', 'K'};
    const std::vector<uint8_t> payload_b1 = {'S', 'I', 'L', 'V', 'I', 'A', '_', 'B', '1'};

    const auto valid_a1 = VjLauncherSaveSlotPanel::encode_framed_save(payload_a1);
    const auto valid_a2 = VjLauncherSaveSlotPanel::encode_framed_save(payload_a2);
    auto corrupt_a2 = valid_a2;
    corrupt_a2[5u] ^= 0x5Au; // Flip payload bit -> CRC32 mismatch

    const auto valid_b1 = VjLauncherSaveSlotPanel::encode_framed_save(payload_b1);
    auto corrupt_b2 = valid_b1;
    corrupt_b2[4u] ^= 0xA5u;

    const fs::path a1_path = slot_a / "gvfj08_01.vjs";
    const fs::path a2_path = slot_a / "gvfj08_02.vjs";
    const fs::path a2_bak = VjLauncherSaveSlotPanel::backup_path_for(a2_path);
    const fs::path b1_path = slot_b / "gvfe08_01.sav";
    const fs::path b2_path = slot_b / "gvfe08_02.sav";

    CHECK(write_raw(a1_path, valid_a1));
    CHECK(write_raw(a2_path, corrupt_a2));
    CHECK(write_raw(a2_bak, valid_a2));
    CHECK(write_raw(b1_path, valid_b1));
    CHECK(write_raw(b2_path, corrupt_b2));

    // 3. Enumerate Slot A and Slot B
    VjLauncherSaveSlotPanel panel;
    panel.set_slot_directories(slot_a, slot_b);
    CHECK(panel.active_slot() == SaveCardSlot::SlotA);
    CHECK(panel.refresh_slots());

    const auto& entries_a = panel.active_entries();
    CHECK(entries_a.size() == 2u);
    CHECK(entries_a[0u].file_name == "gvfj08_01.vjs");
    CHECK(entries_a[0u].health == SaveSlotCrcHealth::Healthy);
    CHECK(entries_a[0u].health_badge_text == "CRC32 OK");
    CHECK(entries_a[0u].warning_message.empty());

    // Entry 1 in Slot A is corrupt with a valid .bak backup & timestamp
    CHECK(entries_a[1u].file_name == "gvfj08_02.vjs");
    CHECK(entries_a[1u].health == SaveSlotCrcHealth::CorruptWithBackup);
    CHECK(entries_a[1u].has_backup);
    CHECK(entries_a[1u].backup_crc_valid);
    CHECK(entries_a[1u].backup_timestamp_sec > 0ll);
    CHECK(entries_a[1u].backup_timestamp_text.find("UTC") != std::string::npos);
    CHECK(entries_a[1u].warning_message.find(".bak") != std::string::npos);

    // 4. Slot switching to Slot B
    panel.set_active_slot(SaveCardSlot::SlotB);
    CHECK(panel.active_slot() == SaveCardSlot::SlotB);
    const auto& entries_b = panel.active_entries();
    CHECK(entries_b.size() == 2u);
    CHECK(entries_b[0u].health == SaveSlotCrcHealth::Healthy);
    CHECK(entries_b[1u].health == SaveSlotCrcHealth::CorruptNoBackup);
    CHECK(!entries_b[1u].has_backup);
    CHECK(entries_b[1u].warning_message.find("no valid .bak") != std::string::npos);

    // Attempt restore on Slot B entry without backup -> fails safely
    const auto fail_restore = panel.restore_entry_from_backup(1u);
    CHECK(!fail_restore.ok);

    // 5. Switch back to Slot A and restore corrupt entry from verified .bak
    panel.set_active_slot(SaveCardSlot::SlotA);
    CHECK(panel.select_entry(1u));
    CHECK(panel.selected_entry_index() == 1u);
    const auto ok_restore = panel.restore_entry_from_backup(1u);
    CHECK(ok_restore.ok);
    CHECK(panel.active_entries()[1u].health == SaveSlotCrcHealth::Healthy);
    CHECK(fs::exists(fs::path(a2_path.string() + ".corrupt"), ec));

    // 6. Non-destructive export confirmation workflow
    const fs::path export_dst = export_dir / "gvfj08_01_copy.vjs";
    const auto req = panel.request_export(0u, export_dst);
    CHECK(req.pending);
    CHECK(!req.dest_exists);
    CHECK(req.prompt_text.find("non-destructive") != std::string::npos);

    const auto exp_res = panel.confirm_export();
    CHECK(exp_res.ok);
    CHECK(!panel.pending_export().pending);
    CHECK(fs::exists(export_dst, ec));
    CHECK(fs::exists(a1_path, ec)); // Source remains intact

    // Requesting export again to existing path sets dest_exists=true; cancel leaves it untouched
    const auto req2 = panel.request_export(0u, export_dst);
    CHECK(req2.pending);
    CHECK(req2.dest_exists);
    panel.cancel_export();
    CHECK(!panel.pending_export().pending);

    // Clean up temp directory (all streams already closed)
    fs::remove_all(root, ec);
    CHECK(!fs::exists(root, ec));

    std::cout << "VjLauncherSaveSlotPanel tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0 && g_passed >= 24) ? 0 : 1;
}
