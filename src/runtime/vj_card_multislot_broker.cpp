#include "vj_card_multislot_broker.hpp"

#include <algorithm>
#include <fstream>
#include <system_error>

namespace vj::runtime {

void VjCardMultislotBroker::reset() {
    for (auto& s : slots_) {
        s = SlotState{};
    }
    hotswap_cooldown_frames_ = 6u;
}

void VjCardMultislotBroker::step_frame() noexcept {
    for (auto& s : slots_) {
        if (s.cooldown_frames > 0u) {
            --s.cooldown_frames;
        }
    }
}

uint16_t VjCardMultislotBroker::blocks_for_bytes(uint32_t byte_size) noexcept {
    if (byte_size == 0u) {
        return 1u;
    }
    const uint32_t blocks = (byte_size + kCardBrokerSectorBytes - 1u) / kCardBrokerSectorBytes;
    return static_cast<uint16_t>(blocks);
}

uint32_t VjCardMultislotBroker::compute_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : data) {
        crc ^= static_cast<uint32_t>(b);
        for (int i = 0; i < 8; ++i) {
            const uint32_t mask = (crc & 1u) ? 0xEDB88320u : 0u;
            crc = (crc >> 1u) ^ mask;
        }
    }
    return ~crc;
}

void VjCardMultislotBroker::write_be16(uint8_t* p, uint16_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[1] = static_cast<uint8_t>(v & 0xFFu);
}

void VjCardMultislotBroker::write_be32(uint8_t* p, uint32_t v) noexcept {
    p[0] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

uint16_t VjCardMultislotBroker::read_be16(const uint8_t* p) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8u) | static_cast<uint16_t>(p[1]));
}

uint32_t VjCardMultislotBroker::read_be32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u)  |
           static_cast<uint32_t>(p[3]);
}

CardBrokerSlotGeometry VjCardMultislotBroker::compute_geometry(const SlotState& s) noexcept {
    CardBrokerSlotGeometry g{};
    g.capacity     = s.capacity;
    g.user_blocks  = static_cast<uint16_t>(s.capacity);
    g.total_blocks = static_cast<uint16_t>(g.user_blocks + kCardBrokerSystemBlocks);
    uint16_t used  = 0u;
    for (const auto& kv : s.files) {
        used = static_cast<uint16_t>(used + kv.second.meta.block_count);
    }
    g.used_blocks = used;
    g.free_blocks = (g.user_blocks >= used) ? static_cast<uint16_t>(g.user_blocks - used) : uint16_t{0u};
    g.free_bytes  = static_cast<uint32_t>(g.free_blocks) * kCardBrokerSectorBytes;
    g.used_files  = static_cast<uint32_t>(s.files.size());
    g.free_files  = (kCardBrokerMaxDirFiles >= g.used_files) ? (kCardBrokerMaxDirFiles - g.used_files) : 0u;
    return g;
}

CardBrokerStatus VjCardMultislotBroker::mount_slot(uint8_t slot, CardBrokerCapacity cap) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    auto& s = slots_[slot];
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    s.mounted   = true;
    s.corrupted = false;
    s.capacity  = cap;
    s.files.clear();
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjCardMultislotBroker::unmount_slot(uint8_t slot) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    auto& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    s.mounted         = false;
    s.corrupted       = false;
    s.cooldown_frames = hotswap_cooldown_frames_;
    s.files.clear();
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjCardMultislotBroker::hotswap_slot(uint8_t slot, CardBrokerCapacity new_cap) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    auto& s = slots_[slot];
    s.mounted         = true;
    s.corrupted       = false;
    s.capacity        = new_cap;
    s.cooldown_frames = hotswap_cooldown_frames_;
    s.files.clear();
    return CardBrokerStatus::Busy;
}

