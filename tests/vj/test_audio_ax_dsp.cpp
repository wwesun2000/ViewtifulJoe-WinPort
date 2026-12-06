#include "vj_audio_ax.hpp"
#include "vj_capcom_audio_bank.hpp"

#include <array>
#include <cmath>
#include <cstdint>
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

void put_be16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
    buf[off + 0u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
}

void put_be32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    buf[off + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    buf[off + 2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    buf[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
}

void write_axpbaddr(
    vj::runtime::Memory& mem,
    uint32_t vaddr,
    uint16_t loop_flag,
    vj::runtime::AxVoiceFormat fmt,
    uint32_t loop_addr,
    uint32_t end_addr,
    uint32_t cur_addr
) {
    mem.write_u16(vaddr + 0u, loop_flag);
    mem.write_u16(vaddr + 2u, static_cast<uint16_t>(fmt));
    mem.write_u16(vaddr + 4u, static_cast<uint16_t>(loop_addr >> 16));
    mem.write_u16(vaddr + 6u, static_cast<uint16_t>(loop_addr & 0xFFFFu));
    mem.write_u16(vaddr + 8u, static_cast<uint16_t>(end_addr >> 16));
    mem.write_u16(vaddr + 10u, static_cast<uint16_t>(end_addr & 0xFFFFu));
    mem.write_u16(vaddr + 12u, static_cast<uint16_t>(cur_addr >> 16));
    mem.write_u16(vaddr + 14u, static_cast<uint16_t>(cur_addr & 0xFFFFu));
}

void write_axpbadpcm(
    vj::runtime::Memory& mem,
    uint32_t vaddr,
    const std::array<int16_t, 16>& coefs,
    uint16_t pred_scale,
    int16_t yn1,
    int16_t yn2
) {
    for (uint32_t i = 0u; i < 16u; ++i) {
        mem.write_u16(vaddr + i * 2u, static_cast<uint16_t>(coefs[i]));
    }
    mem.write_u16(vaddr + 32u, 0u);
    mem.write_u16(vaddr + 34u, pred_scale);
    mem.write_u16(vaddr + 36u, static_cast<uint16_t>(yn1));
    mem.write_u16(vaddr + 38u, static_cast<uint16_t>(yn2));
}

void write_axpbadpcm_loop(
    vj::runtime::Memory& mem,
    uint32_t vaddr,
    uint16_t loop_pred_scale,
    int16_t loop_yn1,
    int16_t loop_yn2
) {
    mem.write_u16(vaddr + 0u, loop_pred_scale);
    mem.write_u16(vaddr + 2u, static_cast<uint16_t>(loop_yn1));
    mem.write_u16(vaddr + 4u, static_cast<uint16_t>(loop_yn2));
}

void test_adpcm_loop_start_zero_click_continuity() {
    using namespace vj::runtime;

    Memory mem;
    VjAudioAx ax;
    ax.set_headless(true);
    ax.on_ax_init();
    ax.on_ar_init();

    uint8_t* aram = mem.raw_aram();
    std::fill(aram, aram + 64u, static_cast<uint8_t>(0u));
    aram[0] = 0x00u;
    aram[8] = 0x00u;

    constexpr uint32_t kVpb = (kGcRamBase + 0x10000u);
    constexpr uint32_t kAddrStruct = (kGcRamBase + 0x10100u);
    constexpr uint32_t kAdpcmStruct = (kGcRamBase + 0x10200u);
    constexpr uint32_t kLoopStruct = (kGcRamBase + 0x10300u);

    std::array<int16_t, 16> coefs{};
    coefs[0] = 2048;
    coefs[1] = 0;

    ax.acquire_voice(16u, kVpb);
    write_axpbaddr(mem, kAddrStruct, 1u, AxVoiceFormat::Adpcm, 0u, 31u, 0u);
    write_axpbadpcm(mem, kAdpcmStruct, coefs, 0x00u, 8000, 8000);
    write_axpbadpcm_loop(mem, kLoopStruct, 0x00u, 8000, 8000);

    ax.set_voice_addr(kVpb, mem, kAddrStruct);
    ax.set_voice_adpcm(kVpb, mem, kAdpcmStruct);
    ax.set_voice_adpcm_loop(kVpb, mem, kLoopStruct);
    ax.set_voice_gain(kVpb, 1.0f, 1.0f);
    ax.set_voice_state(kVpb, 1u);

    std::array<int16_t, kAxSubframeSamples * 2u> pcm{};
    ax.mix_subframe(mem, pcm);

    int max_delta = 0;
    for (uint32_t s = 1u; s < kAxSubframeSamples; ++s) {
        const int diff = std::abs(static_cast<int>(pcm[s * 2u]) - static_cast<int>(pcm[(s - 1u) * 2u]));
        if (diff > max_delta) max_delta = diff;
    }
    const AudioDiagStats st1 = ax.stats();
    check(st1.adpcm_loop_wraps >= 4ull, "ADPCM voice wrapped multiple times within 160-sample subframe");
    check(pcm[0] == 8000 && max_delta == 0, "Configured ADPCM loop_start wraps with zero click discontinuity");

    ax.reset();
    ax.on_ax_init();
    ax.acquire_voice(16u, kVpb);
    ax.set_voice_addr(kVpb, mem, kAddrStruct);
    ax.set_voice_adpcm(kVpb, mem, kAdpcmStruct);
    ax.set_voice_gain(kVpb, 1.0f, 1.0f);
    ax.set_voice_state(kVpb, 1u);

    ax.mix_subframe(mem, pcm);
    int max_delta_fallback = 0;
    for (uint32_t s = 1u; s < kAxSubframeSamples; ++s) {
        const int diff = std::abs(static_cast<int>(pcm[s * 2u]) - static_cast<int>(pcm[(s - 1u) * 2u]));
        if (diff > max_delta_fallback) max_delta_fallback = diff;
    }
    check(pcm[0] == 8000 && max_delta_fallback == 0,
          "Fallback ADPCM loop without explicit loop struct preserves continuous yn1/yn2 without click");
}

void test_vfx_slow_and_mach_speed_src_ratio() {
    using namespace vj::runtime;

    Memory mem;
    uint8_t* aram = mem.raw_aram();
    constexpr uint32_t kNumSamples = 100u;
    for (uint32_t i = 0u; i < kNumSamples; ++i) {
        const int16_t val = 10000;
        aram[i * 2u + 0u] = static_cast<uint8_t>((static_cast<uint16_t>(val) >> 8) & 0xFFu);
        aram[i * 2u + 1u] = static_cast<uint8_t>(static_cast<uint16_t>(val) & 0xFFu);
    }

    auto measure_nonzero_duration = [&](float src_ratio) -> uint32_t {
        VjAudioAx ax;
        ax.set_headless(true);
        ax.on_ax_init();
        constexpr uint32_t kVpb = (kGcRamBase + 0x20000u);
        constexpr uint32_t kAddrStruct = (kGcRamBase + 0x20100u);

        ax.acquire_voice(16u, kVpb);
        write_axpbaddr(mem, kAddrStruct, 0u, AxVoiceFormat::Pcm16, 0u, kNumSamples - 1u, 0u);
        ax.set_voice_addr(kVpb, mem, kAddrStruct);
        ax.set_voice_gain(kVpb, 1.0f, 1.0f);
        ax.set_voice_src_ratio(kVpb, src_ratio);
        ax.set_voice_state(kVpb, 1u);

        uint32_t nonzero_frames = 0u;
        std::array<int16_t, kAxSubframeSamples * 2u> pcm{};
        for (int sub = 0; sub < 3; ++sub) {
            ax.mix_subframe(mem, pcm);
            for (uint32_t s = 0u; s < kAxSubframeSamples; ++s) {
                if (pcm[s * 2u] > 100) ++nonzero_frames;
            }
        }
        return nonzero_frames;
    };

    const uint32_t dur_1x   = measure_nonzero_duration(1.0f);
    const uint32_t dur_slow = measure_nonzero_duration(0.5f);
    const uint32_t dur_mach = measure_nonzero_duration(2.0f);

    check(dur_1x >= 98u && dur_1x <= 102u, "Normal 1.0x src_ratio plays ~100 frames");
    check(dur_slow >= 196u && dur_slow <= 204u, "VFX Slow 0.5x src_ratio stretches playback to ~200 frames");
    check(dur_mach >= 48u && dur_mach <= 52u, "VFX Mach Speed 2.0x src_ratio compresses playback to ~50 frames");
}

void test_32khz_to_48khz_phase_continuity() {
    using namespace vj::runtime;

    Memory mem;
    uint8_t* aram = mem.raw_aram();
    constexpr uint32_t kSamples = 1024u;
    constexpr double kTwoPi = 6.28318530717958647692;
    for (uint32_t i = 0u; i < kSamples; ++i) {
        const double phase = kTwoPi * 400.0 * static_cast<double>(i) / 32000.0;
        const int16_t val = static_cast<int16_t>(std::lround(std::sin(phase) * 20000.0));
        aram[i * 2u + 0u] = static_cast<uint8_t>((static_cast<uint16_t>(val) >> 8) & 0xFFu);
        aram[i * 2u + 1u] = static_cast<uint8_t>(static_cast<uint16_t>(val) & 0xFFu);
    }

    VjAudioAx ax;
    ax.set_headless(true);
    ax.set_output_sample_rate(kAxOutputSampleRate48kHz);
    ax.on_ax_init();

    constexpr uint32_t kVpb = (kGcRamBase + 0x30000u);
    constexpr uint32_t kAddrStruct = (kGcRamBase + 0x30100u);
    ax.acquire_voice(16u, kVpb);
    write_axpbaddr(mem, kAddrStruct, 1u, AxVoiceFormat::Pcm16, 0u, kSamples - 1u, 0u);
    ax.set_voice_addr(kVpb, mem, kAddrStruct);
    ax.set_voice_gain(kVpb, 1.0f, 1.0f);
    ax.set_voice_state(kVpb, 1u);

    std::array<int16_t, kAxSubframeSamples48k * 2u> sub0{};
    std::array<int16_t, kAxSubframeSamples48k * 2u> sub1{};
    ax.mix_subframe_48khz(mem, sub0);
    ax.mix_subframe_48khz(mem, sub1);

    const int boundary_jump = std::abs(
        static_cast<int>(sub1[0]) - static_cast<int>(sub0[(kAxSubframeSamples48k - 1u) * 2u])
    );
    int max_internal_jump = 0;
    for (uint32_t k = 1u; k < kAxSubframeSamples48k; ++k) {
        const int d = std::abs(static_cast<int>(sub1[k * 2u]) - static_cast<int>(sub1[(k - 1u) * 2u]));
        if (d > max_internal_jump) max_internal_jump = d;
    }

    check(ax.stats().output_sample_rate_hz == 48000u, "Output sample rate switches to 48000 Hz");
    check(boundary_jump <= 1200, "32kHz->48kHz resampler maintains phase continuity across subframe boundary");
    check(max_internal_jump <= 1200, "32kHz->48kHz resampler output sine wave has smooth slope");
}

void test_64_voice_mixing_and_clipping_clamp() {
    using namespace vj::runtime;

    Memory mem;
    uint8_t* aram = mem.raw_aram();
    for (uint32_t i = 0u; i < 256u; ++i) {
        const int16_t pos = 16000;
        const int16_t neg = -16000;
        aram[i * 2u + 0u] = static_cast<uint8_t>((static_cast<uint16_t>(pos) >> 8) & 0xFFu);
        aram[i * 2u + 1u] = static_cast<uint8_t>(static_cast<uint16_t>(pos) & 0xFFu);
        aram[2048u + i * 2u + 0u] = static_cast<uint8_t>((static_cast<uint16_t>(neg) >> 8) & 0xFFu);
        aram[2048u + i * 2u + 1u] = static_cast<uint8_t>(static_cast<uint16_t>(neg) & 0xFFu);
    }

    VjAudioAx ax;
    ax.set_headless(true);
    ax.on_ax_init();

    for (uint32_t i = 0u; i < kAxMaxVoices; ++i) {
        const uint32_t vpb = (kGcRamBase + 0x40000u) + i * 0x40u;
        const uint32_t addr = (kGcRamBase + 0x50000u) + i * 0x20u;
        check(ax.acquire_voice(16u, vpb) == vpb, "acquire_voice succeeds for voice slot");
        write_axpbaddr(mem, addr, 1u, AxVoiceFormat::Pcm16, 0u, 255u, 0u);
        ax.set_voice_addr(vpb, mem, addr);
        ax.set_voice_gain(vpb, 1.0f, 1.0f);
        ax.set_voice_state(vpb, 1u);
    }
    check(ax.acquire_voice(16u, (kGcRamBase + 0x4F000u)) == 0u, "65th voice allocation returns 0 cleanly");

    std::array<int16_t, kAxSubframeSamples * 2u> pcm_pos{};
    ax.mix_subframe(mem, pcm_pos);
    const AudioDiagStats st = ax.stats();
    check(st.allocated_voices == 64u && st.active_voices == 64u, "All 64 voices active in diagnostics");
    check(pcm_pos[0] == 32767 && pcm_pos[1] == 32767 && pcm_pos[kAxSubframeSamples * 2u - 1u] == 32767,
          "64-voice positive overload clamps cleanly to +32767 without int16 wrap");

    for (uint32_t i = 0u; i < kAxMaxVoices; ++i) {
        const uint32_t vpb = (kGcRamBase + 0x40000u) + i * 0x40u;
        const uint32_t addr = (kGcRamBase + 0x50000u) + i * 0x20u;
        write_axpbaddr(mem, addr, 1u, AxVoiceFormat::Pcm16, 1024u, 1279u, 1024u);
        ax.set_voice_addr(vpb, mem, addr);
    }
    std::array<int16_t, kAxSubframeSamples * 2u> pcm_neg{};
    ax.mix_subframe(mem, pcm_neg);
    check(pcm_neg[0] == -32768 && pcm_neg[1] == -32768,
          "64-voice negative overload clamps cleanly to -32768 without int16 wrap");

    ax.record_ring_watermark(4u);
    ax.record_ring_watermark(2u);
    ax.record_ring_watermark(0u);
    ax.record_ring_watermark(6u);
    const AudioDiagStats wst = ax.stats();
    check(wst.ring_low_watermark == 0u && wst.ring_high_watermark == 6u && wst.ring_underrun_count == 1ull,
          "WinMM ring watermark tracks low/high watermarks and underrun count");
}

void test_aux_a_delay_49920_ring_and_bypass() {
    using namespace vj::runtime;

    check(kAxAuxADelayBufferBytes == 49920u, "AUX A delay ring buffer size matches 49920 bytes (0xC300)");
    check(kAxAuxADelayStereoFrames == 12480u, "AUX A delay stereo frame capacity is 12480 frames (390 ms @ 32 kHz)");

    Memory mem;
    uint8_t* aram = mem.raw_aram();
    // 160-sample (1 subframe = 5 ms) PCM16 burst at amplitude 12000
    for (uint32_t i = 0u; i < kAxSubframeSamples; ++i) {
        const int16_t val = 12000;
        aram[i * 2u + 0u] = static_cast<uint8_t>((static_cast<uint16_t>(val) >> 8) & 0xFFu);
        aram[i * 2u + 1u] = static_cast<uint8_t>(static_cast<uint16_t>(val) & 0xFFu);
    }

    VjAudioAx ax;
    ax.set_headless(true);
    ax.on_ax_init();
    check(!ax.stats().aux_a_delay_enabled, "AUX A delay is safely bypassed by default");

    // Configure 10 ms left (2 subframes), 15 ms right (3 subframes), feedback clamped safely
    AxAuxDelayConfig cfg{};
    cfg.enabled        = true;
    cfg.delay_ms_left  = 10u;
    cfg.delay_ms_right = 15u;
    cfg.feedback_left  = 0.45f;
    cfg.feedback_right = 0.45f;
    cfg.wet_mix        = 0.50f;
    cfg.send_gain      = 0.80f;
    cfg.damping        = 0.25f;
    ax.configure_aux_a_delay(cfg);

    constexpr uint32_t kVpb  = (kGcRamBase + 0x60000u);
    constexpr uint32_t kAddr = (kGcRamBase + 0x60100u);
    ax.acquire_voice(16u, kVpb);
    write_axpbaddr(mem, kAddr, 0u, AxVoiceFormat::Pcm16, 0u, kAxSubframeSamples - 1u, 0u);
    ax.set_voice_addr(kVpb, mem, kAddr);
    ax.set_voice_gain(kVpb, 1.0f, 1.0f);
    ax.set_voice_aux_a_send(kVpb, 1.0f);
    ax.set_voice_state(kVpb, 1u);

    std::array<int16_t, kAxSubframeSamples * 2u> sub{};
    // Subframe 0: dry burst (t = 0..5 ms)
    ax.mix_subframe(mem, sub);
    check(sub[0] == 12000 && sub[1] == 12000, "AUX A subframe 0 emits clean dry burst");

    // Subframe 1: silence before either tap arrives (t = 5..10 ms)
    ax.mix_subframe(mem, sub);
    check(sub[0] == 0 && sub[1] == 0, "AUX A subframe 1 silent prior to 10ms/15ms delay taps");

    // Subframe 2: Left 10 ms echo arrives, Right still silent (t = 10..15 ms)
    ax.mix_subframe(mem, sub);
    const int16_t echo1_l = sub[0];
    check(echo1_l > 1000 && sub[1] == 0, "AUX A left 10ms echo arrives on subframe 2 while right waits");

    // Subframe 3: Right 15 ms echo arrives (t = 15..20 ms)
    ax.mix_subframe(mem, sub);
    const int16_t echo1_r = sub[1];
    check(echo1_r > 1000, "AUX A right 15ms echo arrives on subframe 3");

    // Subframe 4: Left second feedback echo (20 ms) decays cleanly relative to first echo
    ax.mix_subframe(mem, sub);
    const int16_t echo2_l = sub[0];
    check(echo2_l > 0 && echo2_l < echo1_l, "AUX A feedback echo decays monotonically without oscillation");

    const AudioDiagStats st = ax.stats();
    check(st.aux_a_delay_enabled, "AudioDiagStats reports aux_a_delay_enabled=true");
    check(st.aux_a_buffer_bytes == 49920u, "AudioDiagStats reports exact 49920-byte AUX A buffer");
    check(st.aux_a_processed_frames == 5ull * kAxSubframeSamples, "AudioDiagStats tracks AUX A processed frames");

    // Clamp extreme feedback/delay inputs cleanly (no runaway / zero wraparound)
    AxAuxDelayConfig extreme{};
    extreme.enabled        = true;
    extreme.delay_ms_left  = 9999u; // clamped to 390 ms
    extreme.delay_ms_right = 0u;    // clamped to 1 ms
    extreme.feedback_left  = 5.0f;  // clamped to 0.90
    extreme.feedback_right = -1.0f; // clamped to 0.00
    ax.configure_aux_a_delay(extreme);
    const AxAuxDelayConfig sanitized = ax.aux_a_delay_config();
    check(sanitized.delay_ms_left == 390u && sanitized.delay_ms_right == 1u,
          "AUX A delay ms clamps to [1, 390] ms within 49920-byte ring");
    check(std::fabs(sanitized.feedback_left - 0.90f) < 1e-5f && sanitized.feedback_right == 0.0f,
          "AUX A feedback clamps to safe [0.0, 0.90] range");

    // Bypass & clear verification
    ax.set_aux_a_bypass(true);
    ax.mix_subframe(mem, sub);
    check(!ax.stats().aux_a_delay_enabled && sub[0] == 0 && sub[1] == 0,
          "AUX A bypass immediately mutes wet tail cleanly");
    ax.clear_aux_a_delay();
    ax.set_aux_a_bypass(false);
    ax.mix_subframe(mem, sub);
    check(sub[0] == 0 && sub[1] == 0, "clear_aux_a_delay zeroes ring buffer with zero residual tail");
}

void test_bkr_sbb_and_blk_bank_parsing() {
    using namespace vj::audio;

    // 1. Build a synthetic 2-entry /bgm/stage00.bkr stereo looped bank + paired .sbb stream
    std::vector<uint8_t> bkr(0x10u + 8u + 2u * 0x80u, 0u);
    put_be32(bkr, 0x00u, 2u);    // entry_count
    put_be32(bkr, 0x04u, 0x10u); // table_base
    put_be32(bkr, 0x08u, static_cast<uint32_t>(bkr.size() - 0x10u));
    put_be32(bkr, 0x10u, 8u);           // entry 0 rel offset -> 0x18
    put_be32(bkr, 0x14u, 8u + 0x80u);   // entry 1 rel offset -> 0x98

    auto fill_bkr_entry = [&](size_t off, uint32_t stream_bytes, uint32_t samples, uint32_t loop_s, uint32_t loop_e) {
        put_be32(bkr, off + 0x00u, 5u);            // stereo looped
        put_be32(bkr, off + 0x04u, stream_bytes);
        put_be32(bkr, off + 0x08u, samples);
        put_be32(bkr, off + 0x0Cu, 32000u);        // 32 kHz
        put_be32(bkr, off + 0x10u, 2u);            // stereo
        put_be32(bkr, off + 0x14u, loop_s);
        put_be32(bkr, off + 0x18u, loop_e);
        put_be16(bkr, off + 0x20u, 2048u);         // coef_left[0]
        put_be16(bkr, off + 0x40u, 1024u);         // coef_right[0]
        put_be16(bkr, off + 0x60u, 0x0012u);       // init_ps_left
        put_be16(bkr, off + 0x62u, 0x0014u);       // init_ps_right
    };
    fill_bkr_entry(0x18u, 64u, 56u, 14u, 55u);
    fill_bkr_entry(0x98u, 32u, 28u, 0u, 27u);

    const auto parsed = parse_bkr_bank(bkr);
    check(parsed.has_value(), "Valid 2-entry /bgm/stage00.bkr parses cleanly");
    if (parsed.has_value()) {
        check(parsed->entries.size() == 2u, "BKR bank returns both stream entries");
        check(parsed->entries[0].is_looped() && parsed->entries[0].channels == 2u && parsed->entries[0].sample_rate_hz == 32000u,
              "BKR entry 0 metadata matches 32 kHz stereo looped stream");
        check(parsed->entries[0].coef_left[0] == 2048 && parsed->entries[0].coef_right[0] == 1024,
              "BKR entry 0 left/right DSP-ADPCM coefficients decoded accurately");
        check(bkr_entry_expected_adpcm_bytes(parsed->entries[0]) == 64ull,
              "bkr_entry_expected_adpcm_bytes computes exact 64B for 56 stereo samples");

        // Valid paired .sbb stream (96 bytes = 12 frames with legal header 0x12)
        std::vector<uint8_t> sbb(96u, 0x12u);
        check(validate_bkr_sbb_pair(*parsed, sbb), "Valid BKR + SBB pair passes cross-validation");

        // Corrupted .sbb header (scale nibble 0x0F > 12) must fail
        std::vector<uint8_t> bad_sbb = sbb;
        bad_sbb[8u] = 0x0Fu;
        check(!validate_bkr_sbb_pair(*parsed, bad_sbb), "Corrupted SBB frame header rejected");

        // Truncated .sbb smaller than combined BKR stream_bytes must fail
        std::vector<uint8_t> short_sbb(64u, 0x12u);
        check(!validate_bkr_sbb_pair(*parsed, short_sbb), "Truncated SBB stream rejected by pair validator");
    }

    // 2. Malformed BKR boundary rejections
    {
        auto bad_ch = bkr;
        put_be32(bad_ch, 0x18u + 0x10u, 3u); // invalid channels=3
        check(!parse_bkr_bank(bad_ch).has_value(), "BKR with channels=3 rejected");

        auto bad_sr = bkr;
        put_be32(bad_sr, 0x18u + 0x0Cu, 0u); // invalid sample_rate=0
        check(!parse_bkr_bank(bad_sr).has_value(), "BKR with sample_rate=0 rejected");

        auto bad_loop = bkr;
        put_be32(bad_loop, 0x18u + 0x14u, 50u);
        put_be32(bad_loop, 0x18u + 0x18u, 10u); // loop_start > loop_end
        check(!parse_bkr_bank(bad_loop).has_value(), "BKR with loop_start > loop_end rejected");

        auto bad_tbl = bkr;
        put_be32(bad_tbl, 0x04u, 0xFFFFFFF0u); // table_base overflow
        check(!parse_bkr_bank(bad_tbl).has_value(), "BKR with overflowing table_base rejected");
    }

    // 3. BLK SE bank valid + out-of-bounds coef_index rejection
    std::vector<uint8_t> blk(0x10u + 0x20u + 16u + kBlkCoefEntryStride, 0u);
    put_be32(blk, 0x00u, 1u);
    put_be32(blk, 0x04u, 0x10u);
    put_be32(blk, 0x08u, static_cast<uint32_t>(blk.size() - 0x10u));
    put_be32(blk, 0x10u + 0x00u, 1u);
    put_be32(blk, 0x10u + 0x10u, 0x20u);
    put_be32(blk, 0x10u + 0x14u, 0x30u);
    put_be32(blk, 0x30u + 0x00u, 32000u);
    put_be32(blk, 0x30u + 0x04u, 2u);
    put_be32(blk, 0x30u + 0x08u, 14u);
    put_be16(blk, 0x30u + 0x0Cu, 0u);
    check(parse_blk_bank(blk).has_value(), "Valid BLK SE bank parses cleanly");

    auto bad_blk = blk;
    put_be16(bad_blk, 0x30u + 0x0Cu, 99u); // out-of-bounds coef_index
    check(!parse_blk_bank(bad_blk).has_value(), "BLK with out-of-bounds coef_index rejected");
}

} // namespace

int main() {
    test_adpcm_loop_start_zero_click_continuity();
    test_vfx_slow_and_mach_speed_src_ratio();
    test_32khz_to_48khz_phase_continuity();
    test_64_voice_mixing_and_clipping_clamp();
    test_aux_a_delay_49920_ring_and_bypass();
    test_bkr_sbb_and_blk_bank_parsing();

    std::printf("[test_audio_ax_dsp] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
