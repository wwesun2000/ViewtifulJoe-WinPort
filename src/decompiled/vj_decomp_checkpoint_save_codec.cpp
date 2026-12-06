#include "vj_decomp_checkpoint_save_codec.hpp"

#include <algorithm>

namespace vj::decompiled {

namespace {

constexpr std::array<uint8_t, kCkptSaveMagicBytes> kSaveMagic = {
    'V', 'J', 'S', 'A', 'V', 'E', '0', '4'
};

} // namespace

uint32_t CkptSaveSlotData::to_gsys_unlock_mask() const noexcept {
    uint32_t mask = 0u;
    if ((difficulty_flags & kCkptFlagVRatedUnlocked) != 0u) {
        mask |= 0x01u;
    }
    if ((difficulty_flags & kCkptFlagUltraVRated) != 0u) {
        mask |= 0x02u;
    }
    return mask;
}

uint32_t VjDecompCheckpointSaveCodec::compute_crc32(std::span<const uint8_t> data) noexcept {
    uint32_t crc = 0xFFFFFFFFu;
    for (const uint8_t byte : data) {
        crc ^= static_cast<uint32_t>(byte);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

bool VjDecompCheckpointSaveCodec::encode_slot(
    const CkptSaveSlotData& slot,
    std::vector<uint8_t>& out_bytes
) {
    if (slot.slot_index >= kCkptSaveSlotCount ||
        slot.current_episode == 0u ||
        slot.current_episode > kCkptSaveEpisodeCount) {
        return false;
    }

    out_bytes.assign(kCkptSaveRecordBytes, uint8_t{0u});
    for (size_t i = 0u; i < kCkptSaveMagicBytes; ++i) {
        out_bytes[i] = kSaveMagic[i];
    }
    write_be16(&out_bytes[8u], kCkptSaveFormatVersion);
    write_be16(&out_bytes[10u], 0u);

    uint8_t* p = &out_bytes[kCkptSaveHeaderBytes];
    p[0u] = slot.slot_index;
    p[1u] = static_cast<uint8_t>(slot.hero);
    p[2u] = static_cast<uint8_t>(slot.cleared_episodes_mask & 0x7Fu);
    p[3u] = slot.v_watch_heart_level;
    p[4u] = slot.v_watch_vfx_level;
    p[5u] = slot.current_episode;
    write_be16(&p[6u], slot.v_watch_moves_mask);
    write_be32(&p[8u], slot.difficulty_flags);
    write_be32(&p[12u], slot.v_points);
    write_be32(&p[16u], slot.playtime_seconds);
    write_be32(&p[20u], slot.save_timestamp_sec);
    for (size_t i = 0u; i < kCkptSaveEpisodeCount; ++i) {
        p[24u + i] = static_cast<uint8_t>(slot.best_ranks[i]);
    }

    const uint32_t crc = compute_crc32(
        std::span<const uint8_t>(p, kCkptSavePayloadBytes)
    );
    write_be32(&out_bytes[12u], crc);
    return true;
}

CkptSaveDecodeStatus VjDecompCheckpointSaveCodec::decode_slot(
    std::span<const uint8_t> bytes,
    CkptSaveSlotData& out_slot
) noexcept {
    if (bytes.size() < kCkptSaveRecordBytes) {
        return CkptSaveDecodeStatus::TruncatedBuffer;
    }
    for (size_t i = 0u; i < kCkptSaveMagicBytes; ++i) {
        if (bytes[i] != kSaveMagic[i]) {
            return CkptSaveDecodeStatus::BadMagic;
        }
    }
    const uint16_t ver = read_be16(&bytes[8u]);
    if (ver != kCkptSaveFormatVersion) {
        return CkptSaveDecodeStatus::UnsupportedVersion;
    }

    const uint32_t expected_crc = read_be32(&bytes[12u]);
    const uint8_t* p = &bytes[kCkptSaveHeaderBytes];
    const uint32_t actual_crc = compute_crc32(
        std::span<const uint8_t>(p, kCkptSavePayloadBytes)
    );
    if (actual_crc != expected_crc) {
        return CkptSaveDecodeStatus::CrcMismatch;
    }

    const uint8_t slot_idx = p[0u];
    const uint8_t hero_raw = p[1u];
    const uint8_t cur_ep   = p[5u];
    if (slot_idx >= kCkptSaveSlotCount || hero_raw > 3u ||
        cur_ep == 0u || cur_ep > kCkptSaveEpisodeCount) {
        return CkptSaveDecodeStatus::InvalidFieldRange;
    }

    CkptSaveSlotData decoded{};
    decoded.slot_index            = slot_idx;
    decoded.hero                  = static_cast<CkptSaveHero>(hero_raw);
    decoded.cleared_episodes_mask = static_cast<uint8_t>(p[2u] & 0x7Fu);
    decoded.v_watch_heart_level   = p[3u];
    decoded.v_watch_vfx_level     = p[4u];
    decoded.current_episode       = cur_ep;
    decoded.v_watch_moves_mask    = read_be16(&p[6u]);
    decoded.difficulty_flags      = read_be32(&p[8u]);
    decoded.v_points              = read_be32(&p[12u]);
    decoded.playtime_seconds      = read_be32(&p[16u]);
    decoded.save_timestamp_sec    = read_be32(&p[20u]);
    for (size_t i = 0u; i < kCkptSaveEpisodeCount; ++i) {
        const uint8_t r = p[24u + i];
        if (r > static_cast<uint8_t>(CkptSaveRank::RainbowV)) {
            return CkptSaveDecodeStatus::InvalidFieldRange;
        }
        decoded.best_ranks[i] = static_cast<CkptSaveRank>(r);
    }

    out_slot = decoded;
    return CkptSaveDecodeStatus::Ok;
}

bool VjDecompCheckpointSaveCodec::encode_bank(
    const std::array<CkptSaveSlotData, kCkptSaveSlotCount>& slots,
    std::vector<uint8_t>& out_bytes
) {
    out_bytes.clear();
    out_bytes.reserve(kCkptSaveSlotCount * kCkptSaveRecordBytes);
    std::vector<uint8_t> chunk;
    for (size_t i = 0u; i < kCkptSaveSlotCount; ++i) {
        if (!encode_slot(slots[i], chunk)) {
            out_bytes.clear();
            return false;
        }
        out_bytes.insert(out_bytes.end(), chunk.begin(), chunk.end());
    }
    return true;
}

CkptSaveDecodeStatus VjDecompCheckpointSaveCodec::decode_bank(
    std::span<const uint8_t> bytes,
    std::array<CkptSaveSlotData, kCkptSaveSlotCount>& out_slots
) noexcept {
    if (bytes.size() < kCkptSaveSlotCount * kCkptSaveRecordBytes) {
        return CkptSaveDecodeStatus::TruncatedBuffer;
    }
    for (size_t i = 0u; i < kCkptSaveSlotCount; ++i) {
        const auto slice = bytes.subspan(i * kCkptSaveRecordBytes, kCkptSaveRecordBytes);
        const auto st = decode_slot(slice, out_slots[i]);
        if (st != CkptSaveDecodeStatus::Ok) {
            return st;
        }
    }
    return CkptSaveDecodeStatus::Ok;
}

CkptSaveSlotData VjDecompCheckpointSaveCodec::merge_slots(
    const CkptSaveSlotData& primary,
    const CkptSaveSlotData& secondary
) noexcept {
    CkptSaveSlotData merged = primary;
    merged.cleared_episodes_mask = static_cast<uint8_t>(
        (primary.cleared_episodes_mask | secondary.cleared_episodes_mask) & 0x7Fu
    );
    merged.difficulty_flags   = primary.difficulty_flags | secondary.difficulty_flags;
    merged.v_watch_moves_mask = static_cast<uint16_t>(
        primary.v_watch_moves_mask | secondary.v_watch_moves_mask
    );
    merged.v_watch_heart_level = std::max<uint8_t>(primary.v_watch_heart_level, secondary.v_watch_heart_level);
    merged.v_watch_vfx_level   = std::max<uint8_t>(primary.v_watch_vfx_level, secondary.v_watch_vfx_level);
    merged.current_episode     = std::max<uint8_t>(primary.current_episode, secondary.current_episode);
    merged.v_points            = std::max<uint32_t>(primary.v_points, secondary.v_points);
    merged.playtime_seconds    = std::max<uint32_t>(primary.playtime_seconds, secondary.playtime_seconds);
    merged.save_timestamp_sec  = std::max<uint32_t>(primary.save_timestamp_sec, secondary.save_timestamp_sec);

    for (size_t i = 0u; i < kCkptSaveEpisodeCount; ++i) {
        const uint8_t ra = static_cast<uint8_t>(primary.best_ranks[i]);
        const uint8_t rb = static_cast<uint8_t>(secondary.best_ranks[i]);
        merged.best_ranks[i] = static_cast<CkptSaveRank>(std::max<uint8_t>(ra, rb));
    }
    return merged;
}

std::string_view VjDecompCheckpointSaveCodec::status_to_string(CkptSaveDecodeStatus status) noexcept {
    switch (status) {
        case CkptSaveDecodeStatus::Ok:                 return "Ok";
        case CkptSaveDecodeStatus::TruncatedBuffer:    return "TruncatedBuffer";
        case CkptSaveDecodeStatus::BadMagic:           return "BadMagic";
        case CkptSaveDecodeStatus::UnsupportedVersion: return "UnsupportedVersion";
        case CkptSaveDecodeStatus::CrcMismatch:        return "CrcMismatch";
        case CkptSaveDecodeStatus::InvalidFieldRange:  return "InvalidFieldRange";
        default:                                       return "Unknown";
    }
}

void VjDecompCheckpointSaveCodec::write_be16(uint8_t* dst, uint16_t v) noexcept {
    dst[0u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    dst[1u] = static_cast<uint8_t>(v & 0xFFu);
}

void VjDecompCheckpointSaveCodec::write_be32(uint8_t* dst, uint32_t v) noexcept {
    dst[0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    dst[1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    dst[2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    dst[3u] = static_cast<uint8_t>(v & 0xFFu);
}

uint16_t VjDecompCheckpointSaveCodec::read_be16(const uint8_t* src) noexcept {
    return static_cast<uint16_t>(
        (static_cast<uint16_t>(src[0u]) << 8u) | static_cast<uint16_t>(src[1u])
    );
}

uint32_t VjDecompCheckpointSaveCodec::read_be32(const uint8_t* src) noexcept {
    return (static_cast<uint32_t>(src[0u]) << 24u) |
           (static_cast<uint32_t>(src[1u]) << 16u) |
           (static_cast<uint32_t>(src[2u]) << 8u) |
           static_cast<uint32_t>(src[3u]);
}

} // namespace vj::decompiled
