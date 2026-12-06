#include "vj_exi_rtc_sram_bus.hpp"

#include <algorithm>
#include <utility>

namespace vj::runtime {

namespace {

constexpr size_t  kSramOffsetChecksum      = 0x00u;
constexpr size_t  kSramOffsetChecksumInv   = 0x02u;
constexpr size_t  kSramOffsetCounterBias   = 0x0Cu;
constexpr size_t  kSramOffsetDispOffsetH   = 0x10u;
constexpr size_t  kSramOffsetNtd           = 0x11u;
constexpr size_t  kSramOffsetLanguage      = 0x12u;
constexpr size_t  kSramOffsetFlags         = 0x13u;

constexpr uint8_t kSramNtdProgressiveBit   = 0x80u;
constexpr uint8_t kSramNtdEurgb60Bit       = 0x40u;
constexpr uint8_t kSramFlagsStereoBit      = 0x04u;
constexpr uint8_t kSramFlagsDpl2Bit        = 0x08u;

} // namespace

VjExiRtcSramBus::VjExiRtcSramBus() {
    reset();
}

void VjExiRtcSramBus::reset() {
    for (auto& ch : channels_) {
        ch = VjExiChannelSnapshot{};
    }
    std::fill(sram_.begin(), sram_.end(), uint8_t{0u});
    // Default clean-room boot state: Stereo audio, English, 0 display offset, valid checksums
    sram_[kSramOffsetFlags] = kSramFlagsStereoBit;
    update_sram_checksum(sram_);

    ipl_font_rom_.clear();
    memcard_attached_ = {true, false};
    memcard_ids_      = {0x00000004u, 0x00000004u};

    rtc_seconds_         = 0u;
    rtc_tick_remainder_  = 0ull;
    total_locks_         = 0ull;
    lock_contentions_    = 0ull;
    total_imm_transfers_ = 0ull;
    total_dma_transfers_ = 0ull;
    total_dma_bytes_     = 0ull;
    dma_log_.clear();
}

uint16_t VjExiRtcSramBus::read_be16(const uint8_t* ptr) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(ptr[0]) << 8u) | static_cast<uint16_t>(ptr[1]));
}

void VjExiRtcSramBus::write_be16(uint8_t* ptr, uint16_t val) noexcept {
    ptr[0] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    ptr[1] = static_cast<uint8_t>(val & 0xFFu);
}

uint32_t VjExiRtcSramBus::read_be32(const uint8_t* ptr) noexcept {
    return (static_cast<uint32_t>(ptr[0]) << 24u) |
           (static_cast<uint32_t>(ptr[1]) << 16u) |
           (static_cast<uint32_t>(ptr[2]) << 8u)  |
           static_cast<uint32_t>(ptr[3]);
}

void VjExiRtcSramBus::write_be32(uint8_t* ptr, uint32_t val) noexcept {
    ptr[0] = static_cast<uint8_t>((val >> 24u) & 0xFFu);
    ptr[1] = static_cast<uint8_t>((val >> 16u) & 0xFFu);
    ptr[2] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    ptr[3] = static_cast<uint8_t>(val & 0xFFu);
}

VjExiSramChecksums VjExiRtcSramBus::compute_sram_checksums(
    const std::array<uint8_t, kVjExiSramSizeBytes>& sram
) noexcept {
    uint16_t sum     = 0u;
    uint16_t sum_inv = 0u;
    // Standard Nintendo GameCube SRAM checksum covers bytes 0x04..0x13 (8 big-endian u16 words).
    for (size_t off = 0x04u; off < 0x14u; off += 2u) {
        const uint16_t word = read_be16(&sram[off]);
        sum     = static_cast<uint16_t>(sum + word);
        sum_inv = static_cast<uint16_t>(sum_inv + static_cast<uint16_t>(~word));
    }
    return VjExiSramChecksums{sum, sum_inv};
}

bool VjExiRtcSramBus::verify_sram_checksum(const std::array<uint8_t, kVjExiSramSizeBytes>& sram) noexcept {
    const VjExiSramChecksums expected = compute_sram_checksums(sram);
    const uint16_t stored_sum     = read_be16(&sram[kSramOffsetChecksum]);
    const uint16_t stored_sum_inv = read_be16(&sram[kSramOffsetChecksumInv]);
    return (stored_sum == expected.sum) && (stored_sum_inv == expected.sum_inv);
}

void VjExiRtcSramBus::update_sram_checksum(std::array<uint8_t, kVjExiSramSizeBytes>& sram) noexcept {
    const VjExiSramChecksums cs = compute_sram_checksums(sram);
    write_be16(&sram[kSramOffsetChecksum], cs.sum);
    write_be16(&sram[kSramOffsetChecksumInv], cs.sum_inv);
}

