#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vj::runtime {

// ============================================================================
// 1. Clean-Room Dolphin Video Interface (VI) Timing & Retrace Controller
// ============================================================================

enum class ViMode : uint8_t {
    Ntsc60Interlaced  = 0u, // VI_NTSC 480i (525 lines, 59.94 Hz)
    Ntsc60Progressive = 1u, // VI_NTSC 480p (525 lines, 59.94 Hz, progressive)
    Pal50Interlaced   = 2u, // VI_PAL  576i/528i (625 lines, 50.00 Hz)
    Pal60Interlaced   = 3u, // VI_EURGB60 480i (525 lines, 59.94 Hz)
    Pal60Progressive  = 4u  // VI_EURGB60 480p (525 lines, 59.94 Hz, progressive)
};

struct ViTimingSpec {
    ViMode   mode                   = ViMode::Ntsc60Interlaced;
    double   refresh_hz             = 60.0 / 1.001;
    uint32_t frame_duration_us      = 16683u;
    uint32_t total_lines            = 525u;
    uint32_t active_lines           = 480u;
    uint32_t vblank_start_line      = 480u;
    uint32_t retrace_trigger_line   = 1u;
    uint32_t vi_tv_format           = 0u; // 0 = VI_NTSC, 1 = VI_PAL, 5 = VI_EURGB60
    bool     progressive            = false;
    double   line_duration_us       = (1000000.0 / (60.0 / 1.001)) / 525.0;
    double   audio_subframes_per_vi = (32000.0 / (60.0 / 1.001)) / 160.0;
};

struct ViConfig {
    ViMode   mode                = ViMode::Ntsc60Interlaced;
    uint16_t fb_width            = 640u;
    uint16_t fb_height           = 480u;
    bool     black_screen        = false;
    bool     dtv_cable_connected = true;
};

struct ViStateSnapshot {
    ViMode   active_mode         = ViMode::Ntsc60Interlaced;
    uint32_t retrace_count       = 0u;
    uint32_t current_line        = 0u;
    uint32_t current_field       = 0u; // 0 = top/even (always 0 in progressive), 1 = bottom/odd
    uint32_t active_xfb_token    = 0u;
    uint32_t pending_xfb_token   = 0u;
    uint16_t fb_width            = 640u;
    uint16_t fb_height           = 480u;
    bool     in_vblank           = false;
    bool     black_screen        = false;
    bool     dtv_cable_connected = true;
    bool     progressive_active  = false;
    uint64_t total_lines_scanned = 0u;
    double   elapsed_us          = 0.0;
};

using ViRetraceCallback = std::function<void(uint32_t retrace_count)>;

class ViController {
public:
    ViController() noexcept;

    static constexpr ViTimingSpec timing_for_mode(ViMode mode) noexcept {
        ViTimingSpec spec{};
        spec.mode = mode;
        if (mode == ViMode::Pal50Interlaced) {
            spec.refresh_hz             = 50.0;
            spec.frame_duration_us      = 20000u;
            spec.total_lines            = 625u;
            spec.active_lines           = 528u;
            spec.vblank_start_line      = 528u;
            spec.retrace_trigger_line   = 1u;
            spec.vi_tv_format           = 1u; // VI_PAL
            spec.progressive            = false;
            spec.line_duration_us       = (1000000.0 / 50.0) / 625.0;
            spec.audio_subframes_per_vi = (32000.0 / 50.0) / 160.0;
            return spec;
        }
        const bool is_pal60 = (mode == ViMode::Pal60Interlaced || mode == ViMode::Pal60Progressive);
        const bool is_prog  = (mode == ViMode::Ntsc60Progressive || mode == ViMode::Pal60Progressive);
        spec.refresh_hz             = 60.0 / 1.001;
        spec.frame_duration_us      = 16683u;
        spec.total_lines            = 525u;
        spec.active_lines           = 480u;
        spec.vblank_start_line      = 480u;
        spec.retrace_trigger_line   = 1u;
        spec.vi_tv_format           = is_pal60 ? 5u : 0u; // VI_EURGB60 vs VI_NTSC
        spec.progressive            = is_prog;
        spec.line_duration_us       = (1000000.0 / (60.0 / 1.001)) / 525.0;
        spec.audio_subframes_per_vi = (32000.0 / (60.0 / 1.001)) / 160.0;
        return spec;
    }

    void reset() noexcept;
    void configure(const ViConfig& cfg) noexcept;
    void set_dtv_cable_connected(bool connected) noexcept;
    void set_black_screen(bool black) noexcept;
    void set_next_framebuffer_token(uint32_t xfb_token) noexcept;
    void flush() noexcept;

