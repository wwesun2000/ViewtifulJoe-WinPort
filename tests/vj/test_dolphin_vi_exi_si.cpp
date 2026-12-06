#include "vj_dolphin_vi_exi_si.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

void test_vi_ntsc_pal50_pal60_480p_timing() {
    using namespace vj::runtime;

    const auto ntsc = ViController::timing_for_mode(ViMode::Ntsc60Interlaced);
    VJ_CHECK(ntsc.total_lines == 525u);
    VJ_CHECK(ntsc.active_lines == 480u);
    VJ_CHECK(ntsc.frame_duration_us == 16683u);
    VJ_CHECK(ntsc.vi_tv_format == 0u);
    VJ_CHECK(!ntsc.progressive);
    VJ_CHECK(std::abs(ntsc.refresh_hz - (60.0 / 1.001)) < 1e-6);

    const auto pal50 = ViController::timing_for_mode(ViMode::Pal50Interlaced);
    VJ_CHECK(pal50.total_lines == 625u);
    VJ_CHECK(pal50.active_lines == 528u);
    VJ_CHECK(pal50.frame_duration_us == 20000u);
    VJ_CHECK(pal50.vi_tv_format == 1u);
    VJ_CHECK(!pal50.progressive);
    VJ_CHECK(std::abs(pal50.refresh_hz - 50.0) < 1e-6);
    VJ_CHECK(std::abs(pal50.audio_subframes_per_vi - 4.0) < 1e-6);

    const auto pal60 = ViController::timing_for_mode(ViMode::Pal60Interlaced);
    VJ_CHECK(pal60.total_lines == 525u);
    VJ_CHECK(pal60.vi_tv_format == 5u);
    VJ_CHECK(!pal60.progressive);

    const auto prog = ViController::timing_for_mode(ViMode::Ntsc60Progressive);
    VJ_CHECK(prog.total_lines == 525u);
    VJ_CHECK(prog.progressive);
    VJ_CHECK(prog.vi_tv_format == 0u);
}

void test_vi_retrace_callbacks_and_dtv_clamp() {
    using namespace vj::runtime;

    ViController vi;
    ViConfig cfg{};
    cfg.mode                = ViMode::Ntsc60Progressive;
    cfg.fb_width            = 640u;
    cfg.fb_height           = 480u;
    cfg.dtv_cable_connected = true;
    vi.configure(cfg);
    VJ_CHECK(vi.is_progressive_active());

    std::vector<std::string> events;
    vi.set_pre_retrace_callback([&](uint32_t rc) {
        events.push_back("pre:" + std::to_string(rc));
    });
    vi.set_post_retrace_callback([&](uint32_t rc) {
        events.push_back("post:" + std::to_string(rc));
    });

    vi.set_next_framebuffer_token(0x11223344u);
    vi.set_black_screen(true);
    vi.flush();

    // Advance into vblank without wrapping
    VJ_CHECK(vi.advance_lines(490u) == 0u);
    VJ_CHECK(vi.is_in_vblank());
    VJ_CHECK(vi.snapshot().active_xfb_token == 0u);

    // Finish the frame -> should fire pre then post and latch XFB + black screen
    VJ_CHECK(vi.advance_lines(35u) == 1u);
    VJ_CHECK(vi.retrace_count() == 1u);
    VJ_CHECK(vi.current_field() == 0u); // Progressive stays on field 0
    VJ_CHECK(vi.snapshot().active_xfb_token == 0x11223344u);
    VJ_CHECK(vi.snapshot().black_screen);
    VJ_CHECK(events.size() == 2u && events[0] == "pre:1" && events[1] == "post:1");

    // Disconnecting DTV cable drops 480p back to 480i and toggles field per retrace
    vi.set_dtv_cable_connected(false);
    VJ_CHECK(!vi.is_progressive_active());
    VJ_CHECK(vi.advance_one_frame() == 1u);
    VJ_CHECK(vi.current_field() == 1u);
    VJ_CHECK(vi.advance_one_frame() == 1u);
    VJ_CHECK(vi.current_field() == 0u);

    // PAL50 microsecond pacing: 40,000 us == exactly 2 PAL50 frames
    ViConfig pal_cfg{};
    pal_cfg.mode = ViMode::Pal50Interlaced;
    vi.reset();
    vi.configure(pal_cfg);
    VJ_CHECK(vi.advance_microseconds(40000.0) == 2u);
    VJ_CHECK(vi.retrace_count() == 2u);
}

