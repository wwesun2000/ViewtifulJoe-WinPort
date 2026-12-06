#include "vj_dsp_voice_mixer.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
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

constexpr double kTwoPi = 6.28318530717958647692;

std::vector<float> make_sine_pcm(size_t count, double freq_hz, uint32_t sr) {
    std::vector<float> pcm(count);
    for (size_t i = 0u; i < count; ++i) {
        pcm[i] = static_cast<float>(std::sin(kTwoPi * freq_hz * static_cast<double>(i) / static_cast<double>(sr)));
    }
    return pcm;
}

double measure_freq_hz(const std::vector<vj::runtime::DspMixerFrame>& buf, uint32_t sr) {
    uint32_t crossings = 0u;
    const size_t start = 128u;
    const size_t end   = buf.size() - 64u;
    for (size_t i = start; i + 1u < end; ++i) {
        if (buf[i].left <= 0.0f && buf[i + 1u].left > 0.0f) {
            ++crossings;
        }
    }
    return static_cast<double>(crossings) / (static_cast<double>(end - start) / static_cast<double>(sr));
}

void test_slow_05x_and_mach_125x_pitch_shift_and_itd_pan() {
    using namespace vj::runtime;

    VjDspVoiceMixer mixer(32000u);
    DspVoiceDesc vd{};
    vd.pcm_mono           = make_sine_pcm(4096u, 800.0, 32000u);
    vd.sample_rate_hz     = 32000u;
    vd.looped             = true;
    vd.adsr.attack_ms     = 0.0f;
    vd.adsr.decay_ms      = 0.0f;
    vd.adsr.sustain_level = 1.0f;
    vd.pan                = 0.0f;

    const uint64_t h = mixer.trigger_voice(vd);
    VJ_CHECK(h != 0u);

    std::vector<DspMixerFrame> out(3200u); // 100 ms @ 32 kHz

    // 1) Normal mode: 800 Hz
    mixer.set_vfx_time_scale(VfxTimeScaleMode::Normal);
    mixer.mix_frames(out);
    VJ_CHECK(std::abs(measure_freq_hz(out, 32000u) - 800.0) < 20.0);

    // 2) VFX Slow mode (0.5x): 400 Hz
    mixer.set_vfx_time_scale(VfxTimeScaleMode::Slow);
    mixer.mix_frames(out);
    VJ_CHECK(std::abs(mixer.voice_snapshot(h).effective_pitch - 0.5f) < 1e-4f);
    VJ_CHECK(std::abs(measure_freq_hz(out, 32000u) - 400.0) < 20.0);

    // 3) VFX Mach Speed mode (1.25x): 1000 Hz
    mixer.set_vfx_time_scale(VfxTimeScaleMode::MachSpeed);
    mixer.mix_frames(out);
    VJ_CHECK(std::abs(mixer.voice_snapshot(h).effective_pitch - 1.25f) < 1e-4f);
    VJ_CHECK(std::abs(measure_freq_hz(out, 32000u) - 1000.0) < 20.0);

    // 4) Hard-right pan (+1.0) + ITD produces strong right channel and silent left channel
    mixer.reset();
    vd.pan = 1.0f;
    const uint64_t hp = mixer.trigger_voice(vd);
    VJ_CHECK(hp != 0u);
    std::vector<DspMixerFrame> pan_buf(256u);
    mixer.mix_frames(pan_buf);
    float energy_l = 0.0f;
    float energy_r = 0.0f;
    for (const auto& f : pan_buf) {
        energy_l += f.left * f.left;
        energy_r += f.right * f.right;
    }
    VJ_CHECK(energy_r > 10.0f && energy_l < 1e-5f);
}

void test_64_voice_stress_adsr_and_priority_stealing() {
    using namespace vj::runtime;

    VjDspVoiceMixer mixer(32000u);
    DspVoiceDesc base{};
    base.pcm_mono           = make_sine_pcm(512u, 440.0, 32000u);
    base.looped             = true;
    base.gain               = 0.02f;
    base.adsr.attack_ms     = 2.0f;
    base.adsr.decay_ms      = 5.0f;
    base.adsr.sustain_level = 0.6f;
    base.adsr.release_ms    = 5.0f;

    // Fill all 64 __AXVPB voices (first voice has lowest priority 4, remaining 63 have priority 10)
    uint64_t low_handle = 0u;
    for (size_t i = 0u; i < kMaxDspVoices; ++i) {
        DspVoiceDesc d = base;
        d.priority     = (i == 0u) ? 4u : 10u;
        const uint64_t h = mixer.trigger_voice(d);
        VJ_CHECK(h != 0u);
        if (i == 0u) {
            low_handle = h;
        }
    }
    VJ_CHECK(mixer.stats().active_voices == kMaxDspVoices);
    VJ_CHECK(mixer.stats().stolen_voices == 0u);

    // Voice with lower priority (2) than all 64 active voices must be rejected
    DspVoiceDesc too_low = base;
    too_low.priority     = 2u;
    VJ_CHECK(mixer.trigger_voice(too_low) == 0u);
    VJ_CHECK(mixer.stats().rejected_voices == 1u);

    // High-priority boss SFX (25) must steal the priority-4 voice cleanly
    DspVoiceDesc boss_sfx = base;
    boss_sfx.priority     = 25u;
    const uint64_t boss_h = mixer.trigger_voice(boss_sfx);
    VJ_CHECK(boss_h != 0u);
    VJ_CHECK(mixer.stats().stolen_voices == 1u);
    VJ_CHECK(!mixer.voice_snapshot(low_handle).active);
    VJ_CHECK(mixer.voice_snapshot(boss_h).active);

    // Mix 512 frames across all 64 simultaneous voices (16 ms) -> ADSR reaches Sustain
    std::vector<DspMixerFrame> mix_buf(512u);
    mixer.mix_frames(mix_buf);
    VJ_CHECK(mixer.voice_snapshot(boss_h).phase == AdsrPhase::Sustain);

    // Release boss voice and advance 512 frames -> cleanly decays to Idle and deactivates
    VJ_CHECK(mixer.release_voice(boss_h));
    mixer.mix_frames(mix_buf);
    VJ_CHECK(!mixer.voice_snapshot(boss_h).active);
    VJ_CHECK(mixer.stats().active_voices == kMaxDspVoices - 1u);
}

} // namespace

int main() {
    test_slow_05x_and_mach_125x_pitch_shift_and_itd_pan();
    test_64_voice_stress_adsr_and_priority_stealing();

    std::cout << "test_dsp_voice_mixer: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