bool VjExiRtcSramBus::exi_lock(uint8_t channel, uint32_t owner_token) noexcept {
    if (channel >= kVjExiChannelCount || owner_token == 0u) {
        return false;
    }
    auto& ch = channels_[channel];
    if (ch.locked) {
        ++lock_contentions_;
        return false;
    }
    ch.locked      = true;
    ch.owner_token = owner_token;
    ++total_locks_;
    return true;
}

bool VjExiRtcSramBus::exi_unlock(uint8_t channel, uint32_t owner_token) noexcept {
    if (channel >= kVjExiChannelCount) {
        return false;
    }
    auto& ch = channels_[channel];
    if (!ch.locked || ch.owner_token != owner_token) {
        return false;
    }
    if (ch.device_selected) {
        return false; // Must deselect device before unlocking channel
    }
    ch.locked      = false;
    ch.owner_token = 0u;
    return true;
}

bool VjExiRtcSramBus::exi_select(uint8_t channel, uint8_t device, VjExiClockFreq freq) noexcept {
    if (channel >= kVjExiChannelCount || device >= kVjExiDevicesPerChannel) {
        return false;
    }
    auto& ch = channels_[channel];
    if (!ch.locked || ch.device_selected) {
        return false;
    }
    ch.device_selected = true;
    ch.selected_device = device;
    ch.clock_freq      = freq;
    ch.active_command  = 0u;
    ch.has_command     = false;
    ch.byte_cursor     = 0u;
    return true;
}

bool VjExiRtcSramBus::exi_deselect(uint8_t channel) noexcept {
    if (channel >= kVjExiChannelCount) {
        return false;
    }
    auto& ch = channels_[channel];
    if (!ch.device_selected) {
        return false;
    }
    ch.device_selected = false;
    ch.active_command  = 0u;
    ch.has_command     = false;
    ch.byte_cursor     = 0u;
    return true;
}

bool VjExiRtcSramBus::exi_imm_write(uint8_t channel, uint32_t value, uint8_t byte_len) noexcept {
    if (channel >= kVjExiChannelCount || byte_len == 0u || byte_len > 4u) {
        return false;
    }
    auto& ch = channels_[channel];
    if (!ch.locked || !ch.device_selected) {
        return false;
    }

    if (!ch.has_command) {
        // First immediate write after EXISelect latches the EXI command word (MSB-aligned).
        ch.active_command = value;
        ch.has_command    = true;
        ch.byte_cursor    = 0u;
    } else {
        for (uint8_t i = 0u; i < byte_len; ++i) {
            const uint8_t shift = static_cast<uint8_t>((3u - i) * 8u);
            const uint8_t b     = static_cast<uint8_t>((value >> shift) & 0xFFu);
            write_device_byte(channel, ch.selected_device, ch.active_command, ch.byte_cursor, b);
            ++ch.byte_cursor;
        }
    }

    ++ch.imm_transfers;
    ++total_imm_transfers_;
    return true;
}

bool VjExiRtcSramBus::exi_imm_read(uint8_t channel, uint8_t byte_len, uint32_t& out_value) noexcept {
    out_value = 0u;
    if (channel >= kVjExiChannelCount || byte_len == 0u || byte_len > 4u) {
        return false;
    }
    auto& ch = channels_[channel];
    if (!ch.locked || !ch.device_selected) {
        return false;
    }

    uint32_t accum = 0u;
    for (uint8_t i = 0u; i < byte_len; ++i) {
        const uint8_t b     = read_device_byte(channel, ch.selected_device, ch.active_command, ch.byte_cursor);
        const uint8_t shift = static_cast<uint8_t>((3u - i) * 8u);
        accum |= (static_cast<uint32_t>(b) << shift);
        ++ch.byte_cursor;
    }

    out_value = accum;
    ++ch.imm_transfers;
    ++total_imm_transfers_;
    return true;
}

