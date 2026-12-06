// ============================================================================
// Viewtiful Joe WinPort — Headless Unit Tests for VjAudioPipeline
// ============================================================================

#include "runtime/vj_audio_pipeline.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check_impl(bool condition, const char* expr, int line) {
    if (!condition) {
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
        ++g_failures;
    }
}

#define VJ_CHECK(expr) check_impl((expr), #expr, __LINE__)

using vj::runtime::AudioPipelineConfig;
using vj::runtime::AudioPipelineStats;
using vj::runtime::AudioPumpResult;
using vj::runtime::AudioSinkMode;
using vj::runtime::DspVoiceDesc;
using vj::runtime::DspVoiceSnapshot;
using vj::runtime::VfxTimeScaleMode;
using vj::runtime::VjAudioPipeline;

std::vector<float> make_sine_pcm(uint32_t sample_rate_hz, float freq_hz, size_t frames, float amp) {
    std::vector<float> pcm(frames, 0.0f);
    constexpr double kTwoPi = 6.28318530717958647692;
    for (size_t i = 0u; i < frames; ++i) {
        const double t = static_cast<double>(i) / static_cast<double>(sample_rate_hz);
        pcm[i] = amp * static_cast<float>(std::sin(kTwoPi * static_cast<double>(freq_hz) * t));
    }
    return pcm;
}

AudioPipelineConfig make_headless_config() {
    AudioPipelineConfig cfg{};
    cfg.dsp_rate_hz = 32000u;
    cfg.output_rate_hz = 48000u;
    cfg.dsp_subframe_frames = 160u;
    cfg.wasapi.requested_mode = AudioSinkMode::HeadlessNullSink;
    cfg.wasapi.allow_headless_fallback = true;
    cfg.wasapi.ring_capacity_frames = 8192u;
    cfg.enable_aux_b = true;
    cfg.enable_limiter = true;
    return cfg;
}

void test_end_to_end_audio_pump_32k_to_48k() {
    VjAudioPipeline pipeline(make_headless_config());
    std::string err;
    VJ_CHECK(pipeline.start(err));
    VJ_CHECK(err.empty());

    DspVoiceDesc voice{};
    voice.pcm_mono = make_sine_pcm(32000u, 440.0f, 3200u, 0.6f);
    voice.sample_rate_hz = 32000u;
    voice.gain = 0.8f;
    voice.looped = true;
    voice.loop_start = 0u;
    voice.loop_end = 3200u;
    voice.adsr.attack_ms = 0.5f;
    voice.adsr.sustain_level = 1.0f;

    const uint64_t handle = pipeline.trigger_voice(voice);
    VJ_CHECK(handle != 0ull);

    size_t total_resampled = 0u;
    size_t total_submitted = 0u;
    for (int i = 0; i < 10; ++i) {
        const AudioPumpResult r = pipeline.pump_one_subframe();
        VJ_CHECK(r.dsp_frames_mixed == 160u);
        VJ_CHECK(r.resampled_frames > 0u);
        VJ_CHECK(r.frames_submitted == r.resampled_frames);
        VJ_CHECK(r.frames_dropped == 0u);
        VJ_CHECK(r.peak_abs_output <= 1.0001f);
        total_resampled += r.resampled_frames;
        total_submitted += r.frames_submitted;
    }

    // 10 * 160 = 1600 frames @ 32 kHz -> ~2400 frames @ 48 kHz
    VJ_CHECK(total_resampled >= 2200u && total_resampled <= 2600u);
    VJ_CHECK(total_submitted == total_resampled);

    std::vector<float> pulled(total_submitted * 2u, 0.0f);
    const size_t popped = pipeline.pull_rendered_block(pulled);
    VJ_CHECK(popped == total_submitted);

    float max_sample = 0.0f;
    for (float s : pulled) {
        const float a = std::fabs(s);
        if (a > max_sample) {
            max_sample = a;
        }
    }
    VJ_CHECK(max_sample > 0.05f);
    VJ_CHECK(max_sample <= 1.0001f);

    const AudioPipelineStats st = pipeline.stats();
    VJ_CHECK(st.total_pumps == 10ull);
    VJ_CHECK(st.total_dsp_frames == 1600ull);
    VJ_CHECK(st.total_output_frames_submitted == total_submitted);
}

