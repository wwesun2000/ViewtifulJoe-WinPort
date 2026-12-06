#include "vj_save_manager.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace vj::runtime {

namespace {

constexpr size_t kHeaderBytes     = 12u; // "VJS1" (4) + version (4) + slot_count (4)
constexpr size_t kSlotRecordBytes = 64u; // Fixed-size clean-room record per slot
constexpr size_t kFooterBytes     = 4u;  // Trailing IEEE 802.3 CRC32
constexpr size_t kTotalImageBytes = kHeaderBytes + (kVjSaveSlotCount * kSlotRecordBytes) + kFooterBytes;

inline void write_le32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
}

inline uint32_t read_le32(const uint8_t* p) noexcept {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8u) |
           (static_cast<uint32_t>(p[2]) << 16u) |
           (static_cast<uint32_t>(p[3]) << 24u);
}

bool read_entire_file(const std::filesystem::path& path, std::vector<uint8_t>& out_bytes) {
    out_bytes.clear();
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        return false;
    }
    const auto sz = ifs.tellg();
    if (sz <= 0 || sz > 1024 * 1024) {
        return false;
    }
    out_bytes.resize(static_cast<size_t>(sz));
    ifs.seekg(0, std::ios::beg);
    ifs.read(reinterpret_cast<char*>(out_bytes.data()), sz);
    return static_cast<bool>(ifs);
}

} // namespace

VjSaveManager::VjSaveManager() noexcept {
    reset();
}

void VjSaveManager::reset() noexcept {
    for (auto& slot : slots_) {
        slot = VjSaveSlot{};
    }
}

