#include "vj_prod_save_card_recovery_host.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <system_error>

namespace vj::runtime {

namespace {

constexpr uint32_t kCrc32Poly = 0xEDB88320u;

constexpr std::array<uint32_t, 256> make_crc32_table() noexcept {
    std::array<uint32_t, 256> tbl{};
    for (uint32_t i = 0u; i < 256u; ++i) {
        uint32_t c = i;
        for (int bit = 0; bit < 8; ++bit) {
            c = ((c & 1u) != 0u) ? ((c >> 1u) ^ kCrc32Poly) : (c >> 1u);
        }
        tbl[i] = c;
    }
    return tbl;
}

constexpr std::array<uint32_t, 256> kCrc32Table = make_crc32_table();

// Bank envelope:
// [0..7]   "VJSAVE04" (8 bytes)
// [8..13]  "GVFJ08"   (6 bytes)
// [14..15] format version (BE16 = 1)
// [16..19] slot_count (BE32 = 3)
// [20..23] payload_crc32 (BE32 over all 3 slot records)
// [24..]   3 * kCkptSaveRecordBytes (3 * 52 = 156 bytes)
constexpr std::size_t kBankEnvelopeHeaderBytes = 24u;
constexpr std::size_t kBankEnvelopeTotalBytes =
    kBankEnvelopeHeaderBytes +
    (vj::decompiled::kCkptSaveSlotCount * vj::decompiled::kCkptSaveRecordBytes);

bool is_valid_slot_data(const vj::decompiled::CkptSaveSlotData& s) noexcept {
    if (s.slot_index >= static_cast<uint8_t>(vj::decompiled::kCkptSaveSlotCount)) {
        return false;
    }
    if (static_cast<uint8_t>(s.hero) > static_cast<uint8_t>(vj::decompiled::CkptSaveHero::CaptainBlue)) {
        return false;
    }
    if (s.v_watch_heart_level < 1u || s.v_watch_heart_level > 10u) {
        return false;
    }
    if (s.v_watch_vfx_level < 1u || s.v_watch_vfx_level > 10u) {
        return false;
    }
    if (s.current_episode < 1u || s.current_episode > static_cast<uint8_t>(vj::decompiled::kCkptSaveEpisodeCount)) {
        return false;
    }
    for (const auto r : s.best_ranks) {
        if (static_cast<uint8_t>(r) > static_cast<uint8_t>(vj::decompiled::CkptSaveRank::RainbowV)) {
            return false;
        }
    }
    return true;
}

} // namespace

VjProdSaveCardRecoveryHost::VjProdSaveCardRecoveryHost(ProdSaveCardConfig cfg)
    : cfg_(std::move(cfg)) {
    reset();
}

void VjProdSaveCardRecoveryHost::reset() {
    for (auto& s : slots_) {
        s = InternalSlot{};
    }
    for (std::size_t i = 0u; i < bank_.size(); ++i) {
        bank_[i] = vj::decompiled::CkptSaveSlotData{};
        bank_[i].slot_index = static_cast<uint8_t>(i);
    }
    rewind_ring_.clear();
    rewind_active_ = false;
}

uint32_t VjProdSaveCardRecoveryHost::compute_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (const uint8_t b : data) {
        crc = kCrc32Table[(crc ^ static_cast<uint32_t>(b)) & 0xFFu] ^ (crc >> 8u);
    }
    return crc ^ 0xFFFFFFFFu;
}

uint16_t VjProdSaveCardRecoveryHost::blocks_for_bytes(uint32_t byte_size) noexcept {
    if (byte_size == 0u) {
        return 1u;
    }
    const uint32_t blocks = (byte_size + kProdSaveSectorBytes - 1u) / kProdSaveSectorBytes;
    return static_cast<uint16_t>((std::min)(blocks, static_cast<uint32_t>(0xFFFFu)));
}

void VjProdSaveCardRecoveryHost::write_be16(uint8_t* dst, uint16_t val) noexcept {
    dst[0] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    dst[1] = static_cast<uint8_t>(val & 0xFFu);
}

void VjProdSaveCardRecoveryHost::write_be32(uint8_t* dst, uint32_t val) noexcept {
    dst[0] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    dst[1] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    dst[2] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    dst[3] = static_cast<uint8_t>(val & 0xFFu);
}