void test_exi_channel_select_and_ipl_rtc_sram_framing() {
    using namespace vj::runtime;

    ExiBus exi;
    VJ_CHECK(ExiBus::device_kind(0u, 1u) == ExiDeviceKind::MaskRomRtcSram);
    VJ_CHECK(ExiBus::device_kind(1u, 0u) == ExiDeviceKind::MemoryCardB);
    VJ_CHECK(ExiBus::device_kind(2u, 0u) == ExiDeviceKind::Ad16Debug);

    // Exclusive lock & device select on channel 0
    VJ_CHECK(exi.lock_channel(0u));
    VJ_CHECK(!exi.lock_channel(0u));
    VJ_CHECK(exi.select_device(0u, 1u, ExiClockFreq::Freq8MHz));
    VJ_CHECK(!exi.select_device(0u, 0u, ExiClockFreq::Freq8MHz)); // Already selected

    // RTC write & read via EXI immediate command framing
    VJ_CHECK(exi.imm_write(0u, kExiCmdWriteRtc, 4u));
    VJ_CHECK(exi.imm_write(0u, 0x12345678u, 4u));
    VJ_CHECK(exi.deselect_channel(0u));
    VJ_CHECK(exi.rtc_seconds() == 0x12345678u);

    uint32_t rtc_readback = 0u;
    VJ_CHECK(exi.select_device(0u, 1u, ExiClockFreq::Freq8MHz));
    VJ_CHECK(exi.imm_write(0u, kExiCmdReadRtc, 4u));
    VJ_CHECK(exi.imm_read(0u, 4u, rtc_readback));
    VJ_CHECK(rtc_readback == 0x12345678u);
    VJ_CHECK(exi.deselect_channel(0u));

    // SRAM write + checksum verification + DMA readback
    std::array<uint8_t, kExiSramSizeBytes> custom_sram{};
    custom_sram[0x04u] = 0x11u;
    custom_sram[0x05u] = 0x22u;
    custom_sram[0x11u] = 0xC4u; // Progressive (0x80) + EURGB60 (0x40) + Stereo (0x04)
    custom_sram[0x12u] = 0x02u; // German / custom language code
    ExiBus::update_sram_checksum(custom_sram);
    VJ_CHECK(ExiBus::verify_sram_checksum(custom_sram));

    uint32_t dma_cb_count = 0u;
    exi.set_dma_callback([&](const ExiDmaRecord& rec) {
        if (rec.succeeded) {
            ++dma_cb_count;
        }
    });

    VJ_CHECK(exi.select_device(0u, 1u, ExiClockFreq::Freq8MHz));
    VJ_CHECK(exi.imm_write(0u, kExiCmdWriteSramBase, 4u));
    VJ_CHECK(exi.dma_transfer(0u, ExiTransferDir::Write, custom_sram, 0x00010000u));
    VJ_CHECK(exi.deselect_channel(0u));
    VJ_CHECK(exi.sram_progressive_flag());
    VJ_CHECK(exi.sram_eurgb60_flag());
    VJ_CHECK(exi.sram_language() == 0x02u);

    std::array<uint8_t, kExiSramSizeBytes> read_sram{};
    VJ_CHECK(exi.select_device(0u, 1u, ExiClockFreq::Freq8MHz));
    VJ_CHECK(exi.imm_write(0u, kExiCmdReadSramBase, 4u));
    VJ_CHECK(exi.dma_transfer(0u, ExiTransferDir::Read, read_sram, 0x00020000u));
    VJ_CHECK(exi.deselect_channel(0u));
    VJ_CHECK(read_sram == custom_sram);
    VJ_CHECK(ExiBus::verify_sram_checksum(read_sram));

    // Corrupting a covered byte must invalidate SRAM checksum
    read_sram[0x05u] ^= 0x01u;
    VJ_CHECK(!ExiBus::verify_sram_checksum(read_sram));

    // Clean-room synthetic IPL font ROM DMA read
    const std::array<uint8_t, 16u> synth_font = {
        0x56u, 0x4Au, 0x46u, 0x4Eu, 0x01u, 0x02u, 0x03u, 0x04u,
        0xAAu, 0xBBu, 0xCCu, 0xDDu, 0x10u, 0x20u, 0x30u, 0x40u
    };
    exi.load_ipl_font_rom(synth_font);
    std::array<uint8_t, 8u> font_slice{};
    // Address offset 4 encoded in bits [29:6]: (4u << 6u) == 0x100u
    VJ_CHECK(exi.select_device(0u, 1u, ExiClockFreq::Freq16MHz));
    VJ_CHECK(exi.imm_write(0u, (4u << 6u), 4u));
    VJ_CHECK(exi.dma_transfer(0u, ExiTransferDir::Read, font_slice, 0x00030000u));
    VJ_CHECK(exi.deselect_channel(0u));
    VJ_CHECK(font_slice[0] == 0x01u && font_slice[4] == 0xAAu && font_slice[7] == 0xDDu);
    VJ_CHECK(dma_cb_count == 3u);
    VJ_CHECK(exi.total_dma_bytes() == 64u + 64u + 8u);
    VJ_CHECK(exi.unlock_channel(0u));
}