    ViRetraceCallback set_pre_retrace_callback(ViRetraceCallback cb);
    ViRetraceCallback set_post_retrace_callback(ViRetraceCallback cb);

    // Advances scanline counter; returns how many vertical retraces occurred.
    uint32_t advance_lines(uint32_t line_count);
    uint32_t advance_microseconds(double delta_us);
    uint32_t advance_one_frame();

    [[nodiscard]] const ViTimingSpec& timing() const noexcept { return timing_; }
    [[nodiscard]] uint32_t retrace_count() const noexcept { return retrace_count_; }
    [[nodiscard]] uint32_t current_line() const noexcept { return current_line_; }
    [[nodiscard]] uint32_t current_field() const noexcept { return current_field_; }
    [[nodiscard]] bool is_in_vblank() const noexcept { return current_line_ >= timing_.vblank_start_line; }
    [[nodiscard]] bool is_progressive_active() const noexcept { return timing_.progressive; }
    [[nodiscard]] bool is_dtv_connected() const noexcept { return dtv_cable_connected_; }
    [[nodiscard]] ViStateSnapshot snapshot() const noexcept;

private:
    static ViMode clamp_mode_for_dtv(ViMode requested, bool dtv_connected) noexcept;
    void latch_pending_state() noexcept;

    ViTimingSpec timing_{};
    ViConfig     pending_cfg_{};
    bool         has_pending_cfg_      = false;
    bool         has_pending_flush_    = false;

    uint16_t fb_width_                 = 640u;
    uint16_t fb_height_                = 480u;
    bool     black_screen_             = false;
    bool     pending_black_screen_     = false;
    bool     dtv_cable_connected_      = true;

    uint32_t active_xfb_token_         = 0u;
    uint32_t pending_xfb_token_        = 0u;
    uint32_t retrace_count_            = 0u;
    uint32_t current_line_             = 0u;
    uint32_t current_field_            = 0u;
    uint64_t total_lines_scanned_      = 0u;
    double   elapsed_us_               = 0.0;
    double   line_remainder_us_        = 0.0;

    ViRetraceCallback pre_retrace_cb_{};
    ViRetraceCallback post_retrace_cb_{};
};

// ============================================================================
// 2. Clean-Room Dolphin External Interface (EXI) Bus & IPL/RTC/SRAM Devices
// ============================================================================

inline constexpr uint8_t kExiChannelCount       = 3u;
inline constexpr uint8_t kExiDevicesPerChannel  = 3u;
inline constexpr size_t  kExiSramSizeBytes      = 64u;
inline constexpr uint32_t kExiCmdReadRtc        = 0x20000000u;
inline constexpr uint32_t kExiCmdWriteRtc       = 0xA0000000u;
inline constexpr uint32_t kExiCmdReadSramBase   = 0x20000100u;
inline constexpr uint32_t kExiCmdWriteSramBase  = 0xA0000100u;
inline constexpr uint32_t kExiCmdMaskRomWrite   = (uint32_t{1u} << 31u);

enum class ExiClockFreq : uint8_t {
    Freq1MHz  = 0u,
    Freq2MHz  = 1u,
    Freq4MHz  = 2u,
    Freq8MHz  = 3u,
    Freq16MHz = 4u,
    Freq32MHz = 5u
};

enum class ExiTransferDir : uint8_t {
    Read  = 0u,
    Write = 1u
};

enum class ExiDeviceKind : uint8_t {
    None           = 0u,
    MemoryCardA    = 1u,
    MaskRomRtcSram = 2u, // Channel 0, Device 1: IPL Font ROM, RTC, and 64-byte SRAM
    SerialPort1    = 3u,
    MemoryCardB    = 4u,
    Ad16Debug      = 5u
};

struct ExiSramChecksums {
    uint16_t sum     = 0u;
    uint16_t sum_inv = 0u;
};

struct ExiDmaRecord {
    uint8_t        channel       = 0u;
    uint8_t        device        = 0u;
    ExiTransferDir direction     = ExiTransferDir::Read;
    uint32_t       length_bytes  = 0u;
    uint32_t       guest_token   = 0u;
    uint32_t       command_word  = 0u;
    bool           succeeded     = false;
};