uint16_t VjProdSaveCardRecoveryHost::read_be16(const uint8_t* src) noexcept {
    return static_cast<uint16_t>(
        (static_cast<uint16_t>(src[0]) << 8u) |
        static_cast<uint16_t>(src[1])
    );
}

uint32_t VjProdSaveCardRecoveryHost::read_be32(const uint8_t* src) noexcept {
    return (static_cast<uint32_t>(src[0]) << 24u) |
           (static_cast<uint32_t>(src[1]) << 16u) |
           (static_cast<uint32_t>(src[2]) << 8u) |
           static_cast<uint32_t>(src[3]);
}

CardBrokerSlotGeometry VjProdSaveCardRecoveryHost::compute_geometry(const InternalSlot& s) noexcept {
    CardBrokerSlotGeometry geo{};
    geo.capacity     = s.capacity;
    geo.user_blocks  = static_cast<uint16_t>(s.capacity);
    geo.total_blocks = static_cast<uint16_t>(geo.user_blocks + kCardBrokerSystemBlocks);
    uint32_t used_blk = 0u;
    for (const auto& [name, stored] : s.files) {
        (void)name;
        used_blk += static_cast<uint32_t>(stored.meta.block_count);
    }
    const uint16_t clamped_used = static_cast<uint16_t>(
        (std::min)(used_blk, static_cast<uint32_t>(geo.user_blocks))
    );
    geo.used_blocks = clamped_used;
    geo.free_blocks = static_cast<uint16_t>(geo.user_blocks - clamped_used);
    geo.free_bytes  = static_cast<uint32_t>(geo.free_blocks) * kProdSaveSectorBytes;
    geo.used_files  = static_cast<uint32_t>(s.files.size());
    geo.free_files  = (geo.used_files < kCardBrokerMaxDirFiles)
                          ? (kCardBrokerMaxDirFiles - geo.used_files)
                          : 0u;
    return geo;
}

CardBrokerStatus VjProdSaveCardRecoveryHost::mount_slot(uint8_t slot, CardBrokerCapacity cap) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    InternalSlot& s = slots_[slot];
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    s.mounted   = true;
    s.corrupted = false;
    s.capacity  = cap;
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjProdSaveCardRecoveryHost::unmount_slot(uint8_t slot) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    InternalSlot& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    s.mounted = false;
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjProdSaveCardRecoveryHost::hotswap_slot(uint8_t slot, CardBrokerCapacity new_cap) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    InternalSlot& s = slots_[slot];
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    s.mounted         = true;
    s.corrupted       = false;
    s.capacity        = new_cap;
    s.files.clear();
    s.cooldown_frames = cfg_.hotswap_cooldown_frames;
    return CardBrokerStatus::Ready;
}

void VjProdSaveCardRecoveryHost::step_frame() noexcept {
    for (auto& s : slots_) {
        if (s.cooldown_frames > 0u) {
            --s.cooldown_frames;
        }
    }
}

