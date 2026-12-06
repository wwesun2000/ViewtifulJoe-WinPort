#include "runtime/vj_prod_audio_vfx_wasapi_bridge.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

std::vector<int16_t> make_sine_pcm16(size_t samples, float freq_hz, float sample_rate_hz, float amp = 0.5f) {
    std::vector<int16_t> out(samples);
    constexpr float kTwoPi = 6.28318530717958647692f;
    for (size_t i = 0u; i < samples; ++i) {
        const float s = amp * std::sin(kTwoPi * freq_hz * static_cast<float>(i) / sample_rate_hz);
        out[i] = static_cast<int16_t>(s * 32767.0f);
    }
    return out;
}

std::vector<uint8_t> make_synthetic_gc_adpcm(size_t frame_count) {
    std::vector<uint8_t> bytes(frame_count * 8u, 0u);
    for (size_t f = 0u; f < frame_count; ++f) {
        bytes[f * 8u] = 0x03u; // predictor 0, scale shift 3
        for (size_t b = 1u; b < 8u; ++b) {
            bytes[f * 8u + b] = static_cast<uint8_t>((b % 2u == 0u) ? 0x35u : 0xCAu);
        }
    }
    return bytes;
}

} // namespace

int main() {
    using namespace vj::runtime;

    // 1. Lifecycle start / stop / config validation
    ProdAudioBridgeConfig cfg{};
    cfg.sink_mode           = AudioSinkMode::HeadlessNullSink;
    cfg.mix_matrix          = ProdAudioMixMatrix::DolbyProLogicII;
    cfg.ring_capacity_frames = 4096u;
    cfg.master_volume       = 1.0f;
    VjProdAudioVfxWasapiBridge bridge(cfg);

    std::string err;
    VJ_CHECK(!bridge.is_running());
    VJ_CHECK(bridge.start(err));
    VJ_CHECK(err.empty());
    VJ_CHECK(bridge.is_running());
    VJ_CHECK(bridge.ring_capacity_frames() >= 4096u);

    // 2. 64-voice AX bank & voice stealing on 65th voice
    const auto sine_440 = make_sine_pcm16(640u, 440.0f, 32000.0f, 0.25f);
    uint64_t first_handle = 0ull;
    for (uint32_t i = 0u; i < kProdAudioMaxVoices; ++i) {
        ProdAudioVoiceDesc vd{};
        vd.priority     = 10u + (i % 5u);
        vd.loop_enabled = true;
        vd.gain_left    = 0.04f;
        vd.gain_right   = 0.04f;
        bool stole      = false;
        const uint64_t h = bridge.trigger_pcm16_voice(vd, sine_440, &stole);
        if (i == 0u) {
            first_handle = h;
        }
        VJ_CHECK(h != 0ull);
        if (i < kProdAudioMaxVoices) {
            VJ_CHECK(!stole);
        }
    }
    VJ_CHECK(bridge.active_voice_count() == kProdAudioMaxVoices);

    {
        ProdAudioVoiceDesc hi_prio{};
        hi_prio.priority     = 100u;
        hi_prio.loop_enabled = true;
        hi_prio.gain_left    = 0.05f;
        hi_prio.gain_right   = 0.05f;
        bool stole           = false;
        const uint64_t h65 = bridge.trigger_pcm16_voice(hi_prio, sine_440, &stole);
        VJ_CHECK(h65 != 0ull);
        VJ_CHECK(stole);
        VJ_CHECK(bridge.active_voice_count() == kProdAudioMaxVoices);
        VJ_CHECK(bridge.stats().total_voice_steals == 1ull);
    }

    // Release and stop voice controls
    VJ_CHECK(!bridge.stop_voice(first_handle)); // first_handle was priority 10 oldest -> stolen!
    bridge.reset();
    VJ_CHECK(bridge.active_voice_count() == 0u);

    // 3. GC DSP-ADPCM voice decode + DPLII stereo matrix asymmetry check
    {
        ProdAudioVoiceDesc adpcm_vd{};
        adpcm_vd.format        = ProdAudioVoiceFormat::GcDspAdpcm;
        adpcm_vd.loop_enabled  = true;
        adpcm_vd.gain_left     = 0.35f;
        adpcm_vd.gain_right    = 0.35f;
        adpcm_vd.center_send   = 0.20f;
        adpcm_vd.surround_send = 0.50f;
        adpcm_vd.adpcm_coefs   = { 1536, -512, 1024, -256, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
        const auto adpcm_bytes = make_synthetic_gc_adpcm(32u);
        const uint64_t ah      = bridge.trigger_adpcm_voice(adpcm_vd, adpcm_bytes);
        VJ_CHECK(ah != 0ull);
        VJ_CHECK(bridge.stats().total_adpcm_frames_decoded == 32ull);

        const auto rep = bridge.pump_subframe(kProdAudioVfxNone, 16.667f);
        VJ_CHECK(rep.frames_32k_mixed == kProdAudioSubframe32k);
        VJ_CHECK(rep.frames_48k_produced >= 230u && rep.frames_48k_produced <= 250u);
        VJ_CHECK(rep.peak_abs_sample > 0.0f);
        VJ_CHECK(rep.peak_abs_sample <= cfg.limiter_ceiling + 1e-4f);
        VJ_CHECK(rep.sanitized_non_finite == 0u);

        // Verify DPLII creates L/R difference from surround channel
        std::vector<float> block(rep.frames_48k_produced * 2u, 0.0f);
        const size_t popped = bridge.consume_wasapi_block(block);
        VJ_CHECK(popped == rep.frames_48k_produced);
        float diff_energy = 0.0f;
        for (size_t i = 0u; i < popped; ++i) {
            diff_energy += std::fabs(block[i * 2u] - block[i * 2u + 1u]);
        }
        VJ_CHECK(diff_energy > 0.01f);
        VJ_CHECK(bridge.release_voice(ah));
    }

    // 4. Normal -> Slow -> Mach -> Normal seamless pitch dilation transitions & underrun-free ring pacing
    bridge.reset();
    {
        ProdAudioVoiceDesc tone_vd{};
        tone_vd.loop_enabled    = true;
        tone_vd.gain_left       = 0.45f;
        tone_vd.gain_right      = 0.45f;
        tone_vd.aux_reverb_send = 0.30f;
        const uint64_t th       = bridge.trigger_pcm16_voice(tone_vd, sine_440);
        VJ_CHECK(th != 0ull);

        // Pre-fill jitter buffer (~15 ms = 3 subframes of 5 ms)
        for (int p = 0; p < 3; ++p) {
            const auto pre = bridge.pump_subframe(kProdAudioVfxNone, 16.667f);
            VJ_CHECK(pre.frames_pushed == pre.frames_48k_produced);
        }
        VJ_CHECK(bridge.ring_buffered_frames() >= 700u);

        // Drive 12 Normal + 12 Slow + 12 Mach + 12 Normal subframes, draining 240 frames (5 ms) each step
        const std::array<uint32_t, 4> phases = {
            kProdAudioVfxNone,
            kProdAudioVfxSlow,
            kProdAudioVfxMach,
            kProdAudioVfxNone
        };
        float pitch_after_slow = 1.0f;
        float pitch_after_mach = 1.0f;
        float pitch_after_norm = 0.0f;
        float worst_step_delta = 0.0f;
        std::vector<int16_t> pcm_out(kProdAudioSubframe48k * 2u, 0);

        for (size_t ph = 0u; ph < phases.size(); ++ph) {
            for (int step = 0; step < 12; ++step) {
                const auto rep = bridge.pump_subframe(phases[ph], 16.667f);
                if (step == 0 && ph > 0u) {
                    VJ_CHECK(rep.latency_decision.vfx_guard_active);
                }
                if (rep.max_step_delta > worst_step_delta) {
                    worst_step_delta = rep.max_step_delta;
                }
                uint32_t san = 0u;
                uint32_t clp = 0u;
                const size_t got = bridge.consume_wasapi_pcm16(pcm_out, &san, &clp);
                VJ_CHECK(got == kProdAudioSubframe48k);
                VJ_CHECK(san == 0u);
                if (ph == 1u && step == 11) { pitch_after_slow = rep.smoothed_pitch_ratio; }
                if (ph == 2u && step == 11) { pitch_after_mach = rep.smoothed_pitch_ratio; }
                if (ph == 3u && step == 11) { pitch_after_norm = rep.smoothed_pitch_ratio; }
            }
        }

        VJ_CHECK(pitch_after_slow < 0.65f);
        VJ_CHECK(pitch_after_mach > 1.35f);
        VJ_CHECK(std::fabs(pitch_after_norm - 1.0f) < 0.08f);
        VJ_CHECK(worst_step_delta < 0.45f);
        VJ_CHECK(bridge.stats().total_underrun_events == 0ull);
        VJ_CHECK(bridge.stats().total_overrun_frames == 0ull);
    }

    // 5. NaN / Inf sanitization & mute / Mono matrix checks
    {
        std::array<float, 6> bad_in = {
            std::numeric_limits<float>::quiet_NaN(),
            std::numeric_limits<float>::infinity(),
            -std::numeric_limits<float>::infinity(),
            2.5f,
            -2.5f,
            0.5f
        };
        std::array<int16_t, 6> out_i16{};
        uint32_t san = 0u;
        uint32_t clp = 0u;
        VjProdAudioVfxWasapiBridge::float_to_pcm16(bad_in, out_i16, &san, &clp);
        VJ_CHECK(san == 3u);
        VJ_CHECK(clp == 2u);
        VJ_CHECK(out_i16[0] == 0 && out_i16[1] == 0 && out_i16[2] == 0);
        VJ_CHECK(out_i16[3] == 32767 && out_i16[4] == -32767);

        bridge.set_muted(true);
        std::vector<float> muted_blk(64u, 1.0f);
        (void)bridge.consume_wasapi_block(muted_blk);
        float max_muted = 0.0f;
        for (float v : muted_blk) {
            max_muted = (std::max)(max_muted, std::fabs(v));
        }
        VJ_CHECK(max_muted == 0.0f);
        bridge.set_muted(false);
        bridge.stop();
        VJ_CHECK(!bridge.is_running());
    }

    std::cout << "test_prod_audio_vfx_wasapi_bridge: " << g_assertions
              << " assertions, " << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
