#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin EXI Bus, RTC Counter & 64-Byte
// Boot SRAM Hardware Controller
// Standalone C++20, zero <windows.h> dependency.
// Uses distinct VjExi* identifiers so it can coexist alongside
// vj_dolphin_vi_exi_si.hpp in the same translation unit without collisions.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr uint8_t  kVjExiChannelCount      = 3u;
inline constexpr uint8_t  kVjExiDevicesPerChannel = 3u;
inline constexpr size_t   kVjExiSramSizeBytes     = 64u;
inline constexpr uint32_t kVjExiCmdReadDeviceId   = 0x00000000u;
inline constexpr uint32_t kVjExiCmdReadRtc        = 0x20000000u;
inline constexpr uint32_t kVjExiCmdWriteRtc       = 0xA0000000u;
inline constexpr uint32_t kVjExiCmdReadSramBase   = 0x20000100u;
inline constexpr uint32_t kVjExiCmdWriteSramBase  = 0xA0000100u;
inline constexpr uint32_t kVjExiCmdWriteBit       = (uint32_t{1u} << 31u);
inline constexpr uint64_t kVjExiTimebaseHz        = 40500000ull; // 40.5 MHz Gekko TimeBase

enum class VjExiClockFreq : uint8_t {
    Freq1MHz  = 0u,
    Freq2MHz  = 1u,
    Freq4MHz  = 2u,
    Freq8MHz  = 3u,
    Freq16MHz = 4u,
    Freq32MHz = 5u
};

enum class VjExiTransferDir : uint8_t {
    Read  = 0u,
    Write = 1u
};

enum class VjExiDeviceKind : uint8_t {
    None           = 0u,
    MemoryCardA    = 1u,
    MaskRomRtcSram = 2u, // Channel 0, Device 1: IPL Font ROM, RTC, and 64-byte Boot SRAM
    SerialPort1    = 3u,
    MemoryCardB    = 4u,
    Ad16Debug      = 5u
};

enum class VjExiSoundMode : uint8_t {
    Mono            = 0u,
    Stereo          = 1u,
    DolbyProLogicII = 2u
};

enum class VjExiSramLanguage : uint8_t {
    English = 0u,
    German  = 1u,
    French  = 2u,
    Spanish = 3u,
    Italian = 4u,
    Dutch   = 5u
};

struct VjExiSramChecksums {
    uint16_t sum     = 0u;
    uint16_t sum_inv = 0u;
};

struct VjExiSramBootFlags {
    bool              progressive_scan = false;
    bool              eurgb60          = false;
    VjExiSoundMode    sound_mode       = VjExiSoundMode::Stereo;
    int8_t            display_offset_h = 0;
    VjExiSramLanguage language         = VjExiSramLanguage::English;
    int32_t           counter_bias     = 0;
    bool              checksum_valid   = true;
};

struct VjExiChannelSnapshot {
    bool           locked          = false;
    uint32_t       owner_token     = 0u;
    bool           device_selected = false;
    uint8_t        selected_device = 0u;
    VjExiClockFreq clock_freq      = VjExiClockFreq::Freq8MHz;
    uint32_t       active_command  = 0u;
    bool           has_command     = false;
    uint32_t       byte_cursor     = 0u;
    uint64_t       imm_transfers   = 0ull;
    uint64_t       dma_transfers   = 0ull;
    uint64_t       dma_bytes_total = 0ull;
};

struct VjExiDmaTransferLog {
    uint8_t          channel       = 0u;
    uint8_t          device        = 0u;
    VjExiTransferDir direction     = VjExiTransferDir::Read;
    uint32_t         command_word  = 0u;
    uint32_t         length_bytes  = 0u;
    uint32_t         guest_token   = 0u;
    bool             succeeded     = false;
};

struct VjExiBusStats {
    uint64_t total_locks         = 0ull;
    uint64_t lock_contentions    = 0ull;
    uint64_t total_imm_transfers = 0ull;
    uint64_t total_dma_transfers = 0ull;
    uint64_t total_dma_bytes     = 0ull;
    uint32_t rtc_base_seconds    = 0u;
    int32_t  rtc_bias_seconds    = 0;
    int64_t  effective_rtc_sec   = 0ll;
    bool     sram_checksum_ok    = true;
};

using VjExiDmaDoneCallback = std::function<void(const VjExiDmaTransferLog& log_entry)>;

class VjExiRtcSramBus {
public:
    VjExiRtcSramBus();

    void reset();

    // ---- Static SRAM Checksum Utilities (0x04..0x13 big-endian u16 words) ----
    [[nodiscard]] static VjExiSramChecksums compute_sram_checksums(
        const std::array<uint8_t, kVjExiSramSizeBytes>& sram
    ) noexcept;
    [[nodiscard]] static bool verify_sram_checksum(
        const std::array<uint8_t, kVjExiSramSizeBytes>& sram
    ) noexcept;
    static void update_sram_checksum(std::array<uint8_t, kVjExiSramSizeBytes>& sram) noexcept;

    // ---- Channel Arbitration (0..2) & Device Selection (0..2) ----
    bool exi_lock(uint8_t channel, uint32_t owner_token = 1u) noexcept;
    bool exi_unlock(uint8_t channel, uint32_t owner_token = 1u) noexcept;
    bool exi_select(
        uint8_t channel,
        uint8_t device,
        VjExiClockFreq freq = VjExiClockFreq::Freq8MHz
    ) noexcept;
    bool exi_deselect(uint8_t channel) noexcept;