CardBrokerStatus VjProdSaveCardRecoveryHost::write_slot_file(
    uint8_t slot,
    const CardBrokerFileMetadata& meta,
    std::span<const uint8_t> payload,
    bool overwrite
) {
    if (slot >= kCardBrokerSlotCount || meta.filename.empty() || meta.filename.size() > 32u) {
        return CardBrokerStatus::InvalidArg;
    }
    InternalSlot& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    if (s.corrupted) {
        return CardBrokerStatus::Broken;
    }

    const auto existing = s.files.find(meta.filename);
    if (existing != s.files.end() && !overwrite) {
        return CardBrokerStatus::Exist;
    }

    const uint16_t needed_blocks = blocks_for_bytes(static_cast<uint32_t>(payload.size()));
    const CardBrokerSlotGeometry geo = compute_geometry(s);
    const uint16_t reclaimable = (existing != s.files.end()) ? existing->second.meta.block_count : 0u;
    const uint32_t available_blocks = static_cast<uint32_t>(geo.free_blocks) + static_cast<uint32_t>(reclaimable);
    if (static_cast<uint32_t>(needed_blocks) > available_blocks) {
        return CardBrokerStatus::InsSpace;
    }
    if (existing == s.files.end() && geo.free_files == 0u) {
        return CardBrokerStatus::InsSpace;
    }

    StoredCardFile stored{};
    stored.meta             = meta;
    stored.meta.block_count = needed_blocks;
    stored.meta.byte_size   = static_cast<uint32_t>(payload.size());
    stored.meta.payload_crc = compute_crc32(payload);
    stored.payload.assign(payload.begin(), payload.end());
    s.files[meta.filename] = std::move(stored);
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjProdSaveCardRecoveryHost::read_slot_file(
    uint8_t slot,
    const std::string& filename,
    std::vector<uint8_t>& out_payload,
    CardBrokerFileMetadata* out_meta
) const {
    if (slot >= kCardBrokerSlotCount || filename.empty()) {
        return CardBrokerStatus::InvalidArg;
    }
    const InternalSlot& s = slots_[slot];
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
    out_payload = it->second.payload;
    if (out_meta != nullptr) {
        *out_meta = it->second.meta;
    }
    return CardBrokerStatus::Ready;
}

CardBrokerStatus VjProdSaveCardRecoveryHost::delete_slot_file(uint8_t slot, const std::string& filename) {
    if (slot >= kCardBrokerSlotCount || filename.empty()) {
        return CardBrokerStatus::InvalidArg;
    }
    InternalSlot& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    if (s.cooldown_frames > 0u) {
        return CardBrokerStatus::Busy;
    }
    if (s.corrupted) {
        return CardBrokerStatus::Broken;
    }
    if (s.files.erase(filename) == 0u) {
        return CardBrokerStatus::NoFile;
    }
    return CardBrokerStatus::Ready;
}

bool VjProdSaveCardRecoveryHost::inject_slot_corruption(uint8_t slot) noexcept {
    if (slot >= kCardBrokerSlotCount || !slots_[slot].mounted) {
        return false;
    }
    slots_[slot].corrupted = true;
    return true;
}

CardBrokerStatus VjProdSaveCardRecoveryHost::recover_corrupted_slot(uint8_t slot) {
    if (slot >= kCardBrokerSlotCount) {
        return CardBrokerStatus::InvalidArg;
    }
    InternalSlot& s = slots_[slot];
    if (!s.mounted) {
        return CardBrokerStatus::NoCard;
    }
    s.corrupted = false;
    s.files.clear();
    return CardBrokerStatus::Ready;
}

ProdCardSlotInfo VjProdSaveCardRecoveryHost::slot_info(uint8_t slot) const noexcept {
    ProdCardSlotInfo info{};
    info.slot_index = slot;
    if (slot >= kCardBrokerSlotCount) {
        return info;
    }
    const InternalSlot& s = slots_[slot];
    info.mounted         = s.mounted;
    info.corrupted       = s.corrupted;
    info.cooldown_frames = s.cooldown_frames;
    info.geometry        = compute_geometry(s);
    return info;
}

bool VjProdSaveCardRecoveryHost::set_checkpoint_slot(
    std::size_t slot_idx,
    const vj::decompiled::CkptSaveSlotData& data
) noexcept {
    if (slot_idx >= vj::decompiled::kCkptSaveSlotCount) {
        return false;
    }
    vj::decompiled::CkptSaveSlotData copy = data;
    copy.slot_index = static_cast<uint8_t>(slot_idx);
    if (!is_valid_slot_data(copy)) {
        return false;
    }
    bank_[slot_idx] = copy;
    return true;
}

vj::decompiled::CkptSaveSlotData VjProdSaveCardRecoveryHost::merge_checkpoint_slots(
    const vj::decompiled::CkptSaveSlotData& primary,
    const vj::decompiled::CkptSaveSlotData& secondary
) const noexcept {
    vj::decompiled::CkptSaveSlotData merged = primary;
    merged.cleared_episodes_mask = static_cast<uint8_t>(primary.cleared_episodes_mask | secondary.cleared_episodes_mask);
    merged.v_watch_heart_level   = (std::max)(primary.v_watch_heart_level, secondary.v_watch_heart_level);
    merged.v_watch_vfx_level     = (std::max)(primary.v_watch_vfx_level, secondary.v_watch_vfx_level);
    merged.current_episode       = (std::max)(primary.current_episode, secondary.current_episode);
    merged.v_watch_moves_mask    = static_cast<uint16_t>(primary.v_watch_moves_mask | secondary.v_watch_moves_mask);
    merged.difficulty_flags      = primary.difficulty_flags | secondary.difficulty_flags;
    merged.v_points              = (std::max)(primary.v_points, secondary.v_points);
    merged.playtime_seconds      = (std::max)(primary.playtime_seconds, secondary.playtime_seconds);
    merged.save_timestamp_sec    = (std::max)(primary.save_timestamp_sec, secondary.save_timestamp_sec);
    for (std::size_t ep = 0u; ep < vj::decompiled::kCkptSaveEpisodeCount; ++ep) {
        const uint8_t r1 = static_cast<uint8_t>(primary.best_ranks[ep]);
        const uint8_t r2 = static_cast<uint8_t>(secondary.best_ranks[ep]);
        merged.best_ranks[ep] = static_cast<vj::decompiled::CkptSaveRank>((std::max)(r1, r2));
    }
    return merged;
}

bool VjProdSaveCardRecoveryHost::encode_single_slot(
    const vj::decompiled::CkptSaveSlotData& slot,
    std::array<uint8_t, vj::decompiled::kCkptSaveRecordBytes>& out_record
) noexcept {
    if (!is_valid_slot_data(slot)) {
        return false;
    }
    out_record.fill(0u);
    std::memcpy(out_record.data(), kProdSaveMagic.data(), vj::decompiled::kCkptSaveMagicBytes);
    write_be16(out_record.data() + 8u, vj::decompiled::kCkptSaveFormatVersion);
    write_be16(out_record.data() + 10u, 0u);

    uint8_t* p = out_record.data() + vj::decompiled::kCkptSaveHeaderBytes;
    p[0] = slot.slot_index;
    p[1] = static_cast<uint8_t>(slot.hero);
    p[2] = slot.cleared_episodes_mask;
    p[3] = slot.v_watch_heart_level;
    p[4] = slot.v_watch_vfx_level;
    p[5] = slot.current_episode;
    write_be16(p + 6u, slot.v_watch_moves_mask);
    write_be32(p + 8u, slot.difficulty_flags);
    write_be32(p + 12u, slot.v_points);
    write_be32(p + 16u, slot.playtime_seconds);
    write_be32(p + 20u, slot.save_timestamp_sec);
    for (std::size_t ep = 0u; ep < vj::decompiled::kCkptSaveEpisodeCount; ++ep) {
        p[24u + ep] = static_cast<uint8_t>(slot.best_ranks[ep]);
    }
    // Remaining 5 bytes in 36-byte payload stay zeroed.

    const uint32_t crc = compute_crc32(std::span<const uint8_t>(p, vj::decompiled::kCkptSavePayloadBytes));
    write_be32(out_record.data() + 12u, crc);
    return true;
}

vj::decompiled::CkptSaveDecodeStatus VjProdSaveCardRecoveryHost::decode_single_slot(
    std::span<const uint8_t> record,
    vj::decompiled::CkptSaveSlotData& out_slot
) noexcept {
    if (record.size() < vj::decompiled::kCkptSaveRecordBytes) {
        return vj::decompiled::CkptSaveDecodeStatus::TruncatedBuffer;
    }
    if (std::memcmp(record.data(), kProdSaveMagic.data(), vj::decompiled::kCkptSaveMagicBytes) != 0) {
        return vj::decompiled::CkptSaveDecodeStatus::BadMagic;
    }
    const uint16_t ver = read_be16(record.data() + 8u);
    if (ver != vj::decompiled::kCkptSaveFormatVersion) {
        return vj::decompiled::CkptSaveDecodeStatus::UnsupportedVersion;
    }
    const uint32_t expected_crc = read_be32(record.data() + 12u);
    const uint8_t* p = record.data() + vj::decompiled::kCkptSaveHeaderBytes;
    const uint32_t actual_crc = compute_crc32(std::span<const uint8_t>(p, vj::decompiled::kCkptSavePayloadBytes));
    if (expected_crc != actual_crc) {
        return vj::decompiled::CkptSaveDecodeStatus::CrcMismatch;
    }

    vj::decompiled::CkptSaveSlotData s{};
    s.slot_index            = p[0];
    s.hero                  = static_cast<vj::decompiled::CkptSaveHero>(p[1]);
    s.cleared_episodes_mask = p[2];
    s.v_watch_heart_level   = p[3];
    s.v_watch_vfx_level     = p[4];
    s.current_episode       = p[5];
    s.v_watch_moves_mask    = read_be16(p + 6u);
    s.difficulty_flags      = read_be32(p + 8u);
    s.v_points              = read_be32(p + 12u);
    s.playtime_seconds      = read_be32(p + 16u);
    s.save_timestamp_sec    = read_be32(p + 20u);
    for (std::size_t ep = 0u; ep < vj::decompiled::kCkptSaveEpisodeCount; ++ep) {
        s.best_ranks[ep] = static_cast<vj::decompiled::CkptSaveRank>(p[24u + ep]);
    }
    if (!is_valid_slot_data(s)) {
        return vj::decompiled::CkptSaveDecodeStatus::InvalidFieldRange;
    }
    out_slot = s;
    return vj::decompiled::CkptSaveDecodeStatus::Ok;
}

bool VjProdSaveCardRecoveryHost::encode_checkpoint_bank(
    const std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount>& slots,
    std::vector<uint8_t>& out_bytes
) {
    out_bytes.assign(kBankEnvelopeTotalBytes, 0u);
    std::memcpy(out_bytes.data(), kProdSaveMagic.data(), 8u);
    std::memcpy(out_bytes.data() + 8u, kProdSaveGameId.data(), 6u);
    write_be16(out_bytes.data() + 14u, kProdSaveBankVersion);
    write_be32(out_bytes.data() + 16u, static_cast<uint32_t>(vj::decompiled::kCkptSaveSlotCount));

    for (std::size_t i = 0u; i < vj::decompiled::kCkptSaveSlotCount; ++i) {
        std::array<uint8_t, vj::decompiled::kCkptSaveRecordBytes> rec{};
        if (!encode_single_slot(slots[i], rec)) {
            out_bytes.clear();
            return false;
        }
        std::memcpy(
            out_bytes.data() + kBankEnvelopeHeaderBytes + (i * vj::decompiled::kCkptSaveRecordBytes),
            rec.data(),
            rec.size()
        );
    }

    const uint32_t bank_crc = compute_crc32(
        std::span<const uint8_t>(
            out_bytes.data() + kBankEnvelopeHeaderBytes,
            kBankEnvelopeTotalBytes - kBankEnvelopeHeaderBytes
        )
    );
    write_be32(out_bytes.data() + 20u, bank_crc);
    return true;
}

vj::decompiled::CkptSaveDecodeStatus VjProdSaveCardRecoveryHost::decode_checkpoint_bank(
    std::span<const uint8_t> bytes,
    std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount>& out_slots
) noexcept {
    if (bytes.size() < kBankEnvelopeTotalBytes) {
        return vj::decompiled::CkptSaveDecodeStatus::TruncatedBuffer;
    }
    if (std::memcmp(bytes.data(), kProdSaveMagic.data(), 8u) != 0 ||
        std::memcmp(bytes.data() + 8u, kProdSaveGameId.data(), 6u) != 0) {
        return vj::decompiled::CkptSaveDecodeStatus::BadMagic;
    }
    const uint16_t ver = read_be16(bytes.data() + 14u);
    if (ver != kProdSaveBankVersion) {
        return vj::decompiled::CkptSaveDecodeStatus::UnsupportedVersion;
    }
    const uint32_t count = read_be32(bytes.data() + 16u);
    if (count != static_cast<uint32_t>(vj::decompiled::kCkptSaveSlotCount)) {
        return vj::decompiled::CkptSaveDecodeStatus::InvalidFieldRange;
    }
    const uint32_t expected_crc = read_be32(bytes.data() + 20u);
    const uint32_t actual_crc = compute_crc32(
        std::span<const uint8_t>(
            bytes.data() + kBankEnvelopeHeaderBytes,
            kBankEnvelopeTotalBytes - kBankEnvelopeHeaderBytes
        )
    );
    if (expected_crc != actual_crc) {
        return vj::decompiled::CkptSaveDecodeStatus::CrcMismatch;
    }

    std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount> decoded{};
    for (std::size_t i = 0u; i < vj::decompiled::kCkptSaveSlotCount; ++i) {
        const std::size_t offset = kBankEnvelopeHeaderBytes + (i * vj::decompiled::kCkptSaveRecordBytes);
        const auto status = decode_single_slot(
            bytes.subspan(offset, vj::decompiled::kCkptSaveRecordBytes),
            decoded[i]
        );
        if (status != vj::decompiled::CkptSaveDecodeStatus::Ok) {
            return status;
        }
    }
    out_slots = decoded;
    return vj::decompiled::CkptSaveDecodeStatus::Ok;
}

std::filesystem::path VjProdSaveCardRecoveryHost::primary_save_path() const {
    return cfg_.saves_root / (cfg_.game_id + "_" + cfg_.save_filename + ".vjsav");
}

std::filesystem::path VjProdSaveCardRecoveryHost::backup_save_path() const {
    return cfg_.saves_root / (cfg_.game_id + "_" + cfg_.save_filename + ".vjsav.bak");
}

std::filesystem::path VjProdSaveCardRecoveryHost::temp_save_path() const {
    return cfg_.saves_root / (cfg_.game_id + "_" + cfg_.save_filename + ".vjsav.tmp");
}

bool VjProdSaveCardRecoveryHost::write_file_closed(
    const std::filesystem::path& path,
    std::span<const uint8_t> data,
    std::string& out_err
) {
    std::error_code ec{};
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            out_err = "Failed to create save directory: " + ec.message();
            return false;
        }
    }
    {
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            out_err = "Failed to open output file for write: " + path.string();
            return false;
        }
        if (!data.empty()) {
            ofs.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        }
        ofs.flush();
        if (!ofs.good()) {
            out_err = "Stream write failed for: " + path.string();
            return false;
        }
        ofs.close();
    }
    return true;
}

