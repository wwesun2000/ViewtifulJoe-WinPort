#include "vj_launcher_save_slot_panel.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <fstream>

namespace vj::launcher {

namespace {

constexpr uint8_t kMagic0 = static_cast<uint8_t>('V');
constexpr uint8_t kMagic1 = static_cast<uint8_t>('J');
constexpr uint8_t kMagic2 = static_cast<uint8_t>('S');
constexpr uint8_t kMagic3 = static_cast<uint8_t>('1');

std::string to_lower_ascii(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char ch : sv) {
        const unsigned char c = static_cast<unsigned char>(ch);
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

uint32_t read_u32_le(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

void append_u32_le(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

} // namespace

uint32_t VjLauncherSaveSlotPanel::compute_crc32(std::span<const uint8_t> bytes) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : bytes) {
        crc ^= static_cast<uint32_t>(b);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = (crc & 1u) ? 0xEDB88320u : 0u;
            crc = (crc >> 1u) ^ mask;
        }
    }
    return ~crc;
}

std::vector<uint8_t> VjLauncherSaveSlotPanel::encode_framed_save(std::span<const uint8_t> payload) {
    std::vector<uint8_t> out;
    out.reserve(4u + payload.size() + 4u);
    out.push_back(kMagic0);
    out.push_back(kMagic1);
    out.push_back(kMagic2);
    out.push_back(kMagic3);
    out.insert(out.end(), payload.begin(), payload.end());
    const uint32_t crc = compute_crc32(std::span<const uint8_t>(out.data(), out.size()));
    append_u32_le(out, crc);
    return out;
}

bool VjLauncherSaveSlotPanel::verify_framed_save(std::span<const uint8_t> raw,
                                                 uint32_t& out_stored_crc,
                                                 uint32_t& out_computed_crc) noexcept {
    out_stored_crc = 0u;
    out_computed_crc = 0u;
    if (raw.size() < 8u) {
        return false;
    }
    if (raw[0] != kMagic0 || raw[1] != kMagic1 || raw[2] != kMagic2 || raw[3] != kMagic3) {
        return false;
    }
    const std::size_t body_len = raw.size() - 4u;
    out_stored_crc = read_u32_le(raw.data() + body_len);
    out_computed_crc = compute_crc32(raw.subspan(0u, body_len));
    return (out_stored_crc == out_computed_crc);
}

std::filesystem::path VjLauncherSaveSlotPanel::backup_path_for(const std::filesystem::path& primary_path) {
    std::filesystem::path bak = primary_path;
    bak += ".bak";
    return bak;
}

bool VjLauncherSaveSlotPanel::is_save_extension(const std::filesystem::path& p) {
    const std::string ext = to_lower_ascii(p.extension().string());
    return (ext == ".sav" || ext == ".vjs" || ext == ".gci" || ext == ".raw");
}

bool VjLauncherSaveSlotPanel::read_file_bytes(const std::filesystem::path& p,
                                              std::vector<uint8_t>& out_bytes) {
    out_bytes.clear();
    {
        std::ifstream ifs(p, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) {
            return false;
        }
        const std::streamoff sz = ifs.tellg();
        if (sz < 0) {
            return false;
        }
        ifs.seekg(0, std::ios::beg);
        out_bytes.resize(static_cast<std::size_t>(sz));
        if (sz > 0) {
            ifs.read(reinterpret_cast<char*>(out_bytes.data()), sz);
            if (!ifs) {
                out_bytes.clear();
                return false;
            }
        }
    } // stream strictly closed on scope exit
    return true;
}

bool VjLauncherSaveSlotPanel::write_file_bytes(const std::filesystem::path& p,
                                               std::span<const uint8_t> bytes) {
    {
        std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return false;
        }
        if (!bytes.empty()) {
            ofs.write(reinterpret_cast<const char*>(bytes.data()),
                      static_cast<std::streamsize>(bytes.size()));
            if (!ofs) {
                return false;
            }
        }
        ofs.flush();
    } // stream strictly closed on scope exit
    return true;
}

