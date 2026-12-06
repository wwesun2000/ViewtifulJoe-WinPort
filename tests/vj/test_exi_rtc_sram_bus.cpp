#include "vj_exi_rtc_sram_bus.hpp"

#include <array>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_exi_lock_arbitration_and_selection() {
    vj::runtime::VjExiRtcSramBus bus;

    // Out-of-range channel / zero owner token rejected
    VJ_EXPECT(!bus.exi_lock(3u, 1u));
    VJ_EXPECT(!bus.exi_lock(0u, 0u));

    // Select without lock fails
    VJ_EXPECT(!bus.exi_select(0u, 1u, vj::runtime::VjExiClockFreq::Freq8MHz));

    // Lock channel 0 with owner 10; competing owner 20 experiences contention
    VJ_EXPECT(bus.exi_lock(0u, 10u));
    VJ_EXPECT(!bus.exi_lock(0u, 20u));
    VJ_EXPECT(bus.stats().lock_contentions == 1ull);

    // Wrong owner cannot unlock
    VJ_EXPECT(!bus.exi_unlock(0u, 20u));

    // Select device 1 (MaskROM/RTC/SRAM) on channel 0
    VJ_EXPECT(bus.exi_select(0u, 1u, vj::runtime::VjExiClockFreq::Freq16MHz));
    // Double-select while active fails
    VJ_EXPECT(!bus.exi_select(0u, 0u, vj::runtime::VjExiClockFreq::Freq8MHz));
    // Unlock while device still selected fails
    VJ_EXPECT(!bus.exi_unlock(0u, 10u));

    const auto snap = bus.channel_snapshot(0u);
    VJ_EXPECT(snap.locked);
    VJ_EXPECT(snap.owner_token == 10u);
    VJ_EXPECT(snap.device_selected);
    VJ_EXPECT(snap.selected_device == 1u);
    VJ_EXPECT(snap.clock_freq == vj::runtime::VjExiClockFreq::Freq16MHz);

    // Deselect then unlock succeeds
    VJ_EXPECT(bus.exi_deselect(0u));
    VJ_EXPECT(bus.exi_unlock(0u, 10u));
    VJ_EXPECT(!bus.channel_snapshot(0u).locked);

    // Channels 1 and 2 can be locked independently
    VJ_EXPECT(bus.exi_lock(1u, 30u));
    VJ_EXPECT(bus.exi_lock(2u, 40u));
    VJ_EXPECT(bus.exi_select(1u, 0u, vj::runtime::VjExiClockFreq::Freq8MHz));
    VJ_EXPECT(bus.exi_select(2u, 0u, vj::runtime::VjExiClockFreq::Freq4MHz));
    VJ_EXPECT(bus.exi_sync(1u));
    VJ_EXPECT(bus.exi_sync(2u));
    VJ_EXPECT(vj::runtime::VjExiRtcSramBus::device_kind(1u, 0u) == vj::runtime::VjExiDeviceKind::MemoryCardB);
    VJ_EXPECT(vj::runtime::VjExiRtcSramBus::device_kind(2u, 0u) == vj::runtime::VjExiDeviceKind::Ad16Debug);
    VJ_EXPECT(bus.exi_deselect(1u));
    VJ_EXPECT(bus.exi_deselect(2u));
    VJ_EXPECT(bus.exi_unlock(1u, 30u));
    VJ_EXPECT(bus.exi_unlock(2u, 40u));
}