bool VjProdSaveCardRecoveryHost::read_file_closed(
    const std::filesystem::path& path,
    std::vector<uint8_t>& out_data,
    std::string& out_err
) {
    out_data.clear();
    {
        std::ifstream ifs(path, std::ios::binary | std::ios::ate);
        if (!ifs.is_open()) {
            out_err = "Failed to open input file: " + path.string();
            return false;
        }
        const std::streamoff sz = ifs.tellg();
        if (sz < 0) {
            out_err = "Failed to query file size: " + path.string();
            return false;
        }
        ifs.seekg(0, std::ios::beg);
        out_data.resize(static_cast<std::size_t>(sz));
        if (sz > 0) {
            ifs.read(reinterpret_cast<char*>(out_data.data()), static_cast<std::streamsize>(sz));
            if (!ifs.good()) {
                out_data.clear();
                out_err = "Stream read failed for: " + path.string();
                return false;
            }
        }
        ifs.close();
    }
    return true;
}

bool VjProdSaveCardRecoveryHost::replace_file_atomic(
    const std::filesystem::path& src_tmp,
    const std::filesystem::path& dst_target,
    std::string& out_err
) {
    std::error_code ec{};
    std::filesystem::rename(src_tmp, dst_target, ec);
    if (!ec) {
        return true;
    }
    // Windows fallback when destination already exists: remove closed dst, then rename.
    std::error_code rm_ec{};
    std::filesystem::remove(dst_target, rm_ec);
    ec.clear();
    std::filesystem::rename(src_tmp, dst_target, ec);
    if (ec) {
        out_err = "Atomic rename failed: " + ec.message();
        return false;
    }
    return true;
}

