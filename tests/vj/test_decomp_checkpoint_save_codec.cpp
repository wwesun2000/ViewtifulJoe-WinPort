#include "../../src/decompiled/vj_decomp_checkpoint_save_codec.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr)

} // namespace

int main() {
    using namespace vj::decompiled;

    // 1. Full single-slot roundtrip serialization
    CkptSaveSlotData slot0{};
    slot0.slot_index            = 0u;
    slot0.hero                  = CkptSaveHero::Silvia;
    slot0.cleared_episodes_mask = 0x1Fu; // Episodes 1..5
    slot0.v_watch_heart_level   = 6u;
    slot0.v_watch_vfx_level     = 5u;
    slot0.current_episode       = 6u;
    slot0.v_watch_moves_mask    = 0x00F3u;
    slot0.difficulty_flags      = kCkptFlagSweetCleared | kCkptFlagVRatedUnlocked;
    slot0.v_points              = 42500u;
    slot0.playtime_seconds      = 7200u;
    slot0.save_timestamp_sec    = 1700000100u;
    slot0.best_ranks            = {
        CkptSaveRank::RainbowV, CkptSaveRank::V, CkptSaveRank::A,
        CkptSaveRank::V, CkptSaveRank::B, CkptSaveRank::None, CkptSaveRank::None
    };

    std::vector<uint8_t> raw;
    VJ_CHECK(VjDecompCheckpointSaveCodec::encode_slot(slot0, raw));
    VJ_CHECK(raw.size() == kCkptSaveRecordBytes);

    CkptSaveSlotData dec{};
    VJ_CHECK(VjDecompCheckpointSaveCodec::decode_slot(raw, dec) == CkptSaveDecodeStatus::Ok);
    VJ_CHECK(dec.slot_index == 0u);
    VJ_CHECK(dec.hero == CkptSaveHero::Silvia);
    VJ_CHECK(dec.cleared_episodes_mask == 0x1Fu);
    VJ_CHECK(dec.v_watch_heart_level == 6u);
    VJ_CHECK(dec.v_watch_vfx_level == 5u);
    VJ_CHECK(dec.current_episode == 6u);
    VJ_CHECK(dec.v_watch_moves_mask == 0x00F3u);
    VJ_CHECK(dec.difficulty_flags == (kCkptFlagSweetCleared | kCkptFlagVRatedUnlocked));
    VJ_CHECK(dec.v_points == 42500u);
    VJ_CHECK(dec.playtime_seconds == 7200u);
    VJ_CHECK(dec.best_ranks[0] == CkptSaveRank::RainbowV);
    VJ_CHECK(dec.best_ranks[4] == CkptSaveRank::B);
    VJ_CHECK(dec.to_gsys_unlock_mask() == 0x01u);

    // 2. Corruption detection (CRC mismatch, bad magic, truncated buffer, bad version)
    std::vector<uint8_t> corrupt_crc = raw;
    corrupt_crc[kCkptSaveHeaderBytes + 12u] ^= 0x01u;
    VJ_CHECK(VjDecompCheckpointSaveCodec::decode_slot(corrupt_crc, dec) == CkptSaveDecodeStatus::CrcMismatch);

    std::vector<uint8_t> bad_magic = raw;
    bad_magic[0u] = 'X';
    VJ_CHECK(VjDecompCheckpointSaveCodec::decode_slot(bad_magic, dec) == CkptSaveDecodeStatus::BadMagic);

    std::vector<uint8_t> bad_ver = raw;
    bad_ver[9u] = 99u;
    VJ_CHECK(VjDecompCheckpointSaveCodec::decode_slot(bad_ver, dec) == CkptSaveDecodeStatus::UnsupportedVersion);

    VJ_CHECK(VjDecompCheckpointSaveCodec::decode_slot(
        std::span<const uint8_t>(raw.data(), 10u), dec
    ) == CkptSaveDecodeStatus::TruncatedBuffer);

    // 3. Multi-slot high-watermark merge
    CkptSaveSlotData slot1 = slot0;
    slot1.slot_index            = 1u;
    slot1.cleared_episodes_mask = 0x7Fu; // All 7 episodes
    slot1.difficulty_flags      = kCkptFlagVRatedUnlocked | kCkptFlagUltraVRated;
    slot1.v_points              = 88000u;
    slot1.v_watch_heart_level   = 8u;
    slot1.best_ranks[2]         = CkptSaveRank::RainbowV;
    slot1.best_ranks[6]         = CkptSaveRank::V;

    const auto merged = VjDecompCheckpointSaveCodec::merge_slots(slot0, slot1);
    VJ_CHECK(merged.cleared_episodes_mask == 0x7Fu);
    VJ_CHECK(merged.to_gsys_unlock_mask() == 0x03u);
    VJ_CHECK(merged.v_points == 88000u);
    VJ_CHECK(merged.v_watch_heart_level == 8u);
    VJ_CHECK(merged.best_ranks[0] == CkptSaveRank::RainbowV);
    VJ_CHECK(merged.best_ranks[2] == CkptSaveRank::RainbowV);
    VJ_CHECK(merged.best_ranks[6] == CkptSaveRank::V);

    // 4. 3-slot bank encode/decode roundtrip
    CkptSaveSlotData slot2 = merged;
    slot2.slot_index = 2u;
    slot2.hero       = CkptSaveHero::Alastor;
    const std::array<CkptSaveSlotData, kCkptSaveSlotCount> bank_in{slot0, slot1, slot2};
    std::vector<uint8_t> bank_bytes;
    VJ_CHECK(VjDecompCheckpointSaveCodec::encode_bank(bank_in, bank_bytes));
    VJ_CHECK(bank_bytes.size() == kCkptSaveSlotCount * kCkptSaveRecordBytes);

    std::array<CkptSaveSlotData, kCkptSaveSlotCount> bank_out{};
    VJ_CHECK(VjDecompCheckpointSaveCodec::decode_bank(bank_bytes, bank_out) == CkptSaveDecodeStatus::Ok);
    VJ_CHECK(bank_out[2].hero == CkptSaveHero::Alastor);
    VJ_CHECK(VjDecompCheckpointSaveCodec::status_to_string(CkptSaveDecodeStatus::CrcMismatch) == "CrcMismatch");

    std::cout << "VjDecompCheckpointSaveCodec tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