struct ExiChannelState {
    bool          locked            = false;
    bool          device_selected   = false;
    uint8_t       selected_device   = 0u;
    ExiClockFreq  clock_freq        = ExiClockFreq::Freq8MHz;
    uint32_t      active_command    = 0u;
    bool          has_command       = false;
    uint32_t      byte_cursor       = 0u;
    uint32_t      imm_tx_count      = 0u;
    uint32_t      dma_tx_count      = 0u;
    uint64_t      dma_bytes_total   = 0u;
};

using ExiDmaCallback = std::function<void(const ExiDmaRecord& rec)>;

class ExiBus {
public:
    ExiBus();

    void reset();

    // Clean-room SRAM checksum utilities (GameCube 64-byte SRAM layout:
    // bytes 0x00..0x01 = sum, 0x02..0x03 = inverse sum, covered range = 0x04..0x13).
    static ExiSramChecksums compute_sram_checksums(const std::array<uint8_t, kExiSramSizeBytes>& sram) noexcept;
    static bool verify_sram_checksum(const std::array<uint8_t, kExiSramSizeBytes>& sram) noexcept;
    static void update_sram_checksum(std::array<uint8_t, kExiSramSizeBytes>& sram) noexcept;

    // Channel arbitration and device selection
    bool lock_channel(uint8_t channel) noexcept;
    bool unlock_channel(uint8_t channel) noexcept;
    bool select_device(uint8_t channel, uint8_t device, ExiClockFreq freq = ExiClockFreq::Freq8MHz) noexcept;
    bool deselect_channel(uint8_t channel) noexcept;

    // Immediate 1..4 byte big-endian transfers
    bool imm_write(uint8_t channel, uint32_t value, uint8_t byte_len) noexcept;
    bool imm_read(uint8_t channel, uint8_t byte_len, uint32_t& out_value) noexcept;

    // Tracked DMA transfer between host buffer and selected EXI device
    bool dma_transfer(
        uint8_t channel,
        ExiTransferDir dir,
        std::span<uint8_t> buffer,
        uint32_t guest_token = 0u
    );

    void set_dma_callback(ExiDmaCallback cb);

    // Host-side device configuration (clean-room synthetic IPL font buffer, RTC, SRAM)
    void load_ipl_font_rom(std::span<const uint8_t> font_data);
    void set_rtc_seconds(uint32_t seconds_since_2000) noexcept { rtc_seconds_ = seconds_since_2000; }
    [[nodiscard]] uint32_t rtc_seconds() const noexcept { return rtc_seconds_; }

    void set_sram_raw(const std::array<uint8_t, kExiSramSizeBytes>& sram) noexcept { sram_ = sram; }
    [[nodiscard]] const std::array<uint8_t, kExiSramSizeBytes>& sram_raw() const noexcept { return sram_; }

    // Convenience helpers for standard SRAM metadata bytes
    void set_sram_language(uint8_t lang_code) noexcept;
    void set_sram_progressive_flag(bool enabled) noexcept;
    void set_sram_eurgb60_flag(bool enabled) noexcept;
    [[nodiscard]] uint8_t sram_language() const noexcept { return sram_[0x12u]; }
    [[nodiscard]] bool sram_progressive_flag() const noexcept { return (sram_[0x11u] & 0x80u) != 0u; }
    [[nodiscard]] bool sram_eurgb60_flag() const noexcept { return (sram_[0x11u] & 0x40u) != 0u; }

    [[nodiscard]] static ExiDeviceKind device_kind(uint8_t channel, uint8_t device) noexcept;
    [[nodiscard]] ExiChannelState channel_state(uint8_t channel) const noexcept;
    [[nodiscard]] const std::vector<ExiDmaRecord>& dma_history() const noexcept { return dma_history_; }
    [[nodiscard]] uint64_t total_dma_bytes() const noexcept;

private:
    enum class MaskRomTarget : uint8_t {
        None       = 0u,
        IplFontRom = 1u,
        Rtc        = 2u,
        Sram       = 3u
    };

    struct MaskRomTransaction {
        MaskRomTarget target = MaskRomTarget::None;
        bool          is_write = false;
        uint32_t      base_offset = 0u;
    };

    static MaskRomTransaction decode_mask_rom_command(uint32_t cmd) noexcept;
    uint8_t read_device_byte(uint8_t channel, uint8_t device, uint32_t cmd, uint32_t cursor) const noexcept;
    void write_device_byte(uint8_t channel, uint8_t device, uint32_t cmd, uint32_t cursor, uint8_t byte_val) noexcept;