int64_t VjLauncherSaveSlotPanel::file_mtime_epoch_sec(const std::filesystem::path& p) noexcept {
    std::error_code ec;
    const auto ftime = std::filesystem::last_write_time(p, ec);
    if (ec) {
        return 0ll;
    }
    const auto sys_tp = std::chrono::time_point_cast<std::chrono::seconds>(
        ftime - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
    return static_cast<int64_t>(sys_tp.time_since_epoch().count());
}

std::string VjLauncherSaveSlotPanel::format_epoch_utc(int64_t epoch_sec) {
    if (epoch_sec <= 0ll) {
        return "N/A";
    }
    const std::time_t tt = static_cast<std::time_t>(epoch_sec);
    std::tm tm_utc{};
#if defined(_WIN32)
    if (gmtime_s(&tm_utc, &tt) != 0) {
        return "N/A";
    }
#else
    if (gmtime_r(&tt, &tm_utc) == nullptr) {
        return "N/A";
    }
#endif
    char buf[32]{};
    const int n = std::snprintf(
        buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d UTC",
        tm_utc.tm_year + 1900, tm_utc.tm_mon + 1, tm_utc.tm_mday,
        tm_utc.tm_hour, tm_utc.tm_min, tm_utc.tm_sec);
    if (n <= 0) {
        return "N/A";
    }
    return std::string(buf, static_cast<std::size_t>(n));
}

void VjLauncherSaveSlotPanel::scan_directory(SaveCardSlot slot,
                                             const std::filesystem::path& dir,
                                             std::vector<SaveSlotEntry>& out_entries) {
    out_entries.clear();
    if (dir.empty()) {
        return;
    }
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        return;
    }

    std::vector<std::filesystem::path> files;
    for (const auto& de : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) {
            break;
        }
        if (de.is_regular_file(ec) && is_save_extension(de.path())) {
            files.push_back(de.path());
        }
    }
    std::sort(files.begin(), files.end());

    for (const auto& path : files) {
        SaveSlotEntry entry{};
        entry.slot = slot;
        entry.file_name = path.filename().string();
        entry.primary_path = path;
        entry.backup_path = backup_path_for(path);

        std::vector<uint8_t> raw;
        const bool read_ok = read_file_bytes(path, raw);
        entry.file_size_bytes = raw.size();
        const bool primary_ok = read_ok && verify_framed_save(
            raw, entry.stored_crc32, entry.computed_crc32);

        std::error_code bak_ec;
        if (std::filesystem::exists(entry.backup_path, bak_ec) &&
            std::filesystem::is_regular_file(entry.backup_path, bak_ec)) {
            entry.has_backup = true;
            entry.backup_timestamp_sec = file_mtime_epoch_sec(entry.backup_path);
            entry.backup_timestamp_text = format_epoch_utc(entry.backup_timestamp_sec);
            std::vector<uint8_t> bak_raw;
            uint32_t b_stored = 0u;
            uint32_t b_comp = 0u;
            entry.backup_crc_valid = read_file_bytes(entry.backup_path, bak_raw) &&
                                     verify_framed_save(bak_raw, b_stored, b_comp);
        }

        if (raw.empty()) {
            entry.health = SaveSlotCrcHealth::EmptySlot;
            entry.health_badge_text = "EMPTY";
            entry.warning_message = "Save file is empty.";
        } else if (primary_ok) {
            entry.health = SaveSlotCrcHealth::Healthy;
            entry.health_badge_text = "CRC32 OK";
            entry.warning_message.clear();
        } else if (entry.has_backup && entry.backup_crc_valid) {
            entry.health = SaveSlotCrcHealth::CorruptWithBackup;
            entry.health_badge_text = "CRC FAIL (BAK READY)";
            entry.warning_message = "Primary save CRC mismatch; verified .bak backup available for restore.";
        } else {
            entry.health = SaveSlotCrcHealth::CorruptNoBackup;
            entry.health_badge_text = "CRC FAIL (NO BAK)";
            entry.warning_message = "Primary save CRC mismatch and no valid .bak backup was found.";
        }

        out_entries.push_back(std::move(entry));
    }
}

void VjLauncherSaveSlotPanel::set_slot_directories(const std::filesystem::path& slot_a_dir,
                                                   const std::filesystem::path& slot_b_dir) {
    slot_a_dir_ = slot_a_dir;
    slot_b_dir_ = slot_b_dir;
    cancel_export();
}

void VjLauncherSaveSlotPanel::set_active_slot(SaveCardSlot slot) noexcept {
    if (active_slot_ != slot) {
        active_slot_ = slot;
        selected_index_ = 0u;
        cancel_export();
    }
}

bool VjLauncherSaveSlotPanel::refresh_slots() {
    scan_directory(SaveCardSlot::SlotA, slot_a_dir_, slot_a_entries_);
    scan_directory(SaveCardSlot::SlotB, slot_b_dir_, slot_b_entries_);
    const auto& cur = active_entries();
    if (selected_index_ >= cur.size()) {
        selected_index_ = 0u;
    }
    return true;
}