CardBrokerStatus VjCardMultislotBroker::write_file(
    uint8_t slot,
    const CardBrokerFileMetadata& meta,
    std::span<const uint8_t> payload,
    bool overwrite
) {
    if (slot >= kCardBrokerSlotCount || meta.filename.empty() || meta.filename.size() > 32u) {
        return CardBrokerStatus::InvalidArg;
    }
    auto& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    if (s.corrupted) {
        return CardBrokerStatus::Broken;
    }

    const auto existing_it = s.files.find(meta.filename);
    if (existing_it != s.files.end() && !overwrite) {
        return CardBrokerStatus::Exist;
    }

    const uint16_t needed_blocks = blocks_for_bytes(static_cast<uint32_t>(payload.size()));
    const uint16_t reclaimed     = (existing_it != s.files.end()) ? existing_it->second.meta.block_count : uint16_t{0u};
    const auto geom              = compute_geometry(s);
    const uint16_t available     = static_cast<uint16_t>(geom.free_blocks + reclaimed);

    if (needed_blocks > available) {
        return CardBrokerStatus::InsSpace;
    }
    if (existing_it == s.files.end() && geom.free_files == 0u) {
        return CardBrokerStatus::InsSpace;
    }

    StoredFile sf{};
    sf.meta             = meta;
    sf.meta.block_count = needed_blocks;
    sf.meta.byte_size   = static_cast<uint32_t>(payload.size());
    sf.meta.payload_crc = compute_crc32(payload);
    sf.payload.assign(payload.begin(), payload.end());
    s.files[meta.filename] = std::move(sf);
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjCardMultislotBroker::read_file(
    uint8_t slot,
    const std::string& filename,
    std::vector<uint8_t>& out_payload,
    CardBrokerFileMetadata* out_meta
) const {
    out_payload.clear();
    if (slot >= kCardBrokerSlotCount || filename.empty()) {
        return CardBrokerStatus::InvalidArg;
    }
    const auto& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    if (s.corrupted) {
        return CardBrokerStatus::Broken;
    }

    const auto it = s.files.find(filename);
    if (it == s.files.end()) {
        return CardBrokerStatus::NoFile;
    }

    if (compute_crc32(it->second.payload) != it->second.meta.payload_crc) {
        return CardBrokerStatus::Broken;
    }
    out_payload = it->second.payload;
    if (out_meta != nullptr) {
        *out_meta = it->second.meta;
    }
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjCardMultislotBroker::delete_file(uint8_t slot, const std::string& filename) {
    if (slot >= kCardBrokerSlotCount || filename.empty()) {
        return CardBrokerStatus::InvalidArg;
    }
    auto& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    if (s.corrupted) {
        return CardBrokerStatus::Broken;
    }

    const auto it = s.files.find(filename);
    if (it == s.files.end()) {
        return CardBrokerStatus::NoFile;
    }
    s.files.erase(it);
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjCardMultislotBroker::export_file_gci(
    uint8_t slot,
    const std::string& filename,
    const std::filesystem::path& gci_path
) const {
    if (slot >= kCardBrokerSlotCount || filename.empty() || gci_path.empty()) {
        return CardBrokerStatus::InvalidArg;
    }
    const auto& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    if (s.corrupted) {
        return CardBrokerStatus::Broken;
    }
    const auto it = s.files.find(filename);
    if (it == s.files.end()) {
        return CardBrokerStatus::NoFile;
    }

    // Build 64-byte clean-room .gci header + payload
    std::array<uint8_t, kCardBrokerGciHeaderSize> hdr{};
    const std::string gid = it->second.meta.game_id.empty() ? "GVFJ08" : it->second.meta.game_id;
    for (size_t i = 0u; i < 6u && i < gid.size(); ++i) {
        hdr[i] = static_cast<uint8_t>(gid[i]);
    }
    for (size_t i = 0u; i < 32u && i < filename.size(); ++i) {
        hdr[0x08u + i] = static_cast<uint8_t>(filename[i]);
    }
    write_be32(&hdr[0x28u], it->second.meta.mod_time);
    write_be16(&hdr[0x38u], it->second.meta.block_count);
    write_be32(&hdr[0x3Au], it->second.meta.byte_size);
    write_be32(&hdr[0x3Eu - 2u], it->second.meta.payload_crc); // store CRC at 0x3C..0x3F
    // Keep byte_size at 0x34..0x37 and payload_crc at 0x3C..0x3F cleanly non-overlapping:
    write_be32(&hdr[0x34u], it->second.meta.byte_size);
    write_be16(&hdr[0x38u], it->second.meta.block_count);
    write_be16(&hdr[0x3Au], 0u);
    write_be32(&hdr[0x3Cu], it->second.meta.payload_crc);

    std::filesystem::path tmp_path = gci_path;
    tmp_path += ".tmp";

    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            return CardBrokerStatus::IoError;
        }
        ofs.write(reinterpret_cast<const char*>(hdr.data()), static_cast<std::streamsize>(hdr.size()));
        if (!it->second.payload.empty()) {
            ofs.write(
                reinterpret_cast<const char*>(it->second.payload.data()),
                static_cast<std::streamsize>(it->second.payload.size())
            );
        }
        ofs.flush();
        const bool good = ofs.good();
        ofs.close(); // Explicitly closed before atomic rename on Windows
        if (!good) {
            std::error_code ec;
            std::filesystem::remove(tmp_path, ec);
            return CardBrokerStatus::IoError;
        }
    }

    std::error_code ec;
    std::filesystem::rename(tmp_path, gci_path, ec);
    if (ec) {
        std::filesystem::remove(gci_path, ec);
        ec.clear();
        std::filesystem::rename(tmp_path, gci_path, ec);
        if (ec) {
            std::filesystem::remove(tmp_path, ec);
            return CardBrokerStatus::IoError;
        }
    }
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjCardMultislotBroker::import_file_gci(
    uint8_t slot,
    const std::filesystem::path& gci_path,
    bool overwrite
) {
    if (slot >= kCardBrokerSlotCount || gci_path.empty()) {
        return CardBrokerStatus::InvalidArg;
    }

    std::vector<uint8_t> raw;
    {
        std::ifstream ifs(gci_path, std::ios::binary);
        if (!ifs.is_open()) {
            return CardBrokerStatus::IoError;
        }
        ifs.seekg(0, std::ios::end);
        const std::streamoff sz = ifs.tellg();
        if (sz < static_cast<std::streamoff>(kCardBrokerGciHeaderSize)) {
            ifs.close();
            return CardBrokerStatus::Broken;
        }
        ifs.seekg(0, std::ios::beg);
        raw.resize(static_cast<size_t>(sz));
        ifs.read(reinterpret_cast<char*>(raw.data()), sz);
        const bool ok = ifs.good();
        ifs.close();
        if (!ok) {
            return CardBrokerStatus::IoError;
        }
    }

    CardBrokerFileMetadata meta{};
    meta.game_id.assign(reinterpret_cast<const char*>(&raw[0]), 6u);
    size_t name_len = 0u;
    while (name_len < 32u && raw[0x08u + name_len] != 0u) {
        ++name_len;
    }
    meta.filename.assign(reinterpret_cast<const char*>(&raw[0x08u]), name_len);
    meta.mod_time    = read_be32(&raw[0x28u]);
    meta.byte_size   = read_be32(&raw[0x34u]);
    meta.block_count = read_be16(&raw[0x38u]);
    const uint32_t expected_crc = read_be32(&raw[0x3Cu]);

    if (kCardBrokerGciHeaderSize + static_cast<size_t>(meta.byte_size) != raw.size()) {
        return CardBrokerStatus::Broken;
    }

    const std::span<const uint8_t> payload_span(raw.data() + kCardBrokerGciHeaderSize, meta.byte_size);
    if (compute_crc32(payload_span) != expected_crc) {
        return CardBrokerStatus::Broken;
    }

    return write_file(slot, meta, payload_span, overwrite);
}

bool VjCardMultislotBroker::inject_slot_corruption(uint8_t slot) noexcept {
    if (slot >= kCardBrokerSlotCount || !slots_[slot].mounted) {
        return false;
    }
    slots_[slot].corrupted = true;
    return true;
}

CardBrokerStatus VjCardMultislotBroker::recover_corrupted_slot(uint8_t slot) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    auto& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    s.corrupted = false;
    s.files.clear();
    return CardBrokerStatus::Ready;
}

CardBrokerSlotSnapshot VjCardMultislotBroker::slot_snapshot(uint8_t slot) const noexcept {
    CardBrokerSlotSnapshot snap{};
    snap.slot_index = slot;
    if (slot >= kCardBrokerSlotCount) {
        return snap;
    }
    const auto& s = slots_[slot];
    snap.mounted         = s.mounted;
    snap.corrupted       = s.corrupted;
    snap.cooldown_frames = s.cooldown_frames;
    snap.geometry        = compute_geometry(s);
    return snap;
}

std::vector<CardBrokerFileMetadata> VjCardMultislotBroker::list_files(uint8_t slot) const {
    std::vector<CardBrokerFileMetadata> out;
    if (slot >= kCardBrokerSlotCount || !slots_[slot].mounted) {
        return out;
    }
    out.reserve(slots_[slot].files.size());
    for (const auto& kv : slots_[slot].files) {
        out.push_back(kv.second.meta);
    }
    return out;
}

} // namespace vj::runtime