bool VjExiRtcSramBus::exi_dma_transfer(
    uint8_t channel,
    VjExiTransferDir direction,
    std::span<uint8_t> buffer,
    uint32_t guest_token
) {
    VjExiDmaTransferLog entry{};
    entry.channel      = channel;
    entry.direction    = direction;
    entry.length_bytes = static_cast<uint32_t>(buffer.size());
    entry.guest_token  = guest_token;

    if (channel >= kVjExiChannelCount || buffer.empty()) {
        dma_log_.push_back(entry);
        return false;
    }
    auto& ch = channels_[channel];
    entry.device       = ch.selected_device;
    entry.command_word = ch.active_command;

    if (!ch.locked || !ch.device_selected || !ch.has_command) {
        dma_log_.push_back(entry);
        return false;
    }

    if (direction == VjExiTransferDir::Read) {
        for (size_t i = 0u; i < buffer.size(); ++i) {
            buffer[i] = read_device_byte(channel, ch.selected_device, ch.active_command, ch.byte_cursor);
            ++ch.byte_cursor;
        }
    } else {
        for (size_t i = 0u; i < buffer.size(); ++i) {
            write_device_byte(channel, ch.selected_device, ch.active_command, ch.byte_cursor, buffer[i]);
            ++ch.byte_cursor;
        }
    }

    entry.succeeded = true;
    ++ch.dma_transfers;
    ch.dma_bytes_total += static_cast<uint64_t>(buffer.size());
    ++total_dma_transfers_;
    total_dma_bytes_ += static_cast<uint64_t>(buffer.size());

    dma_log_.push_back(entry);
    if (dma_cb_) {
        dma_cb_(entry);
    }
    return true;
}

bool VjExiRtcSramBus::exi_sync(uint8_t channel) const noexcept {
    if (channel >= kVjExiChannelCount) {
        return false;
    }
    return channels_[channel].locked;
}

void VjExiRtcSramBus::set_dma_callback(VjExiDmaDoneCallback cb) {
    dma_cb_ = std::move(cb);
}

void VjExiRtcSramBus::set_rtc_seconds(uint32_t seconds_since_2000) noexcept {
    rtc_seconds_        = seconds_since_2000;
    rtc_tick_remainder_ = 0ull;
}

void VjExiRtcSramBus::advance_rtc_seconds(uint32_t delta_seconds) noexcept {
    rtc_seconds_ += delta_seconds;
}

void VjExiRtcSramBus::advance_timebase_ticks(uint64_t delta_ticks) noexcept {
    const uint64_t total_ticks = rtc_tick_remainder_ + delta_ticks;
    const uint64_t whole_secs  = total_ticks / kVjExiTimebaseHz;
    rtc_tick_remainder_        = total_ticks % kVjExiTimebaseHz;
    rtc_seconds_ += static_cast<uint32_t>(whole_secs);
}

void VjExiRtcSramBus::set_sram_counter_bias(int32_t bias_seconds) noexcept {
    write_be32(&sram_[kSramOffsetCounterBias], static_cast<uint32_t>(bias_seconds));
    update_sram_checksum(sram_);
}

int32_t VjExiRtcSramBus::sram_counter_bias() const noexcept {
    return static_cast<int32_t>(read_be32(&sram_[kSramOffsetCounterBias]));
}

int64_t VjExiRtcSramBus::effective_rtc_seconds() const noexcept {
    return static_cast<int64_t>(rtc_seconds_) + static_cast<int64_t>(sram_counter_bias());
}

void VjExiRtcSramBus::set_sram_progressive_scan(bool enabled) noexcept {
    if (enabled) {
        sram_[kSramOffsetNtd] = static_cast<uint8_t>(sram_[kSramOffsetNtd] | kSramNtdProgressiveBit);
    } else {
        sram_[kSramOffsetNtd] = static_cast<uint8_t>(sram_[kSramOffsetNtd] & ~kSramNtdProgressiveBit);
    }
    update_sram_checksum(sram_);
}

void VjExiRtcSramBus::set_sram_eurgb60(bool enabled) noexcept {
    if (enabled) {
        sram_[kSramOffsetNtd] = static_cast<uint8_t>(sram_[kSramOffsetNtd] | kSramNtdEurgb60Bit);
    } else {
        sram_[kSramOffsetNtd] = static_cast<uint8_t>(sram_[kSramOffsetNtd] & ~kSramNtdEurgb60Bit);
    }
    update_sram_checksum(sram_);
}

void VjExiRtcSramBus::set_sram_sound_mode(VjExiSoundMode mode) noexcept {
    uint8_t flags = static_cast<uint8_t>(sram_[kSramOffsetFlags] & ~(kSramFlagsStereoBit | kSramFlagsDpl2Bit));
    if (mode == VjExiSoundMode::Stereo) {
        flags = static_cast<uint8_t>(flags | kSramFlagsStereoBit);
    } else if (mode == VjExiSoundMode::DolbyProLogicII) {
        flags = static_cast<uint8_t>(flags | kSramFlagsStereoBit | kSramFlagsDpl2Bit);
    }
    sram_[kSramOffsetFlags] = flags;
    update_sram_checksum(sram_);
}