    std::array<ExiChannelState, kExiChannelCount> channels_{};
    std::array<uint8_t, kExiSramSizeBytes>        sram_{};
    std::vector<uint8_t>                          ipl_font_rom_{};
    uint32_t                                      rtc_seconds_ = 0u;
    std::vector<ExiDmaRecord>                     dma_history_{};
    ExiDmaCallback                                dma_cb_{};
};

// ============================================================================
// 3. Clean-Room Dolphin Serial Interface (SI) 4-Port Controller Polling Engine
// ============================================================================

inline constexpr uint8_t  kSiPortCount           = 4u;
inline constexpr uint16_t kSiWord0OriginDirtyBit = 0x2000u;

enum class SiDeviceType : uint32_t {
    None               = 0x00000000u,
    StandardController = 0x09000000u,
    WaveBird           = 0x09000300u
};

struct SiPadInput {
    uint16_t buttons    = 0u;   // GameCube button bitmask (bits 0..11)
    uint8_t  stick_x    = 128u;
    uint8_t  stick_y    = 128u;
    uint8_t  substick_x = 128u;
    uint8_t  substick_y = 128u;
    uint8_t  trigger_l  = 0u;
    uint8_t  trigger_r  = 0u;
};

struct SiPadOrigin {
    uint8_t stick_x    = 128u;
    uint8_t stick_y    = 128u;
    uint8_t substick_x = 128u;
    uint8_t substick_y = 128u;
    uint8_t trigger_l  = 0u;
    uint8_t trigger_r  = 0u;
    bool    calibrated = false;
};

struct SiCalibratedInput {
    uint16_t buttons    = 0u;
    int8_t   stick_x    = 0;
    int8_t   stick_y    = 0;
    int8_t   substick_x = 0;
    int8_t   substick_y = 0;
    uint8_t  trigger_l  = 0u;
    uint8_t  trigger_r  = 0u;
};

struct SiPortState {
    bool              connected       = false;
    SiDeviceType      device_type     = SiDeviceType::None;
    bool              poll_enabled    = false;
    bool              rumble_active   = false;
    bool              origin_dirty    = false;
    uint32_t          poll_count      = 0u;
    uint32_t          origin_resets   = 0u;
    SiPadOrigin       origin{};
    SiPadInput        raw_input{};
    SiCalibratedInput calibrated{};
    uint32_t          channel_word0   = 0u;
    uint32_t          channel_word1   = 0u;
};

struct SiPollConfig {
    uint16_t x_lines          = 492u; // VI lines between polls (0 disables automatic polling)
    uint8_t  y_times          = 1u;   // Maximum automatic polls per VI frame
    uint8_t  port_enable_mask = 0x0Fu;
};

class SiController {
public:
    SiController() noexcept;

    void reset() noexcept;
    void set_poll_config(const SiPollConfig& cfg) noexcept;
    [[nodiscard]] const SiPollConfig& poll_config() const noexcept { return poll_cfg_; }

    bool connect_port(uint8_t port, SiDeviceType type = SiDeviceType::StandardController) noexcept;
    bool disconnect_port(uint8_t port) noexcept;
    bool set_port_input(uint8_t port, const SiPadInput& input) noexcept;
    bool set_rumble(uint8_t port, bool enabled) noexcept;

    // Marks origin dirty so the next poll or explicit recalibration captures the neutral center.
    bool reset_origin(uint8_t port) noexcept;
    void reset_all_origins() noexcept;
    bool acknowledge_and_recalibrate_origin(uint8_t port) noexcept;

    // Immediately polls all connected and enabled ports; returns bitmask of polled ports.
    uint8_t poll_now() noexcept;

    // Advances SI line scheduler synchronized to ViController; returns number of polls executed.
    uint32_t on_vi_lines_advanced(uint32_t lines, bool frame_wrapped) noexcept;

    [[nodiscard]] SiPortState port_state(uint8_t port) const noexcept;
    [[nodiscard]] uint32_t total_polls() const noexcept { return total_polls_; }
    [[nodiscard]] uint8_t polls_this_frame() const noexcept { return polls_this_frame_; }

private:
    static int8_t clamp_signed_delta(int32_t delta) noexcept;
    static uint8_t clamp_trigger_delta(uint8_t raw, uint8_t origin) noexcept;
    void update_port_words(SiPortState& port) noexcept;

    SiPollConfig                         poll_cfg_{};
    std::array<SiPortState, kSiPortCount> ports_{};
    uint32_t                             line_accumulator_ = 0u;
    uint8_t                              polls_this_frame_ = 0u;
    uint32_t                             total_polls_      = 0u;
};

} // namespace vj::runtime