void test_vfx_pitch_modulation_slow_and_mach() {
    VjAudioPipeline pipeline(make_headless_config());
    std::string err;
    VJ_CHECK(pipeline.start(err));

    DspVoiceDesc normal_v{};
    normal_v.pcm_mono = make_sine_pcm(32000u, 330.0f, 3200u, 0.5f);
    normal_v.looped = true;
    normal_v.loop_end = 3200u;
    normal_v.exempt_from_vfx = false;

    DspVoiceDesc exempt_v = normal_v;
    exempt_v.exempt_from_vfx = true;

    const uint64_t h_norm = pipeline.trigger_voice(normal_v);
    const uint64_t h_exmp = pipeline.trigger_voice(exempt_v);
    VJ_CHECK(h_norm != 0ull && h_exmp != 0ull);

    // Normal mode = 1.0x
    pipeline.set_vfx_time_scale(VfxTimeScaleMode::Normal);
    VJ_CHECK(std::fabs(pipeline.current_vfx_pitch_scale() - 1.0f) < 0.001f);
    const AudioPumpResult r_norm = pipeline.pump_one_subframe();
    VJ_CHECK(std::fabs(r_norm.vfx_pitch_scale - 1.0f) < 0.001f);
    const DspVoiceSnapshot s_norm_1 = pipeline.mixer().voice_snapshot(h_norm);
    VJ_CHECK(std::fabs(s_norm_1.effective_pitch - 1.0f) < 0.02f);

    // Slow VFX mode = 0.5x
    pipeline.set_vfx_time_scale(VfxTimeScaleMode::Slow);
    VJ_CHECK(std::fabs(pipeline.current_vfx_pitch_scale() - 0.5f) < 0.001f);
    const AudioPumpResult r_slow = pipeline.pump_one_subframe();
    VJ_CHECK(std::fabs(r_slow.vfx_pitch_scale - 0.5f) < 0.001f);
    const DspVoiceSnapshot s_norm_slow = pipeline.mixer().voice_snapshot(h_norm);
    const DspVoiceSnapshot s_exmp_slow = pipeline.mixer().voice_snapshot(h_exmp);
    VJ_CHECK(std::fabs(s_norm_slow.effective_pitch - 0.5f) < 0.02f);
    VJ_CHECK(std::fabs(s_exmp_slow.effective_pitch - 1.0f) < 0.02f);

    // Mach Speed VFX mode = 1.25x
    pipeline.set_vfx_time_scale(VfxTimeScaleMode::MachSpeed);
    VJ_CHECK(std::fabs(pipeline.current_vfx_pitch_scale() - 1.25f) < 0.001f);
    const AudioPumpResult r_mach = pipeline.pump_one_subframe();
    VJ_CHECK(std::fabs(r_mach.vfx_pitch_scale - 1.25f) < 0.001f);
    const DspVoiceSnapshot s_norm_mach = pipeline.mixer().voice_snapshot(h_norm);
    const DspVoiceSnapshot s_exmp_mach = pipeline.mixer().voice_snapshot(h_exmp);
    VJ_CHECK(std::fabs(s_norm_mach.effective_pitch - 1.25f) < 0.02f);
    VJ_CHECK(std::fabs(s_exmp_mach.effective_pitch - 1.0f) < 0.02f);
}

void test_soft_limiter_and_mute_and_reset() {
    VjAudioPipeline pipeline(make_headless_config());
    std::string err;
    VJ_CHECK(pipeline.start(err));

    DspVoiceDesc hot{};
    hot.pcm_mono = make_sine_pcm(32000u, 220.0f, 1600u, 0.95f);
    hot.gain = 2.0f;
    hot.looped = true;
    hot.loop_end = 1600u;
    hot.adsr.attack_ms = 0.0f;
    hot.adsr.sustain_level = 1.0f;

    (void)pipeline.trigger_voice(hot);
    (void)pipeline.trigger_voice(hot);
    (void)pipeline.trigger_voice(hot);

    const AudioPumpResult r = pipeline.pump_dsp_frames(320u);
    VJ_CHECK(r.resampled_frames > 0u);
    VJ_CHECK(r.peak_abs_output <= 1.0001f);

    // Mute test: pulling buffered frames while muted returns silence
    pipeline.set_muted(true);
    std::vector<float> muted_out(r.frames_submitted * 2u, 1.0f);
    const size_t pulled = pipeline.pull_rendered_block(muted_out);
    VJ_CHECK(pulled == r.frames_submitted);
    float muted_peak = 0.0f;
    for (float v : muted_out) {
        const float a = std::fabs(v);
        if (a > muted_peak) {
            muted_peak = a;
        }
    }
    VJ_CHECK(muted_peak == 0.0f);

    // Reset clears voices and counters
    pipeline.reset();
    const AudioPipelineStats st = pipeline.stats();
    VJ_CHECK(st.total_pumps == 0ull);
    VJ_CHECK(st.total_dsp_frames == 0ull);
    VJ_CHECK(st.mixer.active_voices == 0u);
}

} // namespace

int main() {
    test_end_to_end_audio_pump_32k_to_48k();
    test_vfx_pitch_modulation_slow_and_mach();
    test_soft_limiter_and_mute_and_reset();

    if (g_failures != 0) {
        std::cerr << "test_audio_pipeline FAILED with " << g_failures << " failure(s).\n";
        return EXIT_FAILURE;
    }

    std::cout << "test_audio_pipeline PASSED (all 3 test suites).\n";
    return EXIT_SUCCESS;
}
