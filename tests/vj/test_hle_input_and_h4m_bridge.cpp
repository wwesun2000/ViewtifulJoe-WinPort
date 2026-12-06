#include "vj_dolphin_hle.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", name);
    }
}

void invoke_hook_at(vj::runtime::PpcInterpreter& interp, vj::runtime::PPCContext& ctx, vj::runtime::Memory& mem, uint32_t va) {
    ctx.pc = va;
    ctx.lr = vj::runtime::kGcRamBase + 0x00004000u;
    (void)interp.run_budget(ctx, mem, 1u);
}

void test_gxinit_not_intercepted_and_pad_bridge() {
    using namespace vj::runtime;

    IsoStreamReader iso;
    VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> mcp_pads{};
    VjDolphinHle hle(iso, audio, mcp_pads);

    PpcInterpreter interp;
    Memory mem;
    PPCContext ctx{};

    // Red-line verification: GXInit MUST NOT be intercepted by HLE!
    const uint32_t dummy_gxinit_va = kGcRamBase + 0x00010000u;
    check(!hle.register_sdk_hook(interp, "GXInit", dummy_gxinit_va),
          "GXInit is never intercepted by VjDolphinHle");

    // Register PADRead and PADControlMotor dynamically at test hook addresses
    const uint32_t pad_read_va  = kGcRamBase + 0x00010100u;
    const uint32_t pad_motor_va = kGcRamBase + 0x00010120u;
    check(hle.register_sdk_hook(interp, "PADRead", pad_read_va), "PADRead hook registers cleanly");
    check(hle.register_sdk_hook(interp, "PADControlMotor", pad_motor_va), "PADControlMotor hook registers cleanly");

    // Attach VjInputMapper + live XInput sample + MCP inject_pad override
    VjInputMapper mapper;
    hle.set_input_mapper(&mapper);

    XInputSample live_xinput{};
    live_xinput.connected    = true;
    live_xinput.buttons      = xinput_button::kA;
    live_xinput.left_trigger = 180u; // >= 170 latches digital L (VFX Slow)
    live_xinput.thumb_lx     = 32767;
    KeyboardSample live_kb{};
    hle.set_live_input_sample(0u, live_xinput, live_kb);

    // MCP inject_pad adds Start button on top of live XInput
    mcp_pads[0].buttons = gc_button::kStart;

    const uint32_t status_buf_va = kGcRamBase + 0x00020000u;
    ctx.r[3] = status_buf_va;
    invoke_hook_at(interp, ctx, mem, pad_read_va);

    std::array<uint8_t, 12u> raw_p0{};
    mem.read_bytes(status_buf_va, raw_p0.data(), raw_p0.size());
    const GcPadStatus p0 = VjInputMapper::deserialize_pad_status_be(raw_p0);
    check((p0.button & gc_button::kA) != 0u, "PADRead preserves live XInput A button");
    check((p0.button & gc_button::kL) != 0u && p0.trigger_left == 180u,
          "PADRead latches VFX Slow digital L at analog >= 170");
    check((p0.button & gc_button::kStart) != 0u, "PADRead merges MCP inject_pad Start button");
    check(p0.stick_x == 127 && p0.err == 0, "PADRead writes rescaled stick axis and err=0");

    // Test PADControlMotor callback & rumble decay
    uint32_t cb_count = 0u;
    PadMotorCommand cb_last_cmd = PadMotorCommand::Stop;
    XInputRumbleOutput cb_last_rumble{};
    hle.set_pad_motor_callback([&](uint32_t port, PadMotorCommand cmd, const XInputRumbleOutput& r) {
        if (port == 0u) {
            ++cb_count;
            cb_last_cmd    = cmd;
            cb_last_rumble = r;
        }
    });

    ctx.r[3] = 0u; // port 0
    ctx.r[4] = 1u; // PAD_MOTOR_RUMBLE
    invoke_hook_at(interp, ctx, mem, pad_motor_va);
    check(cb_count == 1u && cb_last_cmd == PadMotorCommand::Rumble && cb_last_rumble.left_motor_speed == 65535u,
          "PADControlMotor(0, 1) drives rumble callback to full motor speed");

    ctx.r[3] = 0u;
    ctx.r[4] = 0u; // PAD_MOTOR_STOP (decaying)
    invoke_hook_at(interp, ctx, mem, pad_motor_va);
    check(cb_count == 2u && cb_last_cmd == PadMotorCommand::Stop &&
          cb_last_rumble.left_motor_speed < 65535u && cb_last_rumble.left_motor_speed > 0u,
          "PADControlMotor(0, 0) steps smooth rumble decay envelope");

    ctx.r[3] = 0u;
    ctx.r[4] = 2u; // PAD_MOTOR_STOP_HARD
    invoke_hook_at(interp, ctx, mem, pad_motor_va);
    check(cb_count == 3u && cb_last_cmd == PadMotorCommand::StopHard && cb_last_rumble.left_motor_speed == 0u,
          "PADControlMotor(0, 2) brakes rumble immediately to zero");
}

