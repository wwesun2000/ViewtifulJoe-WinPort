#include "vj_v7_quick_savestate_mgr.hpp"

#include <cstring>
#include <filesystem>
#include <fstream>

namespace vj {

namespace {

void append_u32_le(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void append_u64_le(std::vector<uint8_t>& buf, uint64_t v) {
    append_u32_le(buf, static_cast<uint32_t>(v & 0xFFFFFFFFull));
    append_u32_le(buf, static_cast<uint32_t>((v >> 32u) & 0xFFFFFFFFull));
}

bool read_u32_le(const std::vector<uint8_t>& buf, size_t& off, uint32_t& out) noexcept {
    if (off + 4u > buf.size()) return false;
    out = static_cast<uint32_t>(buf[off]) |
          (static_cast<uint32_t>(buf[off + 1u]) << 8u) |
          (static_cast<uint32_t>(buf[off + 2u]) << 16u) |
          (static_cast<uint32_t>(buf[off + 3u]) << 24u);
    off += 4u;
    return true;
}

bool read_u64_le(const std::vector<uint8_t>& buf, size_t& off, uint64_t& out) noexcept {
    uint32_t lo = 0u, hi = 0u;
    if (!read_u32_le(buf, off, lo) || !read_u32_le(buf, off, hi)) return false;
    out = static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32u);
    return true;
}

} // namespace

VjV7QuickSavestateMgr::VjV7QuickSavestateMgr(std::string slot_directory, std::string expected_game_id)
    : slot_directory_(std::move(slot_directory)), expected_game_id_(std::move(expected_game_id)) {}

bool VjV7QuickSavestateMgr::is_supported_game_id(const std::string& gid) noexcept {
    return gid == "GVFJ08" || gid == "GVFE08" || gid == "GVFP08";
}

uint32_t VjV7QuickSavestateMgr::compute_ieee_crc32(const uint8_t* data, size_t len) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int b = 0; b < 8; ++b) {
            const uint32_t mask = static_cast<uint32_t>(-static_cast<int32_t>(crc & 1u));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

std::vector<uint8_t> VjV7QuickSavestateMgr::rle_compress(const std::vector<uint8_t>& raw) {
    std::vector<uint8_t> out;
    out.reserve(raw.size() / 2u + 16u);
    size_t i = 0u;
    while (i < raw.size()) {
        const uint8_t val = raw[i];
        uint8_t run = 1u;
        while (i + run < raw.size() && raw[i + run] == val && run < 255u) {
            ++run;
        }
        out.push_back(run);
        out.push_back(val);
        i += run;
    }
    return out;
}

bool VjV7QuickSavestateMgr::rle_decompress(const uint8_t* data, size_t len, size_t expected_size, std::vector<uint8_t>& out) {
    if ((len & 1u) != 0u) return false;
    out.clear();
    out.reserve(expected_size);
    for (size_t i = 0u; i < len; i += 2u) {
        const uint8_t run = data[i];
        const uint8_t val = data[i + 1u];
        if (run == 0u || out.size() + run > expected_size) return false;
        out.insert(out.end(), run, val);
    }
    return out.size() == expected_size;
}

std::string VjV7QuickSavestateMgr::slot_file_path(uint32_t slot) const {
    const std::filesystem::path p = std::filesystem::path(slot_directory_) / ("vj_slot_" + std::to_string(slot) + ".vjss");
    return p.string();
}

VjV7SavestateError VjV7QuickSavestateMgr::save_slot(uint32_t slot, const VjV7SavestateSnapshot& snap) const {
    if (slot >= kVjV7MaxSavestateSlots) return VjV7SavestateError::InvalidSlot;
    if (!is_supported_game_id(snap.game_id)) return VjV7SavestateError::GameIdMismatch;

    std::error_code ec;
    std::filesystem::create_directories(slot_directory_, ec);

    const std::vector<uint8_t> rle = rle_compress(snap.mem1_raw);
    std::vector<uint8_t> payload;
    payload.reserve(256u + rle.size());
    // Magic "VJSS"
    payload.insert(payload.end(), {'V', 'J', 'S', 'S'});
    append_u32_le(payload, kVjV7SavestateSchemaVersion);
    for (size_t i = 0u; i < 6u; ++i) {
        payload.push_back(static_cast<uint8_t>(snap.game_id[i]));
    }
    payload.push_back(0u);
    payload.push_back(0u);
    append_u64_le(payload, snap.frame_counter);
    append_u32_le(payload, snap.pc);
    append_u32_le(payload, snap.vfx_flags);
    for (uint32_t reg : snap.gpr) {
        append_u32_le(payload, reg);
    }
    append_u32_le(payload, static_cast<uint32_t>(snap.mem1_raw.size()));
    append_u32_le(payload, static_cast<uint32_t>(rle.size()));
    payload.insert(payload.end(), rle.begin(), rle.end());

    const uint32_t crc = compute_ieee_crc32(payload.data(), payload.size());
    append_u32_le(payload, crc);

    {
        std::ofstream ofs(slot_file_path(slot), std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return VjV7SavestateError::IoError;
        ofs.write(reinterpret_cast<const char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
        if (!ofs.good()) return VjV7SavestateError::IoError;
    }
    return VjV7SavestateError::Ok;
}

VjV7SavestateLoadResult VjV7QuickSavestateMgr::load_slot(
    uint32_t slot,
    std::vector<uint8_t>* target_live_mem1,
    bool apply_restore
) const {
    VjV7SavestateLoadResult res{};
    res.shadow_dry_run = !apply_restore;
    if (slot >= kVjV7MaxSavestateSlots) {
        res.error = VjV7SavestateError::InvalidSlot;
        return res;
    }

    std::vector<uint8_t> buf;
    {
        std::ifstream ifs(slot_file_path(slot), std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) {
            res.error = VjV7SavestateError::IoError;
            return res;
        }
        const std::streamsize sz = ifs.tellg();
        if (sz < 24) {
            res.error = VjV7SavestateError::BadMagic;
            return res;
        }
        ifs.seekg(0, std::ios::beg);
        buf.resize(static_cast<size_t>(sz));
        if (!ifs.read(reinterpret_cast<char*>(buf.data()), sz)) {
            res.error = VjV7SavestateError::IoError;
            return res;
        }
    }

    if (buf[0] != 'V' || buf[1] != 'J' || buf[2] != 'S' || buf[3] != 'S') {
        res.error = VjV7SavestateError::BadMagic;
        return res;
    }

    const size_t data_len = buf.size() - 4u;
    size_t crc_off = data_len;
    uint32_t stored_crc = 0u;
    if (!read_u32_le(buf, crc_off, stored_crc)) {
        res.error = VjV7SavestateError::CrcMismatch;
        return res;
    }
    const uint32_t calc_crc = compute_ieee_crc32(buf.data(), data_len);
    if (calc_crc != stored_crc) {
        res.error = VjV7SavestateError::CrcMismatch;
        return res;
    }
    res.verified_crc32 = calc_crc;

    size_t off = 4u;
    uint32_t ver = 0u;
    if (!read_u32_le(buf, off, ver) || ver != kVjV7SavestateSchemaVersion) {
        res.error = VjV7SavestateError::UnsupportedVersion;
        return res;
    }
    if (off + 8u > data_len) {
        res.error = VjV7SavestateError::CorruptRlePayload;
        return res;
    }
    std::string gid(reinterpret_cast<const char*>(buf.data() + off), 6u);
    off += 8u;
    if (gid != expected_game_id_) {
        res.error = VjV7SavestateError::GameIdMismatch;
        return res;
    }
    res.snapshot.game_id = gid;

    if (!read_u64_le(buf, off, res.snapshot.frame_counter) ||
        !read_u32_le(buf, off, res.snapshot.pc) ||
        !read_u32_le(buf, off, res.snapshot.vfx_flags)) {
        res.error = VjV7SavestateError::CorruptRlePayload;
        return res;
    }
    for (uint32_t& reg : res.snapshot.gpr) {
        if (!read_u32_le(buf, off, reg)) {
            res.error = VjV7SavestateError::CorruptRlePayload;
            return res;
        }
    }
    uint32_t raw_sz = 0u, rle_sz = 0u;
    if (!read_u32_le(buf, off, raw_sz) || !read_u32_le(buf, off, rle_sz) || off + rle_sz != data_len) {
        res.error = VjV7SavestateError::CorruptRlePayload;
        return res;
    }
    if (!rle_decompress(buf.data() + off, rle_sz, raw_sz, res.snapshot.mem1_raw)) {
        res.error = VjV7SavestateError::CorruptRlePayload;
        return res;
    }

    if (apply_restore && target_live_mem1 != nullptr) {
        *target_live_mem1 = res.snapshot.mem1_raw;
        res.live_mem1_mutated = true;
    }
    res.error = VjV7SavestateError::Ok;
    return res;
}

} // namespace vj
