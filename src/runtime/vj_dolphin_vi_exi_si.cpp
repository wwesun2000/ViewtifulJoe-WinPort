#include "vj_dolphin_vi_exi_si.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

namespace {

inline uint16_t read_be16(const uint8_t* ptr) noexcept {
    return static_cast<uint16_t>((static_cast<uint16_t>(ptr[0]) << 8u) |
                                 static_cast<uint16_t>(ptr[1]));
}

inline void write_be16(uint8_t* ptr, uint16_t val) noexcept {
    ptr[0] = static_cast<uint8_t>((val >> 8u) & 0xFFu);
    ptr[1] = static_cast<uint8_t>(val & 0xFFu);
}

} // namespace

// ============================================================================
// 1. ViController Implementation
// ============================================================================

ViController::ViController() noexcept {
    reset();
}

void ViController::reset() noexcept {
    dtv_cable_connected_  = true;
    timing_               = timing_for_mode(ViMode::Ntsc60Interlaced);
    pending_cfg_          = ViConfig{};
    has_pending_cfg_      = false;
    has_pending_flush_    = false;
    fb_width_             = 640u;
    fb_height_            = 480u;
    black_screen_         = false;
    pending_black_screen_ = false;
    active_xfb_token_     = 0u;
    pending_xfb_token_    = 0u;
    retrace_count_        = 0u;
    current_line_         = 0u;
    current_field_        = 0u;
    total_lines_scanned_  = 0u;
    elapsed_us_           = 0.0;
    line_remainder_us_    = 0.0;
    pre_retrace_cb_       = nullptr;
    post_retrace_cb_      = nullptr;
}

ViMode ViController::clamp_mode_for_dtv(ViMode requested, bool dtv_connected) noexcept {
    if (dtv_connected) {
        return requested;
    }
    if (requested == ViMode::Ntsc60Progressive) {
        return ViMode::Ntsc60Interlaced;
    }
    if (requested == ViMode::Pal60Progressive) {
        return ViMode::Pal60Interlaced;
    }
    return requested;
}

void ViController::configure(const ViConfig& cfg) noexcept {
    dtv_cable_connected_ = cfg.dtv_cable_connected;
    pending_cfg_         = cfg;
    has_pending_cfg_     = true;
    // Apply immediately when no frames have started yet so initial timing queries match right away.
    if (total_lines_scanned_ == 0u && retrace_count_ == 0u) {
        latch_pending_state();
    }
}

void ViController::set_dtv_cable_connected(bool connected) noexcept {
    dtv_cable_connected_ = connected;
    if (!connected && timing_.progressive) {
        timing_ = timing_for_mode(clamp_mode_for_dtv(timing_.mode, false));
    }
}

void ViController::set_black_screen(bool black) noexcept {
    pending_black_screen_ = black;
}

void ViController::set_next_framebuffer_token(uint32_t xfb_token) noexcept {
    pending_xfb_token_ = xfb_token;
}

void ViController::flush() noexcept {
    has_pending_flush_ = true;
}

ViRetraceCallback ViController::set_pre_retrace_callback(ViRetraceCallback cb) {
    ViRetraceCallback prev = std::move(pre_retrace_cb_);
    pre_retrace_cb_ = std::move(cb);
    return prev;
}

ViRetraceCallback ViController::set_post_retrace_callback(ViRetraceCallback cb) {
    ViRetraceCallback prev = std::move(post_retrace_cb_);
    post_retrace_cb_ = std::move(cb);
    return prev;
}

void ViController::latch_pending_state() noexcept {
    if (has_pending_cfg_) {
        const ViMode effective = clamp_mode_for_dtv(pending_cfg_.mode, dtv_cable_connected_);
        timing_                = timing_for_mode(effective);
        fb_width_              = pending_cfg_.fb_width;
        fb_height_             = pending_cfg_.fb_height;
        black_screen_          = pending_cfg_.black_screen;
        pending_black_screen_  = pending_cfg_.black_screen;
        has_pending_cfg_       = false;
        if (timing_.progressive) {
            current_field_ = 0u;
        }
    }
    if (has_pending_flush_) {
        active_xfb_token_  = pending_xfb_token_;
        black_screen_      = pending_black_screen_;
        has_pending_flush_ = false;
    }
}