void VjExiRtcSramBus::set_sram_display_offset_h(int8_t offset) noexcept {
    sram_[kSramOffsetDispOffsetH] = static_cast<uint8_t>(offset);
    update_sram_checksum(sram_);
}

void VjExiRtcSramBus::set_sram_language(VjExiSramLanguage lang) noexcept {
    sram_[kSramOffsetLanguage] = static_cast<uint8_t>(lang);
    update_sram_checksum(sram_);
}

VjExiSramBootFlags VjExiRtcSramBus::read_sram_boot_flags() const noexcept {
    VjExiSramBootFlags out{};
    out.progressive_scan = (sram_[kSramOffsetNtd] & kSramNtdProgressiveBit) != 0u;
    out.eurgb60          = (sram_[kSramOffsetNtd] & kSramNtdEurgb60Bit) != 0u;

    const uint8_t f = sram_[kSramOffsetFlags];
    if ((f & kSramFlagsDpl2Bit) != 0u && (f & kSramFlagsStereoBit) != 0u) {
        out.sound_mode = VjExiSoundMode::DolbyProLogicII;
    } else if ((f & kSramFlagsStereoBit) != 0u) {
        out.sound_mode = VjExiSoundMode::Stereo;
    } else {
        out.sound_mode = VjExiSoundMode::Mono;
    }

    out.display_offset_h = static_cast<int8_t>(sram_[kSramOffsetDispOffsetH]);
    const uint8_t raw_lang = sram_[kSramOffsetLanguage];
    out.language = (raw_lang <= static_cast<uint8_t>(VjExiSramLanguage::Dutch))
                       ? static_cast<VjExiSramLanguage>(raw_lang)
                       : VjExiSramLanguage::English;
    out.counter_bias   = sram_counter_bias();
    out.checksum_valid = verify_sram_checksum(sram_);
    return out;
}

bool VjExiRtcSramBus::validate_and_repair_sram_checksum() noexcept {
    if (verify_sram_checksum(sram_)) {
        return false;
    }
    update_sram_checksum(sram_);
    return true;
}

void VjExiRtcSramBus::load_ipl_font_rom(std::span<const uint8_t> font_data) {
    ipl_font_rom_.assign(font_data.begin(), font_data.end());
}

void VjExiRtcSramBus::set_memcard_attached(uint8_t slot_index, bool attached, uint32_t device_id) noexcept {
    if (slot_index >= 2u) {
        return;
    }
    memcard_attached_[slot_index] = attached;
    memcard_ids_[slot_index]      = device_id;
}

VjExiDeviceKind VjExiRtcSramBus::device_kind(uint8_t channel, uint8_t device) noexcept {
    if (channel == 0u) {
        if (device == 0u) return VjExiDeviceKind::MemoryCardA;
        if (device == 1u) return VjExiDeviceKind::MaskRomRtcSram;
        if (device == 2u) return VjExiDeviceKind::SerialPort1;
    } else if (channel == 1u) {
        if (device == 0u) return VjExiDeviceKind::MemoryCardB;
    } else if (channel == 2u) {
        if (device == 0u) return VjExiDeviceKind::Ad16Debug;
    }
    return VjExiDeviceKind::None;
}

VjExiChannelSnapshot VjExiRtcSramBus::channel_snapshot(uint8_t channel) const noexcept {
    if (channel >= kVjExiChannelCount) {
        return VjExiChannelSnapshot{};
    }
    return channels_[channel];
}

VjExiBusStats VjExiRtcSramBus::stats() const noexcept {
    VjExiBusStats st{};
    st.total_locks         = total_locks_;
    st.lock_contentions    = lock_contentions_;
    st.total_imm_transfers = total_imm_transfers_;
    st.total_dma_transfers = total_dma_transfers_;
    st.total_dma_bytes     = total_dma_bytes_;
    st.rtc_base_seconds    = rtc_seconds_;
    st.rtc_bias_seconds    = sram_counter_bias();
    st.effective_rtc_sec   = effective_rtc_seconds();
    st.sram_checksum_ok    = verify_sram_checksum(sram_);
    return st;
}