void test_si_4port_polling_and_origin_reset() {
    using namespace vj::runtime;

    SiController si;
    VJ_CHECK(si.connect_port(0u, SiDeviceType::StandardController));
    VJ_CHECK(si.connect_port(1u, SiDeviceType::WaveBird));
    VJ_CHECK(si.connect_port(2u, SiDeviceType::StandardController));
    VJ_CHECK(si.connect_port(3u, SiDeviceType::StandardController));
    VJ_CHECK(!si.connect_port(4u, SiDeviceType::StandardController));

    // Configure 2 polls per frame every 250 VI lines across all 4 ports
    SiPollConfig pcfg{};
    pcfg.x_lines          = 250u;
    pcfg.y_times          = 2u;
    pcfg.port_enable_mask = 0x0Fu;
    si.set_poll_config(pcfg);

    // Port 0 starts with slight resting drift (stick_x = 132, trigger_l = 10)
    SiPadInput resting{};
    resting.stick_x   = 132u;
    resting.stick_y   = 126u;
    resting.trigger_l = 10u;
    VJ_CHECK(si.set_port_input(0u, resting));

    // Initial poll before origin acknowledgement must set origin_dirty bit (0x2000) in word0
    const uint8_t polled_mask = si.poll_now();
    VJ_CHECK(polled_mask == 0x0Fu);
    const auto p0_before = si.port_state(0u);
    VJ_CHECK(p0_before.origin_dirty);
    VJ_CHECK(((p0_before.channel_word0 >> 16u) & kSiWord0OriginDirtyBit) != 0u);

    // Acknowledge and calibrate origin -> dirty bit clears and calibrated stick centers at 0
    VJ_CHECK(si.acknowledge_and_recalibrate_origin(0u));
    const auto p0_cal = si.port_state(0u);
    VJ_CHECK(!p0_cal.origin_dirty);
    VJ_CHECK(p0_cal.origin.calibrated);
    VJ_CHECK(p0_cal.calibrated.stick_x == 0);
    VJ_CHECK(p0_cal.calibrated.trigger_l == 0u);

    // Push stick +40 and trigger +50 relative to calibrated origin, press A (0x0100)
    SiPadInput active = resting;
    active.buttons    = 0x0100u;
    active.stick_x    = 172u;
    active.trigger_l  = 60u;
    VJ_CHECK(si.set_port_input(0u, active));

    // Drive SI via VI line cadence: 525 lines with x=250, y=2 -> exactly 2 polls
    const uint32_t polls = si.on_vi_lines_advanced(525u, true);
    VJ_CHECK(polls == 2u);
    const auto p0_after = si.port_state(0u);
    VJ_CHECK(p0_after.calibrated.buttons == 0x0100u);
    VJ_CHECK(p0_after.calibrated.stick_x == 40);
    VJ_CHECK(p0_after.calibrated.trigger_l == 50u);
    VJ_CHECK(p0_after.poll_count == 3u);

    // Origin reset flags dirty again and increments counter; disconnect clears port
    VJ_CHECK(si.reset_origin(0u));
    VJ_CHECK(si.port_state(0u).origin_dirty);
    VJ_CHECK(si.port_state(0u).origin_resets == 1u);
    VJ_CHECK(si.disconnect_port(3u));
    VJ_CHECK(si.poll_now() == 0x07u);
}

} // namespace

int main() {
    test_vi_ntsc_pal50_pal60_480p_timing();
    test_vi_retrace_callbacks_and_dtv_clamp();
    test_exi_channel_select_and_ipl_rtc_sram_framing();
    test_si_4port_polling_and_origin_reset();

    std::cout << "test_dolphin_vi_exi_si: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