const std::vector<SaveSlotEntry>& VjLauncherSaveSlotPanel::entries_for_slot(
    SaveCardSlot slot) const noexcept {
    return (slot == SaveCardSlot::SlotA) ? slot_a_entries_ : slot_b_entries_;
}

const std::vector<SaveSlotEntry>& VjLauncherSaveSlotPanel::active_entries() const noexcept {
    return entries_for_slot(active_slot_);
}

bool VjLauncherSaveSlotPanel::select_entry(std::size_t index) noexcept {
    const auto& cur = active_entries();
    if (index >= cur.size()) {
        return false;
    }
    selected_index_ = index;
    return true;
}

SaveExportConfirmation VjLauncherSaveSlotPanel::request_export(
    std::size_t entry_index,
    const std::filesystem::path& dest_path) {
    cancel_export();
    const auto& cur = active_entries();
    if (entry_index >= cur.size() || dest_path.empty()) {
        return pending_export_;
    }

    const auto& entry = cur[entry_index];
    std::error_code ec;
    const bool exists = std::filesystem::exists(dest_path, ec);

    pending_export_.pending = true;
    pending_export_.source_slot = active_slot_;
    pending_export_.entry_index = entry_index;
    pending_export_.source_path = entry.primary_path;
    pending_export_.destination_path = dest_path;
    pending_export_.dest_exists = exists;
    pending_export_.prompt_text = exists
        ? ("Confirm non-destructive export of " + entry.file_name +
           " (destination exists and will be replaced; source save remains untouched).")
        : ("Confirm non-destructive export of " + entry.file_name +
           " (source save remains untouched).");
    return pending_export_;
}

SaveSlotActionResult VjLauncherSaveSlotPanel::confirm_export() {
    if (!pending_export_.pending) {
        return SaveSlotActionResult{false, "No pending export confirmation."};
    }

    std::vector<uint8_t> bytes;
    if (!read_file_bytes(pending_export_.source_path, bytes)) {
        cancel_export();
        return SaveSlotActionResult{false, "Failed to read source save for export."};
    }

    std::error_code ec;
    if (pending_export_.destination_path.has_parent_path()) {
        std::filesystem::create_directories(pending_export_.destination_path.parent_path(), ec);
    }

    const bool ok = write_file_bytes(pending_export_.destination_path, bytes);
    cancel_export();
    if (!ok) {
        return SaveSlotActionResult{false, "Failed to write exported save copy."};
    }
    return SaveSlotActionResult{true, "Non-destructive save export completed."};
}

void VjLauncherSaveSlotPanel::cancel_export() noexcept {
    pending_export_ = SaveExportConfirmation{};
}

SaveSlotActionResult VjLauncherSaveSlotPanel::restore_entry_from_backup(std::size_t entry_index) {
    const auto& cur = active_entries();
    if (entry_index >= cur.size()) {
        return SaveSlotActionResult{false, "Invalid save entry index."};
    }
    const SaveSlotEntry entry = cur[entry_index];
    if (!entry.has_backup || !entry.backup_crc_valid) {
        return SaveSlotActionResult{false, "No valid .bak backup available for restore."};
    }

    std::vector<uint8_t> bak_bytes;
    if (!read_file_bytes(entry.backup_path, bak_bytes)) {
        return SaveSlotActionResult{false, "Failed to read .bak backup file."};
    }
    uint32_t s_crc = 0u;
    uint32_t c_crc = 0u;
    if (!verify_framed_save(bak_bytes, s_crc, c_crc)) {
        return SaveSlotActionResult{false, "Backup CRC32 verification failed before restore."};
    }

    // Preserve the corrupt primary file as .corrupt before overwriting
    std::vector<uint8_t> corrupt_bytes;
    if (read_file_bytes(entry.primary_path, corrupt_bytes) && !corrupt_bytes.empty()) {
        std::filesystem::path corrupt_copy = entry.primary_path;
        corrupt_copy += ".corrupt";
        (void)write_file_bytes(corrupt_copy, corrupt_bytes);
    }

    if (!write_file_bytes(entry.primary_path, bak_bytes)) {
        return SaveSlotActionResult{false, "Failed to write restored save file."};
    }

    refresh_slots();
    return SaveSlotActionResult{true, "Restored primary save from verified .bak backup."};
}

} // namespace vj::launcher