void test_sram_boot_flags_and_checksum_repair() {
    vj::runtime::VjExiRtcSramBus bus;

    // Initial state has valid checksum and Stereo sound mode
    const auto initial = bus.read_sram_boot_flags();
    VJ_EXPECT(initial.checksum_valid);
    VJ_EXPECT(!initial.progressive_scan);
    VJ_EXPECT(!initial.eurgb60);
    VJ_EXPECT(initial.sound_mode == vj::runtime::VjExiSoundMode::Stereo);
    VJ_EXPECT(initial.display_offset_h == 0);
    VJ_EXPECT(initial.language == vj::runtime::VjExiSramLanguage::English);

    // Configure Progressive Scan, EURGB60, Dolby Pro Logic II, negative Display Offset H, French
    bus.set_sram_progressive_scan(true);
    bus.set_sram_eurgb60(true);
    bus.set_sram_sound_mode(vj::runtime::VjExiSoundMode::DolbyProLogicII);
    bus.set_sram_display_offset_h(-12);
    bus.set_sram_language(vj::runtime::VjExiSramLanguage::French);
    bus.set_sram_counter_bias(-18000); // UTC-5 bias

    const auto configured = bus.read_sram_boot_flags();
    VJ_EXPECT(configured.checksum_valid);
    VJ_EXPECT(configured.progressive_scan);
    VJ_EXPECT(configured.eurgb60);
    VJ_EXPECT(configured.sound_mode == vj::runtime::VjExiSoundMode::DolbyProLogicII);
    VJ_EXPECT(configured.display_offset_h == -12);
    VJ_EXPECT(configured.language == vj::runtime::VjExiSramLanguage::French);
    VJ_EXPECT(configured.counter_bias == -18000);

    // Switch sound mode to Mono and verify bitfield update
    bus.set_sram_sound_mode(vj::runtime::VjExiSoundMode::Mono);
    VJ_EXPECT(bus.read_sram_boot_flags().sound_mode == vj::runtime::VjExiSoundMode::Mono);
    VJ_EXPECT(bus.read_sram_boot_flags().checksum_valid);

    // Corrupt a covered SRAM byte directly -> checksum fails, repair restores validity
    bus.sram_raw_mutable()[0x10u] ^= 0x05u;
    VJ_EXPECT(!vj::runtime::VjExiRtcSramBus::verify_sram_checksum(bus.sram_raw()));
    VJ_EXPECT(!bus.read_sram_boot_flags().checksum_valid);

    VJ_EXPECT(bus.validate_and_repair_sram_checksum()); // returns true: repaired
    VJ_EXPECT(vj::runtime::VjExiRtcSramBus::verify_sram_checksum(bus.sram_raw()));
    VJ_EXPECT(!bus.validate_and_repair_sram_checksum()); // returns false: already valid
}