uint32_t ViController::advance_lines(uint32_t line_count) {
    uint32_t retraces = 0u;
    for (uint32_t i = 0u; i < line_count; ++i) {
        ++current_line_;
        ++total_lines_scanned_;
        elapsed_us_ += timing_.line_duration_us;

        if (current_line_ >= timing_.total_lines) {
            current_line_ = 0u;
            const uint32_t next_retrace = retrace_count_ + 1u;

            if (pre_retrace_cb_) {
                pre_retrace_cb_(next_retrace);
            }

            retrace_count_ = next_retrace;
            if (timing_.progressive) {
                current_field_ = 0u;
            } else {
                current_field_ ^= 1u;
            }
            latch_pending_state();

            if (post_retrace_cb_) {
                post_retrace_cb_(retrace_count_);
            }
            ++retraces;
        }
    }
    return retraces;
}

uint32_t ViController::advance_microseconds(double delta_us) {
    if (delta_us <= 0.0 || timing_.line_duration_us <= 0.0) {
        return 0u;
    }
    line_remainder_us_ += delta_us;
    const double whole_lines = std::floor(line_remainder_us_ / timing_.line_duration_us);
    if (whole_lines < 1.0) {
        return 0u;
    }
    const uint32_t lines = static_cast<uint32_t>(whole_lines);
    line_remainder_us_ -= static_cast<double>(lines) * timing_.line_duration_us;
    return advance_lines(lines);
}

uint32_t ViController::advance_one_frame() {
    return advance_lines(timing_.total_lines);
}

ViStateSnapshot ViController::snapshot() const noexcept {
    ViStateSnapshot snap{};
    snap.active_mode         = timing_.mode;
    snap.retrace_count       = retrace_count_;
    snap.current_line        = current_line_;
    snap.current_field       = current_field_;
    snap.active_xfb_token    = active_xfb_token_;
    snap.pending_xfb_token   = pending_xfb_token_;
    snap.fb_width            = fb_width_;
    snap.fb_height           = fb_height_;
    snap.in_vblank           = is_in_vblank();
    snap.black_screen        = black_screen_;
    snap.dtv_cable_connected = dtv_cable_connected_;
    snap.progressive_active  = timing_.progressive;
    snap.total_lines_scanned = total_lines_scanned_;
    snap.elapsed_us          = elapsed_us_;
    return snap;
}

// ============================================================================
// 2. ExiBus Implementation
// ============================================================================

ExiBus::ExiBus() {
    reset();
}

void ExiBus::reset() {
    for (auto& ch : channels_) {
        ch = ExiChannelState{};
    }
    sram_.fill(0u);
    sram_[0x11u] = 0x04u; // Default stereo audio flag
    sram_[0x12u] = 0x00u; // Default language = English (0)
    update_sram_checksum(sram_);
    ipl_font_rom_.clear();
    rtc_seconds_ = 0u;
    dma_history_.clear();
    dma_cb_ = nullptr;
}

ExiSramChecksums ExiBus::compute_sram_checksums(const std::array<uint8_t, kExiSramSizeBytes>& sram) noexcept {
    uint16_t sum     = 0u;
    uint16_t sum_inv = 0u;
    for (size_t i = 0u; i < 8u; ++i) {
        const uint16_t word = read_be16(&sram[0x04u + i * 2u]);
        sum     = static_cast<uint16_t>(sum + word);
        sum_inv = static_cast<uint16_t>(sum_inv + static_cast<uint16_t>(word ^ 0xFFFFu));
    }
    return ExiSramChecksums{ sum, sum_inv };
}