    // ---- EXIImm (1..4 byte big-endian) & EXIDma Transfers ----
    bool exi_imm_write(uint8_t channel, uint32_t value, uint8_t byte_len) noexcept;
    bool exi_imm_read(uint8_t channel, uint8_t byte_len, uint32_t& out_value) noexcept;
    bool exi_dma_transfer(
        uint8_t channel,
        VjExiTransferDir direction,
        std::span<uint8_t> buffer,
        uint32_t guest_token = 0u
    );
    bool exi_sync(uint8_t channel) const noexcept;
    void set_dma_callback(VjExiDmaDoneCallback cb);

    // ---- RTC Epoch Counter + Signed Bias ----
    void set_rtc_seconds(uint32_t seconds_since_2000) noexcept;
    void advance_rtc_seconds(uint32_t delta_seconds) noexcept;
    void advance_timebase_ticks(uint64_t delta_ticks) noexcept;
    [[nodiscard]] uint32_t rtc_seconds() const noexcept { return rtc_seconds_; }
    void set_sram_counter_bias(int32_t bias_seconds) noexcept;
    [[nodiscard]] int32_t sram_counter_bias() const noexcept;
    [[nodiscard]] int64_t effective_rtc_seconds() const noexcept;

    // ---- 64-Byte Boot SRAM Flags, Raw Access & Repair ----
    void set_sram_progressive_scan(bool enabled) noexcept;
    void set_sram_eurgb60(bool enabled) noexcept;
    void set_sram_sound_mode(VjExiSoundMode mode) noexcept;
    void set_sram_display_offset_h(int8_t offset) noexcept;
    void set_sram_language(VjExiSramLanguage lang) noexcept;
    [[nodiscard]] VjExiSramBootFlags read_sram_boot_flags() const noexcept;

    // Verifies SRAM checksum; if corrupt, recalculates and repairs bytes 0x00..0x03.
    // Returns true if corruption was detected and repaired, false if already valid.
    bool validate_and_repair_sram_checksum() noexcept;

    void set_sram_raw(const std::array<uint8_t, kVjExiSramSizeBytes>& raw) noexcept { sram_ = raw; }
    [[nodiscard]] const std::array<uint8_t, kVjExiSramSizeBytes>& sram_raw() const noexcept { return sram_; }
    [[nodiscard]] std::array<uint8_t, kVjExiSramSizeBytes>& sram_raw_mutable() noexcept { return sram_; }

    // Clean-room synthetic IPL font ROM buffer & virtual MemCard device IDs
    void load_ipl_font_rom(std::span<const uint8_t> font_data);
    void set_memcard_attached(uint8_t slot_index, bool attached, uint32_t device_id = 0x00000004u) noexcept;

    // ---- Inspection & Diagnostics ----
    [[nodiscard]] static VjExiDeviceKind device_kind(uint8_t channel, uint8_t device) noexcept;
    [[nodiscard]] VjExiChannelSnapshot channel_snapshot(uint8_t channel) const noexcept;
    [[nodiscard]] const std::vector<VjExiDmaTransferLog>& dma_log() const noexcept { return dma_log_; }
    [[nodiscard]] VjExiBusStats stats() const noexcept;

private:
    enum class MaskRomRegion : uint8_t {
        None       = 0u,
        DeviceId   = 1u,
        IplFontRom = 2u,
        Rtc        = 3u,
        Sram       = 4u
    };

    struct DecodedMaskRomCmd {
        MaskRomRegion region      = MaskRomRegion::None;
        bool          is_write    = false;
        uint32_t      base_offset = 0u;
    };

    static DecodedMaskRomCmd decode_mask_rom_cmd(uint32_t cmd) noexcept;
    static uint16_t read_be16(const uint8_t* ptr) noexcept;
    static void write_be16(uint8_t* ptr, uint16_t val) noexcept;
    static uint32_t read_be32(const uint8_t* ptr) noexcept;
    static void write_be32(uint8_t* ptr, uint32_t val) noexcept;

    uint8_t read_device_byte(uint8_t channel, uint8_t device, uint32_t cmd, uint32_t cursor) const noexcept;
    void write_device_byte(uint8_t channel, uint8_t device, uint32_t cmd, uint32_t cursor, uint8_t val) noexcept;

    std::array<VjExiChannelSnapshot, kVjExiChannelCount> channels_{};
    std::array<uint8_t, kVjExiSramSizeBytes>             sram_{};
    std::vector<uint8_t>                                 ipl_font_rom_{};
    std::array<bool, 2u>                                 memcard_attached_{true, false};
    std::array<uint32_t, 2u>                             memcard_ids_{0x00000004u, 0x00000004u};

    uint32_t rtc_seconds_          = 0u;
    uint64_t rtc_tick_remainder_   = 0ull;
    uint64_t total_locks_          = 0ull;
    uint64_t lock_contentions_     = 0ull;
    uint64_t total_imm_transfers_  = 0ull;
    uint64_t total_dma_transfers_  = 0ull;
    uint64_t total_dma_bytes_      = 0ull;

    std::vector<VjExiDmaTransferLog> dma_log_{};
    VjExiDmaDoneCallback             dma_cb_{};
};

} // namespace vj::runtime