void test_exi_imm_and_dma_rtc_sram_determinism() {
    vj::runtime::VjExiRtcSramBus bus;

    uint32_t dma_callbacks = 0u;
    bus.set_dma_callback([&](const vj::runtime::VjExiDmaTransferLog& rec) {
        if (rec.succeeded) {
            ++dma_callbacks;
        }
    });

    // Write RTC epoch via EXIImm (Channel 0, Device 1)
    constexpr uint32_t kTestEpoch = 0x12345678u;
    VJ_EXPECT(bus.exi_lock(0u, 1u));
    VJ_EXPECT(bus.exi_select(0u, 1u, vj::runtime::VjExiClockFreq::Freq8MHz));
    VJ_EXPECT(bus.exi_imm_write(0u, vj::runtime::kVjExiCmdWriteRtc, 4u));
    VJ_EXPECT(bus.exi_imm_write(0u, kTestEpoch, 4u));
    VJ_EXPECT(bus.exi_deselect(0u));
    VJ_EXPECT(bus.exi_unlock(0u, 1u));
    VJ_EXPECT(bus.rtc_seconds() == kTestEpoch);

    // Advance TimeBase by exactly 2.5 seconds (2 * 40.5M + 20.25M ticks) -> +2s deterministic
    bus.advance_timebase_ticks(2ull * vj::runtime::kVjExiTimebaseHz + (vj::runtime::kVjExiTimebaseHz / 2ull));
    VJ_EXPECT(bus.rtc_seconds() == kTestEpoch + 2u);
    // Advance another 0.5 seconds -> +1s carry
    bus.advance_timebase_ticks(vj::runtime::kVjExiTimebaseHz / 2ull);
    VJ_EXPECT(bus.rtc_seconds() == kTestEpoch + 3u);

    // Read RTC back via EXIImm
    uint32_t rtc_readback = 0u;
    VJ_EXPECT(bus.exi_lock(0u, 2u));
    VJ_EXPECT(bus.exi_select(0u, 1u, vj::runtime::VjExiClockFreq::Freq8MHz));
    VJ_EXPECT(bus.exi_imm_write(0u, vj::runtime::kVjExiCmdReadRtc, 4u));
    VJ_EXPECT(bus.exi_imm_read(0u, 4u, rtc_readback));
    VJ_EXPECT(bus.exi_deselect(0u));
    VJ_EXPECT(bus.exi_unlock(0u, 2u));
    VJ_EXPECT(rtc_readback == kTestEpoch + 3u);

    // Verify effective RTC includes SRAM counter bias
    bus.set_sram_counter_bias(3600);
    VJ_EXPECT(bus.effective_rtc_seconds() == static_cast<int64_t>(kTestEpoch + 3u) + 3600ll);

    // DMA read full 64-byte SRAM and compare byte-for-byte with sram_raw()
    std::array<uint8_t, vj::runtime::kVjExiSramSizeBytes> dma_sram{};
    VJ_EXPECT(bus.exi_lock(0u, 3u));
    VJ_EXPECT(bus.exi_select(0u, 1u, vj::runtime::VjExiClockFreq::Freq8MHz));
    VJ_EXPECT(bus.exi_imm_write(0u, vj::runtime::kVjExiCmdReadSramBase, 4u));
    VJ_EXPECT(bus.exi_dma_transfer(0u, vj::runtime::VjExiTransferDir::Read, dma_sram, 0x01002000u));
    VJ_EXPECT(bus.exi_deselect(0u));
    VJ_EXPECT(bus.exi_unlock(0u, 3u));
    VJ_EXPECT(dma_sram == bus.sram_raw());
    VJ_EXPECT(dma_callbacks == 1u);

    // DMA write modified SRAM via EXI bus and verify readback + checksum
    dma_sram[0x10u] = static_cast<uint8_t>(int8_t{7});
    vj::runtime::VjExiRtcSramBus::update_sram_checksum(dma_sram);
    VJ_EXPECT(bus.exi_lock(0u, 4u));
    VJ_EXPECT(bus.exi_select(0u, 1u, vj::runtime::VjExiClockFreq::Freq8MHz));
    VJ_EXPECT(bus.exi_imm_write(0u, vj::runtime::kVjExiCmdWriteSramBase, 4u));
    VJ_EXPECT(bus.exi_dma_transfer(0u, vj::runtime::VjExiTransferDir::Write, dma_sram, 0x01002040u));
    VJ_EXPECT(bus.exi_deselect(0u));
    VJ_EXPECT(bus.exi_unlock(0u, 4u));
    VJ_EXPECT(bus.read_sram_boot_flags().display_offset_h == 7);
    VJ_EXPECT(bus.read_sram_boot_flags().checksum_valid);
    VJ_EXPECT(dma_callbacks == 2u);

    // Probe MemoryCard A (Ch0 Dev0) device ID via EXIImm
    uint32_t card_a_id = 0u;
    VJ_EXPECT(bus.exi_lock(0u, 5u));
    VJ_EXPECT(bus.exi_select(0u, 0u, vj::runtime::VjExiClockFreq::Freq8MHz));
    VJ_EXPECT(bus.exi_imm_write(0u, vj::runtime::kVjExiCmdReadDeviceId, 2u));
    VJ_EXPECT(bus.exi_imm_read(0u, 4u, card_a_id));
    VJ_EXPECT(bus.exi_deselect(0u));
    VJ_EXPECT(bus.exi_unlock(0u, 5u));
    VJ_EXPECT(card_a_id == 0x00000004u);

    const auto st = bus.stats();
    VJ_EXPECT(st.total_dma_transfers == 2ull);
    VJ_EXPECT(st.total_dma_bytes == 128ull);
    VJ_EXPECT(st.sram_checksum_ok);
}

} // namespace

int main() {
    test_exi_lock_arbitration_and_selection();
    test_sram_boot_flags_and_checksum_repair();
    test_exi_imm_and_dma_rtc_sram_determinism();

    std::cout << "test_exi_rtc_sram_bus: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