bool ExiBus::verify_sram_checksum(const std::array<uint8_t, kExiSramSizeBytes>& sram) noexcept {
    const ExiSramChecksums expected = compute_sram_checksums(sram);
    const uint16_t stored_sum       = read_be16(&sram[0x00u]);
    const uint16_t stored_inv       = read_be16(&sram[0x02u]);
    return (stored_sum == expected.sum) && (stored_inv == expected.sum_inv);
}

void ExiBus::update_sram_checksum(std::array<uint8_t, kExiSramSizeBytes>& sram) noexcept {
    const ExiSramChecksums chk = compute_sram_checksums(sram);
    write_be16(&sram[0x00u], chk.sum);
    write_be16(&sram[0x02u], chk.sum_inv);
}

bool ExiBus::lock_channel(uint8_t channel) noexcept {
    if (channel >= kExiChannelCount) {
        return false;
    }
    if (channels_[channel].locked) {
        return false;
    }
    channels_[channel].locked = true;
    return true;
}

bool ExiBus::unlock_channel(uint8_t channel) noexcept {
    if (channel >= kExiChannelCount || !channels_[channel].locked) {
        return false;
    }
    channels_[channel].locked = false;
    return true;
}

bool ExiBus::select_device(uint8_t channel, uint8_t device, ExiClockFreq freq) noexcept {
    if (channel >= kExiChannelCount || device >= kExiDevicesPerChannel) {
        return false;
    }
    auto& ch = channels_[channel];
    if (ch.device_selected) {
        return false; // Hardware enforces exclusive chip-select per channel
    }
    ch.device_selected = true;
    ch.selected_device = device;
    ch.clock_freq      = freq;
    ch.active_command  = 0u;
    ch.has_command     = false;
    ch.byte_cursor     = 0u;
    return true;
}

bool ExiBus::deselect_channel(uint8_t channel) noexcept {
    if (channel >= kExiChannelCount) {
        return false;
    }
    auto& ch = channels_[channel];
    ch.device_selected = false;
    ch.has_command     = false;
    ch.active_command  = 0u;
    ch.byte_cursor     = 0u;
    return true;
}

ExiDeviceKind ExiBus::device_kind(uint8_t channel, uint8_t device) noexcept {
    if (channel == 0u) {
        if (device == 0u) { return ExiDeviceKind::MemoryCardA; }
        if (device == 1u) { return ExiDeviceKind::MaskRomRtcSram; }
        if (device == 2u) { return ExiDeviceKind::SerialPort1; }
    } else if (channel == 1u) {
        if (device == 0u) { return ExiDeviceKind::MemoryCardB; }
    } else if (channel == 2u) {
        if (device == 0u) { return ExiDeviceKind::Ad16Debug; }
    }
    return ExiDeviceKind::None;
}

ExiBus::MaskRomTransaction ExiBus::decode_mask_rom_command(uint32_t cmd) noexcept {
    MaskRomTransaction tx{};
    const bool is_write = (cmd & kExiCmdMaskRomWrite) != 0u;
    const uint32_t base_cmd = cmd & ~kExiCmdMaskRomWrite;

    if ((base_cmd & 0x60000000u) == 0x20000000u) {
        // RTC (0x20000000 / 0xA0000000) vs SRAM (0x20000100..0x200010C0 / 0xA0000100..0xA00010C0)
        if ((base_cmd & 0xFFFFFC00u) == kExiCmdReadRtc) {
            const uint32_t sub = base_cmd & 0x000003FFu;
            if (sub == 0u) {
                tx.target      = MaskRomTarget::Rtc;
                tx.is_write    = is_write;
                tx.base_offset = 0u;
                return tx;
            }
            if (sub >= 0x100u) {
                tx.target      = MaskRomTarget::Sram;
                tx.is_write    = is_write;
                tx.base_offset = (sub - 0x100u) >> 6u;
                return tx;
            }
        }
        if (base_cmd >= kExiCmdReadSramBase && base_cmd < (kExiCmdReadSramBase + (static_cast<uint32_t>(kExiSramSizeBytes) << 6u))) {
            tx.target      = MaskRomTarget::Sram;
            tx.is_write    = is_write;
            tx.base_offset = (base_cmd - kExiCmdReadSramBase) >> 6u;
            return tx;
        }
        return tx;
    }

    // IPL Mask / Font ROM read: top 2 bits == 0b00, address encoded in bits [29:6]
    if (!is_write && (base_cmd & 0x40000000u) == 0u) {
        tx.target      = MaskRomTarget::IplFontRom;
        tx.is_write    = false;
        tx.base_offset = (base_cmd >> 6u) & 0x00FFFFFFu;
    }
    return tx;
}