ProdSaveSyncReport VjProdSaveCardRecoveryHost::commit_atomic_save() {
    ProdSaveSyncReport report{};
    const auto primary = primary_save_path();
    const auto backup  = backup_save_path();
    const auto tmp     = temp_save_path();
    report.primary_path = primary.string();
    report.backup_path  = backup.string();

    std::vector<uint8_t> encoded{};
    if (!encode_checkpoint_bank(bank_, encoded)) {
        report.message = "Failed to encode GVFJ08 checkpoint bank";
        return report;
    }

    // Rotate existing healthy primary into .bak before replacing primary.
    std::error_code exists_ec{};
    if (std::filesystem::exists(primary, exists_ec) && !exists_ec) {
        std::vector<uint8_t> existing_bytes{};
        std::string read_err{};
        if (read_file_closed(primary, existing_bytes, read_err)) {
            std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount> check_slots{};
            if (decode_checkpoint_bank(existing_bytes, check_slots) == vj::decompiled::CkptSaveDecodeStatus::Ok) {
                std::string bak_err{};
                const auto bak_tmp = cfg_.saves_root / (cfg_.game_id + "_" + cfg_.save_filename + ".vjsav.bak.tmp");
                if (write_file_closed(bak_tmp, existing_bytes, bak_err)) {
                    (void)replace_file_atomic(bak_tmp, backup, bak_err);
                }
            }
        }
    }

    std::string io_err{};
    if (!write_file_closed(tmp, encoded, io_err)) {
        report.message = io_err;
        return report;
    }
    if (!replace_file_atomic(tmp, primary, io_err)) {
        report.message = io_err;
        return report;
    }

    // Mirror into mounted primary slot if ready.
    if (cfg_.primary_slot < kCardBrokerSlotCount &&
        slots_[cfg_.primary_slot].mounted &&
        !slots_[cfg_.primary_slot].corrupted &&
        slots_[cfg_.primary_slot].cooldown_frames == 0u) {
        CardBrokerFileMetadata meta{};
        meta.game_id           = cfg_.game_id;
        meta.filename          = cfg_.save_filename;
        meta.banner_title_utf8 = "Viewtiful Joe";
        meta.comment_utf8      = "GVFJ08 Save Bank";
        (void)write_slot_file(cfg_.primary_slot, meta, encoded, true);
    }

    report.ok                   = true;
    report.atomic_tmp_committed = true;
    report.payload_bytes        = static_cast<uint32_t>(encoded.size());
    report.payload_crc32        = compute_crc32(encoded);
    report.message              = "Atomic commit succeeded";
    return report;
}