uint32_t VjSaveManager::compute_crc32(std::span<const uint8_t> bytes) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : bytes) {
        crc ^= static_cast<uint32_t>(b);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

const VjSaveSlot* VjSaveManager::get_slot(size_t slot_index) const noexcept {
    if (slot_index >= kVjSaveSlotCount) {
        return nullptr;
    }
    return &slots_[slot_index];
}

bool VjSaveManager::create_or_update_slot(size_t slot_index, const VjSaveSlot& data) {
    if (slot_index >= kVjSaveSlotCount) {
        return false;
    }
    VjSaveSlot s = data;
    s.occupied   = true;
    if (s.label.size() > kVjMaxSlotLabelBytes) {
        s.label.resize(kVjMaxSlotLabelBytes);
    }
    s.episode             = std::clamp<uint8_t>(s.episode, 1u, 7u);
    s.v_points            = std::min(s.v_points, kVjMaxVPoints);
    s.unlocked_characters = static_cast<uint8_t>(s.unlocked_characters | kCharFlagJoe);
    s.save_revision       = slots_[slot_index].save_revision + 1u;
    slots_[slot_index]    = std::move(s);
    return true;
}

bool VjSaveManager::erase_slot(size_t slot_index) noexcept {
    if (slot_index >= kVjSaveSlotCount) {
        return false;
    }
    slots_[slot_index] = VjSaveSlot{};
    return true;
}

bool VjSaveManager::copy_slot(size_t src_slot, size_t dst_slot) {
    if (src_slot >= kVjSaveSlotCount || dst_slot >= kVjSaveSlotCount || src_slot == dst_slot) {
        return false;
    }
    if (!slots_[src_slot].occupied) {
        return false;
    }
    VjSaveSlot copy    = slots_[src_slot];
    copy.save_revision = slots_[dst_slot].save_revision + 1u;
    slots_[dst_slot]   = std::move(copy);
    return true;
}

bool VjSaveManager::add_v_points(size_t slot_index, uint32_t delta) noexcept {
    if (slot_index >= kVjSaveSlotCount || !slots_[slot_index].occupied) {
        return false;
    }
    const uint64_t sum = static_cast<uint64_t>(slots_[slot_index].v_points) + static_cast<uint64_t>(delta);
    slots_[slot_index].v_points = static_cast<uint32_t>(std::min<uint64_t>(sum, kVjMaxVPoints));
    return true;
}

bool VjSaveManager::spend_v_points(size_t slot_index, uint32_t cost) noexcept {
    if (slot_index >= kVjSaveSlotCount || !slots_[slot_index].occupied) {
        return false;
    }
    if (slots_[slot_index].v_points < cost) {
        return false;
    }
    slots_[slot_index].v_points -= cost;
    return true;
}

bool VjSaveManager::set_sweet_mode_unlocked(size_t slot_index, bool unlocked) noexcept {
    if (slot_index >= kVjSaveSlotCount || !slots_[slot_index].occupied) {
        return false;
    }
    slots_[slot_index].sweet_mode_unlocked = unlocked;
    return true;
}

bool VjSaveManager::unlock_character(size_t slot_index, uint8_t char_flag) noexcept {
    if (slot_index >= kVjSaveSlotCount || !slots_[slot_index].occupied) {
        return false;
    }
    slots_[slot_index].unlocked_characters = static_cast<uint8_t>(slots_[slot_index].unlocked_characters | char_flag);
    return true;
}

bool VjSaveManager::mark_difficulty_cleared(size_t slot_index, VjDifficulty diff) noexcept {
    if (slot_index >= kVjSaveSlotCount || !slots_[slot_index].occupied) {
        return false;
    }
    auto& s = slots_[slot_index];
    switch (diff) {
        case VjDifficulty::Sweet:
            s.clear_flags         = static_cast<uint8_t>(s.clear_flags | kClearFlagSweet);
            s.sweet_mode_unlocked = true;
            break;
        case VjDifficulty::Kids:
            s.clear_flags = static_cast<uint8_t>(s.clear_flags | kClearFlagKids);
            break;
        case VjDifficulty::Adults:
            s.clear_flags         = static_cast<uint8_t>(s.clear_flags | kClearFlagAdults);
            s.unlocked_characters = static_cast<uint8_t>(s.unlocked_characters | kCharFlagSylvia);
            break;
        case VjDifficulty::VRated:
            s.clear_flags         = static_cast<uint8_t>(s.clear_flags | kClearFlagVRated);
            s.unlocked_characters = static_cast<uint8_t>(s.unlocked_characters | kCharFlagAlastor);
            break;
        case VjDifficulty::UltraVRated:
            s.clear_flags         = static_cast<uint8_t>(s.clear_flags | kClearFlagUltraVRated);
            s.unlocked_characters = static_cast<uint8_t>(s.unlocked_characters | kCharFlagCaptainBlue | kCharFlagSuperJoe);
            break;
    }
    return true;
}

std::vector<uint8_t> VjSaveManager::serialize() const {
    std::vector<uint8_t> buf(kTotalImageBytes, 0u);
    buf[0] = 'V';
    buf[1] = 'J';
    buf[2] = 'S';
    buf[3] = '1';
    write_le32(&buf[4], kVjSaveFormatVersion);
    write_le32(&buf[8], static_cast<uint32_t>(kVjSaveSlotCount));

    for (size_t i = 0u; i < kVjSaveSlotCount; ++i) {
        uint8_t* rec = &buf[kHeaderBytes + i * kSlotRecordBytes];
        const auto& s = slots_[i];
        rec[0] = s.occupied ? 1u : 0u;
        rec[1] = s.episode;
        rec[2] = s.scene;
        rec[3] = static_cast<uint8_t>(s.active_difficulty);
        rec[4] = s.clear_flags;
        rec[5] = s.sweet_mode_unlocked ? 1u : 0u;
        rec[6] = s.unlocked_characters;
        rec[7] = s.life_hearts;
        rec[8] = s.vfx_gauge_level;
        const uint8_t label_len = static_cast<uint8_t>(std::min(s.label.size(), kVjMaxSlotLabelBytes));
        rec[9] = label_len;
        write_le32(rec + 12u, s.v_points);
        write_le32(rec + 16u, s.play_time_seconds);
        write_le32(rec + 20u, s.save_revision);
        if (label_len > 0u) {
            std::memcpy(rec + 32u, s.label.data(), label_len);
        }
    }

    const uint32_t crc = compute_crc32(std::span<const uint8_t>(buf.data(), kTotalImageBytes - kFooterBytes));
    write_le32(&buf[kTotalImageBytes - kFooterBytes], crc);
    return buf;
}

SaveLoadReport VjSaveManager::deserialize(std::span<const uint8_t> raw_bytes) {
    SaveLoadReport rep{};
    if (raw_bytes.size() != kTotalImageBytes) {
        rep.message = "Save image size mismatch";
        return rep;
    }
    if (raw_bytes[0] != 'V' || raw_bytes[1] != 'J' || raw_bytes[2] != 'S' || raw_bytes[3] != '1') {
        rep.message = "Invalid VJS1 save header magic";
        return rep;
    }
    const uint32_t version = read_le32(&raw_bytes[4]);
    const uint32_t count   = read_le32(&raw_bytes[8]);
    if (version != kVjSaveFormatVersion || count != kVjSaveSlotCount) {
        rep.message = "Unsupported save version or slot count";
        return rep;
    }

    const uint32_t stored_crc = read_le32(&raw_bytes[kTotalImageBytes - kFooterBytes]);
    const uint32_t calc_crc   = compute_crc32(raw_bytes.subspan(0u, kTotalImageBytes - kFooterBytes));
    if (stored_crc != calc_crc) {
        rep.message = "Save file CRC32 checksum mismatch";
        return rep;
    }

    std::array<VjSaveSlot, kVjSaveSlotCount> parsed{};
    for (size_t i = 0u; i < kVjSaveSlotCount; ++i) {
        const uint8_t* rec = &raw_bytes[kHeaderBytes + i * kSlotRecordBytes];
        auto& s            = parsed[i];
        s.occupied         = (rec[0] != 0u);
        s.episode          = std::clamp<uint8_t>(rec[1], 1u, 7u);
        s.scene            = rec[2];
        const uint8_t d    = rec[3];
        s.active_difficulty   = (d <= static_cast<uint8_t>(VjDifficulty::UltraVRated))
                                    ? static_cast<VjDifficulty>(d)
                                    : VjDifficulty::Kids;
        s.clear_flags         = rec[4];
        s.sweet_mode_unlocked = (rec[5] != 0u);
        s.unlocked_characters = rec[6];
        s.life_hearts         = rec[7];
        s.vfx_gauge_level     = rec[8];
        const uint8_t l_len   = std::min<uint8_t>(rec[9], static_cast<uint8_t>(kVjMaxSlotLabelBytes));
        s.v_points            = std::min(read_le32(rec + 12u), kVjMaxVPoints);
        s.play_time_seconds   = read_le32(rec + 16u);
        s.save_revision       = read_le32(rec + 20u);
        if (l_len > 0u) {
            s.label.assign(reinterpret_cast<const char*>(rec + 32u), l_len);
        }
    }

    slots_       = std::move(parsed);
    rep.ok       = true;
    rep.checksum = calc_crc;
    rep.message  = "OK";
    return rep;
}

std::filesystem::path VjSaveManager::backup_path_for(const std::filesystem::path& primary_path) {
    std::filesystem::path p = primary_path;
    p += ".bak";
    return p;
}

bool VjSaveManager::save_to_file(const std::filesystem::path& primary_path, std::string& err_msg) const {
    err_msg.clear();
    const auto bytes = serialize();
    std::error_code ec;

    if (primary_path.has_parent_path()) {
        std::filesystem::create_directories(primary_path.parent_path(), ec);
        if (ec) {
            err_msg = "Failed to create save parent directory";
            return false;
        }
    }

    std::filesystem::path tmp_path = primary_path;
    tmp_path += ".tmp";
    const auto bak_path = backup_path_for(primary_path);

    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            err_msg = "Failed to open temporary save file for write";
            return false;
        }
        ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        ofs.flush();
        if (!ofs) {
            err_msg = "Failed writing temporary save file";
            return false;
        }
    }

    // Rotate existing valid primary save to .bak before promoting .tmp
    if (std::filesystem::exists(primary_path, ec) && !ec) {
        std::filesystem::copy_file(primary_path, bak_path, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            err_msg = "Failed rotating primary save to .bak";
            return false;
        }
    }

    std::filesystem::rename(tmp_path, primary_path, ec);
    if (ec) {
        err_msg = "Failed atomic rename of temporary save to primary path";
        return false;
    }
    return true;
}

SaveLoadReport VjSaveManager::load_from_file(const std::filesystem::path& primary_path) {
    std::vector<uint8_t> raw;
    if (read_entire_file(primary_path, raw)) {
        auto rep = deserialize(raw);
        if (rep.ok) {
            return rep;
        }
    }

    // Automatic fallback to .bak if primary is missing or corrupted
    const auto bak_path = backup_path_for(primary_path);
    if (read_entire_file(bak_path, raw)) {
        auto rep = deserialize(raw);
        if (rep.ok) {
            rep.recovered_from_backup = true;
            rep.message               = "Recovered valid save from .bak backup";
            return rep;
        }
    }

    SaveLoadReport fail{};
    fail.ok      = false;
    fail.message = "Both primary save and .bak backup are missing or corrupted";
    return fail;
}

} // namespace vj::runtime