uint8_t ExiBus::read_device_byte(uint8_t channel, uint8_t device, uint32_t cmd, uint32_t cursor) const noexcept {
    if (device_kind(channel, device) != ExiDeviceKind::MaskRomRtcSram) {
        return 0xFFu;
    }
    const MaskRomTransaction tx = decode_mask_rom_command(cmd);
    if (tx.is_write) {
        return 0xFFu;
    }
    if (tx.target == MaskRomTarget::Rtc) {
        const uint32_t idx = cursor & 3u;
        const uint32_t shift = (3u - idx) * 8u;
        return static_cast<uint8_t>((rtc_seconds_ >> shift) & 0xFFu);
    }
    if (tx.target == MaskRomTarget::Sram) {
        const size_t pos = (static_cast<size_t>(tx.base_offset) + static_cast<size_t>(cursor)) % kExiSramSizeBytes;
        return sram_[pos];
    }
    if (tx.target == MaskRomTarget::IplFontRom) {
        const size_t pos = static_cast<size_t>(tx.base_offset) + static_cast<size_t>(cursor);
        if (pos < ipl_font_rom_.size()) {
            return ipl_font_rom_[pos];
        }
        return 0x00u;
    }
    return 0xFFu;
}

void ExiBus::write_device_byte(uint8_t channel, uint8_t device, uint32_t cmd, uint32_t cursor, uint8_t byte_val) noexcept {
    if (device_kind(channel, device) != ExiDeviceKind::MaskRomRtcSram) {
        return;
    }
    const MaskRomTransaction tx = decode_mask_rom_command(cmd);
    if (!tx.is_write) {
        return;
    }
    if (tx.target == MaskRomTarget::Rtc) {
        const uint32_t idx   = cursor & 3u;
        const uint32_t shift = (3u - idx) * 8u;
        const uint32_t mask  = ~(0xFFu << shift);
        rtc_seconds_ = (rtc_seconds_ & mask) | (static_cast<uint32_t>(byte_val) << shift);
        return;
    }
    if (tx.target == MaskRomTarget::Sram) {
        const size_t pos = (static_cast<size_t>(tx.base_offset) + static_cast<size_t>(cursor)) % kExiSramSizeBytes;
        sram_[pos] = byte_val;
    }
}

bool ExiBus::imm_write(uint8_t channel, uint32_t value, uint8_t byte_len) noexcept {
    if (channel >= kExiChannelCount || byte_len == 0u || byte_len > 4u) {
        return false;
    }
    auto& ch = channels_[channel];
    if (!ch.device_selected) {
        return false;
    }
    ++ch.imm_tx_count;

    // First 4-byte immediate write after chip-select frames the EXI command word.
    if (!ch.has_command && byte_len == 4u) {
        ch.active_command = value;
        ch.has_command    = true;
        ch.byte_cursor    = 0u;
        return true;
    }

    if (!ch.has_command) {
        ch.active_command = value;
        ch.has_command    = true;
        ch.byte_cursor    = 0u;
        return true;
    }

    for (uint8_t i = 0u; i < byte_len; ++i) {
        const uint32_t shift = static_cast<uint32_t>(byte_len - 1u - i) * 8u;
        const uint8_t b      = static_cast<uint8_t>((value >> shift) & 0xFFu);
        write_device_byte(channel, ch.selected_device, ch.active_command, ch.byte_cursor, b);
        ++ch.byte_cursor;
    }
    return true;
}