ProdSaveSyncReport VjProdSaveCardRecoveryHost::load_or_recover_save() {
    ProdSaveSyncReport report{};
    const auto primary = primary_save_path();
    const auto backup  = backup_save_path();
    const auto tmp     = temp_save_path();
    report.primary_path = primary.string();
    report.backup_path  = backup.string();

    std::vector<uint8_t> raw{};
    std::string err{};
    std::array<vj::decompiled::CkptSaveSlotData, vj::decompiled::kCkptSaveSlotCount> decoded{};

    if (read_file_closed(primary, raw, err) &&
        decode_checkpoint_bank(raw, decoded) == vj::decompiled::CkptSaveDecodeStatus::Ok) {
        bank_ = decoded;
        if (cfg_.primary_slot < kCardBrokerSlotCount &&
            slots_[cfg_.primary_slot].mounted &&
            !slots_[cfg_.primary_slot].corrupted &&
            slots_[cfg_.primary_slot].cooldown_frames == 0u) {
            CardBrokerFileMetadata meta{};
            meta.game_id  = cfg_.game_id;
            meta.filename = cfg_.save_filename;
            (void)write_slot_file(cfg_.primary_slot, meta, raw, true);
        }
        report.ok            = true;
        report.payload_bytes = static_cast<uint32_t>(raw.size());
        report.payload_crc32 = compute_crc32(raw);
        report.message       = "Loaded healthy primary save";
        return report;
    }

    // Primary missing or corrupted -> attempt automatic recovery from .bak.
    std::vector<uint8_t> bak_raw{};
    std::string bak_err{};
    if (read_file_closed(backup, bak_raw, bak_err) &&
        decode_checkpoint_bank(bak_raw, decoded) == vj::decompiled::CkptSaveDecodeStatus::Ok) {
        bank_ = decoded;
        std::string restore_err{};
        if (write_file_closed(tmp, bak_raw, restore_err)) {
            (void)replace_file_atomic(tmp, primary, restore_err);
        }
        if (cfg_.primary_slot < kCardBrokerSlotCount &&
            slots_[cfg_.primary_slot].mounted &&
            !slots_[cfg_.primary_slot].corrupted &&
            slots_[cfg_.primary_slot].cooldown_frames == 0u) {
            CardBrokerFileMetadata meta{};
            meta.game_id  = cfg_.game_id;
            meta.filename = cfg_.save_filename;
            (void)write_slot_file(cfg_.primary_slot, meta, bak_raw, true);
        }
        report.ok                    = true;
        report.recovered_from_backup = true;
        report.atomic_tmp_committed  = true;
        report.payload_bytes         = static_cast<uint32_t>(bak_raw.size());
        report.payload_crc32         = compute_crc32(bak_raw);
        report.message               = "Recovered corrupted primary save from .bak";
        return report;
    }

    report.ok      = false;
    report.message = "Both primary and backup saves are missing or corrupted";
    return report;
}

