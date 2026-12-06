#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Campaign Checkpoint Save Codec
// 8-byte magic ("VJSAVE04") + IEEE 802.3 CRC32 big-endian binary serializer
// for CARD / g_sys sync (episode clears, Best Ranks, V-Points, V-Watch, Hero).
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct CkptSave* identifiers to coexist cleanly with
// vj_decomp_stage_fsm.hpp, vj_decomp_shop_progression.hpp, and vj_decomp_unlocks_and_extras.hpp.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace vj::decompiled {

inline constexpr size_t   kCkptSaveSlotCount      = 3u;
inline constexpr size_t   kCkptSaveEpisodeCount   = 7u;
inline constexpr size_t   kCkptSaveMagicBytes     = 8u;
inline constexpr size_t   kCkptSaveHeaderBytes    = 16u; // 8 magic + 2 ver + 2 reserved + 4 crc32
inline constexpr size_t   kCkptSavePayloadBytes   = 36u;
inline constexpr size_t   kCkptSaveRecordBytes    = kCkptSaveHeaderBytes + kCkptSavePayloadBytes;
inline constexpr uint16_t kCkptSaveFormatVersion  = 1u;

inline constexpr uint32_t kCkptFlagSweetCleared     = 0x01u;
inline constexpr uint32_t kCkptFlagVRatedUnlocked   = 0x02u;
inline constexpr uint32_t kCkptFlagUltraVRated      = 0x04u;

enum class CkptSaveHero : uint8_t {
    Joe         = 0u,
    Silvia      = 1u,
    Alastor     = 2u,
    CaptainBlue = 3u
};

enum class CkptSaveRank : uint8_t {
    None     = 0u,
    D        = 1u,
    C        = 2u,
    B        = 3u,
    A        = 4u,
    V        = 5u,
    RainbowV = 6u
};

enum class CkptSaveDecodeStatus : uint8_t {
    Ok                  = 0u,
    TruncatedBuffer     = 1u,
    BadMagic            = 2u,
    UnsupportedVersion  = 3u,
    CrcMismatch         = 4u,
    InvalidFieldRange   = 5u
};

struct CkptSaveSlotData {
    uint8_t                                  slot_index            = 0u; // 0..2
    CkptSaveHero                             hero                  = CkptSaveHero::Joe;
    uint8_t                                  cleared_episodes_mask = 0u; // bits 0..6
    uint8_t                                  v_watch_heart_level   = 1u; // 1..10
    uint8_t                                  v_watch_vfx_level     = 1u; // 1..10
    uint8_t                                  current_episode       = 1u; // 1..7
    uint16_t                                 v_watch_moves_mask    = 0u;
    uint32_t                                 difficulty_flags      = 0u;
    uint32_t                                 v_points              = 0u;
    uint32_t                                 playtime_seconds      = 0u;
    uint32_t                                 save_timestamp_sec    = 0u;
    std::array<CkptSaveRank, kCkptSaveEpisodeCount> best_ranks{};

    // Projects difficulty flags to g_sys+0xD4 layout (bit0=V-Rated, bit1=Ultra V-Rated).
    [[nodiscard]] uint32_t to_gsys_unlock_mask() const noexcept;
};

class VjDecompCheckpointSaveCodec {
public:
    [[nodiscard]] static uint32_t compute_crc32(std::span<const uint8_t> data) noexcept;

    static bool encode_slot(
        const CkptSaveSlotData& slot,
        std::vector<uint8_t>& out_bytes
    );

    [[nodiscard]] static CkptSaveDecodeStatus decode_slot(
        std::span<const uint8_t> bytes,
        CkptSaveSlotData& out_slot
    ) noexcept;

    static bool encode_bank(
        const std::array<CkptSaveSlotData, kCkptSaveSlotCount>& slots,
        std::vector<uint8_t>& out_bytes
    );

    [[nodiscard]] static CkptSaveDecodeStatus decode_bank(
        std::span<const uint8_t> bytes,
        std::array<CkptSaveSlotData, kCkptSaveSlotCount>& out_slots
    ) noexcept;

    // Deterministic high-watermark merge of two save slots (keeps highest ranks, union of unlocks).
    [[nodiscard]] static CkptSaveSlotData merge_slots(
        const CkptSaveSlotData& primary,
        const CkptSaveSlotData& secondary
    ) noexcept;

    [[nodiscard]] static std::string_view status_to_string(CkptSaveDecodeStatus status) noexcept;

private:
    static void write_be16(uint8_t* dst, uint16_t v) noexcept;
    static void write_be32(uint8_t* dst, uint32_t v) noexcept;
    static uint16_t read_be16(const uint8_t* src) noexcept;
    static uint32_t read_be32(const uint8_t* src) noexcept;
};

} // namespace vj::decompiled