bool ExiBus::imm_read(uint8_t channel, uint8_t byte_len, uint32_t& out_value) noexcept {
    out_value = 0u;
    if (channel >= kExiChannelCount || byte_len == 0u || byte_len > 4u) {
        return false;
    }
    auto& ch = channels_[channel];
    if (!ch.device_selected || !ch.has_command) {
        return false;
    }
    ++ch.imm_tx_count;

    uint32_t acc = 0u;
    for (uint8_t i = 0u; i < byte_len; ++i) {
        const uint8_t b = read_device_byte(channel, ch.selected_device, ch.active_command, ch.byte_cursor);
        acc = (acc << 8u) | static_cast<uint32_t>(b);
        ++ch.byte_cursor;
    }
    out_value = acc;
    return true;
}

bool ExiBus::dma_transfer(
    uint8_t channel,
    ExiTransferDir dir,
    std::span<uint8_t> buffer,
    uint32_t guest_token
) {
    ExiDmaRecord rec{};
    rec.channel      = channel;
    rec.direction    = dir;
    rec.length_bytes = static_cast<uint32_t>(buffer.size());
    rec.guest_token  = guest_token;

    if (channel >= kExiChannelCount || buffer.empty()) {
        rec.succeeded = false;
        dma_history_.push_back(rec);
        return false;
    }
    auto& ch = channels_[channel];
    rec.device       = ch.selected_device;
    rec.command_word = ch.active_command;

    if (!ch.device_selected || !ch.has_command) {
        rec.succeeded = false;
        dma_history_.push_back(rec);
        return false;
    }

    if (dir == ExiTransferDir::Read) {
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

    ++ch.dma_tx_count;
    ch.dma_bytes_total += static_cast<uint64_t>(buffer.size());
    rec.succeeded = true;
    dma_history_.push_back(rec);
    if (dma_cb_) {
        dma_cb_(rec);
    }
    return true;
}

void ExiBus::set_dma_callback(ExiDmaCallback cb) {
    dma_cb_ = std::move(cb);
}

void ExiBus::load_ipl_font_rom(std::span<const uint8_t> font_data) {
    ipl_font_rom_.assign(font_data.begin(), font_data.end());
}

void ExiBus::set_sram_language(uint8_t lang_code) noexcept {
    sram_[0x12u] = lang_code;
    update_sram_checksum(sram_);
}

void ExiBus::set_sram_progressive_flag(bool enabled) noexcept {
    if (enabled) {
        sram_[0x11u] = static_cast<uint8_t>(sram_[0x11u] | 0x80u);
    } else {
        sram_[0x11u] = static_cast<uint8_t>(sram_[0x11u] & ~0x80u);
    }
    update_sram_checksum(sram_);
}

void ExiBus::set_sram_eurgb60_flag(bool enabled) noexcept {
    if (enabled) {
        sram_[0x11u] = static_cast<uint8_t>(sram_[0x11u] | 0x40u);
    } else {
        sram_[0x11u] = static_cast<uint8_t>(sram_[0x11u] & ~0x40u);
    }
    update_sram_checksum(sram_);
}

ExiChannelState ExiBus::channel_state(uint8_t channel) const noexcept {
    if (channel >= kExiChannelCount) {
        return ExiChannelState{};
    }
    return channels_[channel];
}

uint64_t ExiBus::total_dma_bytes() const noexcept {
    uint64_t total = 0u;
    for (const auto& ch : channels_) {
        total += ch.dma_bytes_total;
    }
    return total;
}

// ============================================================================
// 3. SiController Implementation
// ============================================================================

SiController::SiController() noexcept {
    reset();
}

void SiController::reset() noexcept {
    poll_cfg_ = SiPollConfig{};
    for (uint8_t i = 0u; i < kSiPortCount; ++i) {
        ports_[i]              = SiPortState{};
        ports_[i].poll_enabled = ((poll_cfg_.port_enable_mask & (1u << i)) != 0u);
    }
    line_accumulator_ = 0u;
    polls_this_frame_ = 0u;
    total_polls_      = 0u;
}

void SiController::set_poll_config(const SiPollConfig& cfg) noexcept {
    poll_cfg_ = cfg;
    for (uint8_t i = 0u; i < kSiPortCount; ++i) {
        ports_[i].poll_enabled = ((poll_cfg_.port_enable_mask & (1u << i)) != 0u);
    }
}

bool SiController::connect_port(uint8_t port, SiDeviceType type) noexcept {
    if (port >= kSiPortCount || type == SiDeviceType::None) {
        return false;
    }
    auto& p        = ports_[port];
    p.connected    = true;
    p.device_type  = type;
    p.origin_dirty = true;
    p.rumble_active = false;
    p.raw_input    = SiPadInput{};
    p.origin       = SiPadOrigin{};
    p.calibrated   = SiCalibratedInput{};
    p.channel_word0 = 0u;
    p.channel_word1 = 0u;
    return true;
}

bool SiController::disconnect_port(uint8_t port) noexcept {
    if (port >= kSiPortCount) {
        return false;
    }
    auto& p        = ports_[port];
    p.connected    = false;
    p.device_type  = SiDeviceType::None;
    p.origin_dirty = false;
    p.rumble_active = false;
    p.raw_input    = SiPadInput{};
    p.origin       = SiPadOrigin{};
    p.calibrated   = SiCalibratedInput{};
    p.channel_word0 = 0u;
    p.channel_word1 = 0u;
    return true;
}

bool SiController::set_port_input(uint8_t port, const SiPadInput& input) noexcept {
    if (port >= kSiPortCount || !ports_[port].connected) {
        return false;
    }
    ports_[port].raw_input = input;
    return true;
}

bool SiController::set_rumble(uint8_t port, bool enabled) noexcept {
    if (port >= kSiPortCount || !ports_[port].connected) {
        return false;
    }
    ports_[port].rumble_active = enabled;
    return true;
}

bool SiController::reset_origin(uint8_t port) noexcept {
    if (port >= kSiPortCount || !ports_[port].connected) {
        return false;
    }
    auto& p = ports_[port];
    p.origin_dirty = true;
    ++p.origin_resets;
    return true;
}

void SiController::reset_all_origins() noexcept {
    for (uint8_t i = 0u; i < kSiPortCount; ++i) {
        if (ports_[i].connected) {
            ports_[i].origin_dirty = true;
            ++ports_[i].origin_resets;
        }
    }
}

bool SiController::acknowledge_and_recalibrate_origin(uint8_t port) noexcept {
    if (port >= kSiPortCount || !ports_[port].connected) {
        return false;
    }
    auto& p             = ports_[port];
    p.origin.stick_x    = p.raw_input.stick_x;
    p.origin.stick_y    = p.raw_input.stick_y;
    p.origin.substick_x = p.raw_input.substick_x;
    p.origin.substick_y = p.raw_input.substick_y;
    p.origin.trigger_l  = p.raw_input.trigger_l;
    p.origin.trigger_r  = p.raw_input.trigger_r;
    p.origin.calibrated = true;
    p.origin_dirty      = false;
    update_port_words(p);
    return true;
}

int8_t SiController::clamp_signed_delta(int32_t delta) noexcept {
    const int32_t clamped = std::clamp(delta, -128, 127);
    return static_cast<int8_t>(clamped);
}

uint8_t SiController::clamp_trigger_delta(uint8_t raw, uint8_t origin) noexcept {
    if (raw <= origin) {
        return 0u;
    }
    return static_cast<uint8_t>(raw - origin);
}

void SiController::update_port_words(SiPortState& p) noexcept {
    const uint16_t masked_buttons = static_cast<uint16_t>(p.raw_input.buttons & 0x1FFFu);
    const uint16_t origin_flag    = p.origin_dirty ? kSiWord0OriginDirtyBit : 0u;
    const uint16_t upper16        = static_cast<uint16_t>(masked_buttons | origin_flag);

    p.channel_word0 = (static_cast<uint32_t>(upper16) << 16u) |
                      (static_cast<uint32_t>(p.raw_input.stick_x) << 8u) |
                      static_cast<uint32_t>(p.raw_input.stick_y);

    p.channel_word1 = (static_cast<uint32_t>(p.raw_input.substick_x) << 24u) |
                      (static_cast<uint32_t>(p.raw_input.substick_y) << 16u) |
                      (static_cast<uint32_t>(p.raw_input.trigger_l) << 8u) |
                      static_cast<uint32_t>(p.raw_input.trigger_r);

    const uint8_t ox  = p.origin.calibrated ? p.origin.stick_x : 128u;
    const uint8_t oy  = p.origin.calibrated ? p.origin.stick_y : 128u;
    const uint8_t ocx = p.origin.calibrated ? p.origin.substick_x : 128u;
    const uint8_t ocy = p.origin.calibrated ? p.origin.substick_y : 128u;
    const uint8_t otl = p.origin.calibrated ? p.origin.trigger_l : 0u;
    const uint8_t otr = p.origin.calibrated ? p.origin.trigger_r : 0u;

    p.calibrated.buttons    = masked_buttons;
    p.calibrated.stick_x    = clamp_signed_delta(static_cast<int32_t>(p.raw_input.stick_x) - static_cast<int32_t>(ox));
    p.calibrated.stick_y    = clamp_signed_delta(static_cast<int32_t>(p.raw_input.stick_y) - static_cast<int32_t>(oy));
    p.calibrated.substick_x = clamp_signed_delta(static_cast<int32_t>(p.raw_input.substick_x) - static_cast<int32_t>(ocx));
    p.calibrated.substick_y = clamp_signed_delta(static_cast<int32_t>(p.raw_input.substick_y) - static_cast<int32_t>(ocy));
    p.calibrated.trigger_l  = clamp_trigger_delta(p.raw_input.trigger_l, otl);
    p.calibrated.trigger_r  = clamp_trigger_delta(p.raw_input.trigger_r, otr);
}

uint8_t SiController::poll_now() noexcept {
    uint8_t polled_mask = 0u;
    for (uint8_t i = 0u; i < kSiPortCount; ++i) {
        auto& p = ports_[i];
        if (!p.connected || !p.poll_enabled) {
            continue;
        }
        if (!p.origin.calibrated && !p.origin_dirty) {
            p.origin.calibrated = true;
        }
        update_port_words(p);
        ++p.poll_count;
        polled_mask = static_cast<uint8_t>(polled_mask | (1u << i));
    }
    if (polled_mask != 0u) {
        ++total_polls_;
    }
    return polled_mask;
}

uint32_t SiController::on_vi_lines_advanced(uint32_t lines, bool frame_wrapped) noexcept {
    if (poll_cfg_.x_lines == 0u || poll_cfg_.y_times == 0u) {
        if (frame_wrapped) {
            polls_this_frame_ = 0u;
            line_accumulator_ = 0u;
        }
        return 0u;
    }

    uint32_t polls_executed = 0u;
    line_accumulator_ += lines;

    while (line_accumulator_ >= poll_cfg_.x_lines && polls_this_frame_ < poll_cfg_.y_times) {
        line_accumulator_ -= poll_cfg_.x_lines;
        if (poll_now() != 0u) {
            ++polls_executed;
        }
        ++polls_this_frame_;
    }

    if (frame_wrapped) {
        polls_this_frame_ = 0u;
        line_accumulator_ = 0u;
    }
    return polls_executed;
}

SiPortState SiController::port_state(uint8_t port) const noexcept {
    if (port >= kSiPortCount) {
        return SiPortState{};
    }
    return ports_[port];
}

} // namespace vj::runtime