VjExiRtcSramBus::DecodedMaskRomCmd VjExiRtcSramBus::decode_mask_rom_cmd(uint32_t cmd) noexcept {
    DecodedMaskRomCmd d{};
    d.is_write = (cmd & kVjExiCmdWriteBit) != 0u;
    const uint32_t addr_cmd = cmd & ~kVjExiCmdWriteBit;

    if (addr_cmd == kVjExiCmdReadDeviceId) {
        d.region = MaskRomRegion::DeviceId;
        return d;
    }
    if (addr_cmd == kVjExiCmdReadRtc) {
        d.region      = MaskRomRegion::Rtc;
        d.base_offset = 0u;
        return d;
    }
    if (addr_cmd >= kVjExiCmdReadSramBase && addr_cmd < (kVjExiCmdReadSramBase + (kVjExiSramSizeBytes << 6u))) {
        d.region      = MaskRomRegion::Sram;
        d.base_offset = (addr_cmd - kVjExiCmdReadSramBase) >> 6u;
        return d;
    }
    // IPL Mask ROM region (bits 6..25 hold byte offset)
    if (addr_cmd < 0x20000000u) {
        d.region      = MaskRomRegion::IplFontRom;
        d.base_offset = (addr_cmd >> 6u);
        return d;
    }
    return d;
}

uint8_t VjExiRtcSramBus::read_device_byte(
    uint8_t channel,
    uint8_t device,
    uint32_t cmd,
    uint32_t cursor
) const noexcept {
    const VjExiDeviceKind kind = device_kind(channel, device);

    if (kind == VjExiDeviceKind::MemoryCardA || kind == VjExiDeviceKind::MemoryCardB) {
        const size_t slot = (kind == VjExiDeviceKind::MemoryCardA) ? 0u : 1u;
        if (!memcard_attached_[slot]) {
            return 0xFFu;
        }
        if ((cmd & 0xFFFF0000u) == 0x00000000u && cursor < 4u) {
            const uint8_t shift = static_cast<uint8_t>((3u - cursor) * 8u);
            return static_cast<uint8_t>((memcard_ids_[slot] >> shift) & 0xFFu);
        }
        return 0x00u;
    }

    if (kind == VjExiDeviceKind::Ad16Debug) {
        constexpr uint32_t kAd16Id = 0x04120000u;
        if (cmd == kVjExiCmdReadDeviceId && cursor < 4u) {
            const uint8_t shift = static_cast<uint8_t>((3u - cursor) * 8u);
            return static_cast<uint8_t>((kAd16Id >> shift) & 0xFFu);
        }
        return 0x00u;
    }

    if (kind != VjExiDeviceKind::MaskRomRtcSram) {
        return 0xFFu;
    }

    const DecodedMaskRomCmd d = decode_mask_rom_cmd(cmd);
    if (d.region == MaskRomRegion::DeviceId) {
        constexpr uint32_t kMaskRomId = 0xFFFF1698u;
        if (cursor < 4u) {
            const uint8_t shift = static_cast<uint8_t>((3u - cursor) * 8u);
            return static_cast<uint8_t>((kMaskRomId >> shift) & 0xFFu);
        }
        return 0x00u;
    }
    if (d.region == MaskRomRegion::Rtc) {
        const uint32_t idx = cursor & 3u;
        const uint8_t shift = static_cast<uint8_t>((3u - idx) * 8u);
        return static_cast<uint8_t>((rtc_seconds_ >> shift) & 0xFFu);
    }
    if (d.region == MaskRomRegion::Sram) {
        const size_t pos = static_cast<size_t>((d.base_offset + cursor) % kVjExiSramSizeBytes);
        return sram_[pos];
    }
    if (d.region == MaskRomRegion::IplFontRom) {
        const size_t pos = static_cast<size_t>(d.base_offset + cursor);
        if (pos < ipl_font_rom_.size()) {
            return ipl_font_rom_[pos];
        }
        return 0x00u;
    }
    return 0xFFu;
}

void VjExiRtcSramBus::write_device_byte(
    uint8_t channel,
    uint8_t device,
    uint32_t cmd,
    uint32_t cursor,
    uint8_t val
) noexcept {
    if (device_kind(channel, device) != VjExiDeviceKind::MaskRomRtcSram) {
        return;
    }
    const DecodedMaskRomCmd d = decode_mask_rom_cmd(cmd);
    if (!d.is_write) {
        return;
    }

    if (d.region == MaskRomRegion::Rtc && cursor < 4u) {
        const uint8_t shift = static_cast<uint8_t>((3u - cursor) * 8u);
        const uint32_t mask = ~(uint32_t{0xFFu} << shift);
        rtc_seconds_ = (rtc_seconds_ & mask) | (static_cast<uint32_t>(val) << shift);
        rtc_tick_remainder_ = 0ull;
    } else if (d.region == MaskRomRegion::Sram) {
        const size_t pos = static_cast<size_t>((d.base_offset + cursor) % kVjExiSramSizeBytes);
        sram_[pos] = val;
    }
}

} // namespace vj::runtime