bool VjProdSaveCardRecoveryHost::begin_rewind_session(
    std::span<const uint8_t> initial_mem1,
    const ProdRewindCpuState& initial_cpu,
    uint64_t start_frame
) {
    if (initial_mem1.empty() || cfg_.rewind_ring_capacity == 0u) {
        return false;
    }
    rewind_ring_.clear();
    ProdRewindFrameSnapshot snap{};
    snap.frame_index = start_frame;
    snap.cpu         = initial_cpu;
    snap.mem1_bytes  = initial_mem1.size();
    snap.mem1_crc32  = compute_crc32(initial_mem1);
    snap.mem1_image.assign(initial_mem1.begin(), initial_mem1.end());
    rewind_ring_.push_back(std::move(snap));
    rewind_active_ = true;
    return true;
}

bool VjProdSaveCardRecoveryHost::capture_rewind_frame(
    uint64_t frame_index,
    const ProdTasPadSample& pad,
    const ProdRewindCpuState& cpu,
    std::span<const uint8_t> mem1_bytes
) {
    if (!rewind_active_ || mem1_bytes.empty()) {
        return false;
    }
    if (!rewind_ring_.empty() && frame_index <= rewind_ring_.back().frame_index) {
        return false;
    }
    ProdRewindFrameSnapshot snap{};
    snap.frame_index = frame_index;
    snap.pad         = pad;
    snap.cpu         = cpu;
    snap.mem1_bytes  = mem1_bytes.size();
    snap.mem1_crc32  = compute_crc32(mem1_bytes);
    snap.mem1_image.assign(mem1_bytes.begin(), mem1_bytes.end());
    rewind_ring_.push_back(std::move(snap));
    while (rewind_ring_.size() > cfg_.rewind_ring_capacity) {
        rewind_ring_.pop_front();
    }
    return true;
}