void test_hvqm4_hle_bridge_and_43_frame_callback() {
    using namespace vj::runtime;

    IsoStreamReader iso;
    VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> mcp_pads{};
    VjDolphinHle hle(iso, audio, mcp_pads);

    PpcInterpreter interp;
    Memory mem;
    PPCContext ctx{};

    const uint32_t va_init  = kGcRamBase + 0x00010200u;
    const uint32_t va_buff  = kGcRamBase + 0x00010220u;
    const uint32_t va_ipic  = kGcRamBase + 0x00010240u;
    const uint32_t va_ppic  = kGcRamBase + 0x00010260u;
    const uint32_t va_close = kGcRamBase + 0x00010280u;

    check(hle.register_sdk_hook(interp, "HVQM4InitSeqObj", va_init), "HVQM4InitSeqObj registers");
    check(hle.register_sdk_hook(interp, "HVQM4BuffSize", va_buff), "HVQM4BuffSize registers");
    check(hle.register_sdk_hook(interp, "HVQM4DecodeIpic", va_ipic), "HVQM4DecodeIpic registers");
    check(hle.register_sdk_hook(interp, "HVQM4DecodePpic", va_ppic), "HVQM4DecodePpic registers");
    check(hle.register_sdk_hook(interp, "HVQM4CloseSeq", va_close), "HVQM4CloseSeq registers");

    uint32_t emitted_frames = 0u;
    uint32_t emitted_w = 0u;
    uint32_t emitted_h = 0u;
    bool     emitted_43 = false;
    hle.set_h4m_frame_callback([&](uint32_t w, uint32_t h, const std::vector<uint8_t>& rgba, bool as_43) {
        ++emitted_frames;
        emitted_w  = w;
        emitted_h  = h;
        emitted_43 = as_43 && (rgba.size() == static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    });

    // Write a mock HVQM4SeqObj header (width=320, height=240) into guest RAM
    const uint32_t seq_va = kGcRamBase + 0x00030000u;
    const uint32_t hdr_va = kGcRamBase + 0x00030100u;
    mem.write_u16(hdr_va + 0u, 320u);
    mem.write_u16(hdr_va + 2u, 240u);

    ctx.r[3] = seq_va;
    ctx.r[4] = hdr_va;
    invoke_hook_at(interp, ctx, mem, va_init);
    check(hle.h4m_bridge_stats().seq_active && hle.h4m_bridge_stats().init_calls == 1u,
          "HVQM4InitSeqObj activates H4M bridge state machine");

    ctx.r[3] = seq_va;
    invoke_hook_at(interp, ctx, mem, va_buff);
    check(ctx.r[3] >= 320u * 240u * 2u, "HVQM4BuffSize returns valid work buffer size");

    ctx.r[3] = seq_va;
    invoke_hook_at(interp, ctx, mem, va_ipic);
    ctx.r[3] = seq_va;
    invoke_hook_at(interp, ctx, mem, va_ppic);

    const H4mBridgeStats st = hle.h4m_bridge_stats();
    check(st.decode_ipic_calls == 1u && st.decode_ppic_calls == 1u && emitted_frames == 2u,
          "HVQM4DecodeIpic/Ppic drive H4M frame callback");
    check(emitted_w == 320u && emitted_h == 240u && emitted_43,
          "HVQM4 bridge emits RGBA8 frames flagged as display_as_43=true");

    ctx.r[3] = seq_va;
    invoke_hook_at(interp, ctx, mem, va_close);
    check(!hle.h4m_bridge_stats().seq_active && hle.h4m_bridge_stats().close_calls == 1u,
          "HVQM4CloseSeq cleanly deactivates H4M bridge state machine");
}

void test_retrace_xfb_fallback() {
    using namespace vj::runtime;
    IsoStreamReader iso;
    VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> pads{};
    VjDolphinHle hle(iso, audio, pads);
    PpcInterpreter interp;
    Memory mem;
    PPCContext ctx{};
    constexpr uint32_t entry = kGcRamBase + 0x10000u;
    check(hle.register_sdk_hook(interp, "VISetNextFrameBuffer", entry), "VISetNextFrameBuffer registered");
    ctx.r[3] = kGcRamBase + 0x20000u;
    mem.write_u32(ctx.r[3], 0xEB80EB80u); // two white YUY2 pixels
    invoke_hook_at(interp, ctx, mem, entry);
    check(hle.register_sdk_hook(interp, "VISetBlack", entry), "VISetBlack registered");
    ctx.r[3] = 0u;
    invoke_hook_at(interp, ctx, mem, entry);
    check(hle.register_sdk_hook(interp, "VIWaitForRetrace", entry), "VIWaitForRetrace registered");
    bool gx_presented = true;
    unsigned fields = 0;
    hle.set_gx_retrace_presenter([&](const ViState&) { return gx_presented; });
    hle.set_retrace_callback([&](const ViState&, const std::vector<uint8_t>& rgba, bool xfb_ready) {
        ++fields;
        check(xfb_ready == !gx_presented, "convert XFB only when GX did not supply the field");
        if (xfb_ready) check(!rgba.empty(), "fallback supplies RGBA pixels");
    });
    invoke_hook_at(interp, ctx, mem, entry);
    gx_presented = false;
    invoke_hook_at(interp, ctx, mem, entry);
    invoke_hook_at(interp, ctx, mem, entry);
    check(fields == 3, "all three VI callbacks delivered");
}

void test_ai_dma_movie_handoff() {
    using namespace vj::runtime;
    IsoStreamReader iso;
    Memory mem;
    VjAudioAx audio;
    std::array<vj::mcp::PadInjectState, 4> pads{};
    VjDolphinHle hle(iso, audio, pads);
    PpcInterpreter interp;
    PPCContext ctx{};
    const auto hook = [&](const char* name, uint32_t arg = 0, uint32_t len = 0) {
        constexpr uint32_t entry = kGcRamBase + 0x10000;
        check(hle.register_sdk_hook(interp, name, entry), name);
        ctx.r[3] = arg;
        ctx.r[4] = len;
        invoke_hook_at(interp, ctx, mem, entry);
        return ctx.r[3];
    };
    hook("AIInit");
    hook("AIInitDMA", 0x2000, 960);
    check(hook("AIGetDMAEnableFlag") == 0, "InitDMA alone does not start playback");
    hook("AXInit");
    check(hook("AIGetDMAEnableFlag") == 1, "AX output starts the DMA engine");
    for (uint32_t i = 0; i < 240; ++i) {
        mem.write_u32(kGcRamBase + 0x2000 + 4*i, 0x1234FEDCu);
        mem.write_u32(kGcRamBase + 0x3000 + 4*i, 0xFF000200u);
    }
    constexpr uint32_t guest_cb = kGcRamBase + 0x11000;
    unsigned callbacks = 0;
    interp.register_hook(guest_cb, [&](PPCContext& c, Memory&) {
        ++callbacks;
        audio.on_ai_init_dma(kGcRamBase + 0x3000, 960);
        c.pc = c.lr;
        return true;
    });
    hook("AIRegisterDMACallback", guest_cb);
    auto complete = [&] { hle.service_ai_interrupt(interp, ctx, mem, true); };
    std::array<int16_t, 320> pcm{};
    audio.mix_subframe(mem, pcm, complete);
    check(pcm[0] == 0x1234 && pcm[319] == -292 && callbacks == 0, "Physical BE stereo DMA at 32 kHz");
    check(hook("AIGetDMABytesLeft") == 320, "DMA byte countdown");
    ctx.msr = 0x8000;
    audio.mix_subframe(mem, pcm, complete);
    check(callbacks == 1 && pcm[158] == 0x1234 && pcm[160] == -256 && pcm[319] == 512,
          "Callback refills at block boundary inside one quantum");
    check(hook("AIGetDMAStartAddr") == 0x3000 && hook("AIGetDMALength") == 960,
          "Virtual refill is exposed as a physical descriptor");
    hook("AISetDSPSampleRate", 1);
    std::array<int16_t, 480> pcm48{};
    ctx.msr = 0;
    audio.mix_subframe_48khz(mem, pcm48, complete);
    check(hook("AIGetDSPSampleRate") == 1 && callbacks == 1 && pcm48[318] == -256 && pcm48[319] == 512 && pcm48[320] == 0 && pcm48.back() == 0 &&
          hook("AIGetDMABytesLeft") == 0, "48 kHz consumes 240 frames and defers masked interrupt");
    ctx.msr = 0x8000;
    hle.service_ai_interrupt(interp, ctx, mem, false);
    hle.service_ai_interrupt(interp, ctx, mem, false);
    check(callbacks == 2 && audio.stats().clipped_samples == 0, "Deliver latched completion once");
    hook("AIStopDMA");
    audio.mix_subframe_48khz(mem, pcm48, complete);
    check(pcm48.front() == 0 && hook("AIGetDMABytesLeft") == 0, "Stopped DMA is silent");
    hook("AISetDSPSampleRate", 0);
    hook("AIStartDMA");
    audio.mix_subframe(mem, pcm, complete);
    check(audio.output_sample_rate() == 32000 && pcm[0] == 0, "Restart requires a fresh descriptor");
    hook("AIInitDMA", 0x2000, 640);
    audio.mix_subframe(mem, pcm);
    check(pcm.front() == 0x1234 && pcm.back() == -292, "Fresh descriptor resumes playback");
    audio.mix_subframe(mem, pcm);
    check(std::all_of(pcm.begin(), pcm.end(), [](auto s) { return s == 0; }), "No callback cannot replay PCM");
    hook("AIInitDMA", 0x3000, 960);
    audio.mix_subframe(mem, pcm);
    hook("AIRegisterDMACallback", 0);
    audio.mix_subframe(mem, pcm);
    check(pcm.front() == 0 && hook("AIGetDMABytesLeft") == 0, "Removing callback discards residual movie PCM");
}

} // namespace

int main() {
    test_retrace_xfb_fallback();
    test_ai_dma_movie_handoff();
    test_gxinit_not_intercepted_and_pad_bridge();
    test_hvqm4_hle_bridge_and_43_frame_callback();

    std::printf("[test_hle_input_and_h4m_bridge] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