ProdRewindResult VjProdSaveCardRecoveryHost::rewind_to_frame(
    uint64_t target_frame,
    std::vector<uint8_t>& out_mem1,
    ProdRewindCpuState& out_cpu,
    ProdTasPadSample* out_pad
) {
    ProdRewindResult res{};
    if (!rewind_active_ || rewind_ring_.empty()) {
        res.message = "Rewind session is not active";
        return res;
    }
    std::size_t found_idx = rewind_ring_.size();
    for (std::size_t i = 0u; i < rewind_ring_.size(); ++i) {
        if (rewind_ring_[i].frame_index == target_frame) {
            found_idx = i;
            break;
        }
    }
    if (found_idx == rewind_ring_.size()) {
        res.message = "Target frame not present in rewind ring";
        return res;
    }

    const ProdRewindFrameSnapshot& snap = rewind_ring_[found_idx];
    out_mem1 = snap.mem1_image;
    out_cpu  = snap.cpu;
    if (out_pad != nullptr) {
        *out_pad = snap.pad;
    }

    // Trim future frames above target_frame to maintain causal consistency.
    while (rewind_ring_.size() > found_idx + 1u) {
        rewind_ring_.pop_back();
    }

    res.ok             = true;
    res.restored_frame = snap.frame_index;
    res.restored_crc32 = snap.mem1_crc32;
    res.message        = "Rewind restored byte-identical MEM1 snapshot";
    return res;
}

ProdRewindResult VjProdSaveCardRecoveryHost::rewind_by_frames(
    std::size_t frame_delta,
    std::vector<uint8_t>& out_mem1,
    ProdRewindCpuState& out_cpu,
    ProdTasPadSample* out_pad
) {
    ProdRewindResult res{};
    if (!rewind_active_ || rewind_ring_.empty()) {
        res.message = "Rewind session is not active";
        return res;
    }
    if (frame_delta >= rewind_ring_.size()) {
        res.message = "Requested rewind delta exceeds buffered ring history";
        return res;
    }
    const std::size_t target_idx = (rewind_ring_.size() - 1u) - frame_delta;
    return rewind_to_frame(rewind_ring_[target_idx].frame_index, out_mem1, out_cpu, out_pad);
}

bool VjProdSaveCardRecoveryHost::verify_frame_mem1_crc(
    uint64_t frame_index,
    std::span<const uint8_t> live_mem1
) const noexcept {
    for (const auto& snap : rewind_ring_) {
        if (snap.frame_index == frame_index) {
            return snap.mem1_bytes == live_mem1.size() &&
                   snap.mem1_crc32 == compute_crc32(live_mem1);
        }
    }
    return false;
}

uint64_t VjProdSaveCardRecoveryHost::latest_rewind_frame() const noexcept {
    return rewind_ring_.empty() ? 0ull : rewind_ring_.back().frame_index;
}

uint64_t VjProdSaveCardRecoveryHost::oldest_rewind_frame() const noexcept {
    return rewind_ring_.empty() ? 0ull : rewind_ring_.front().frame_index;
}

} // namespace vj::runtime
