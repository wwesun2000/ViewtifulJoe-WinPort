#include "vj_audio_vfx_sync.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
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
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::runtime;

    AudioPipelineConfig pcfg{};
    pcfg.wasapi.requested_mode          = AudioSinkMode::HeadlessNullSink;
    pcfg.wasapi.allow_headless_fallback = true;
    VjAudioPipeline pipeline(pcfg);
    std::string err{};
    VJ_CHECK(pipeline.start(err));

    // Trigger a synthetic sine voice so pipeline emits non-zero audio
    DspVoiceDesc voice{};
    voice.pcm_mono.resize(640u);
    for (size_t i = 0u; i < voice.pcm_mono.size(); ++i) {
        voice.pcm_mono[i] = 0.5f * std::sin(static_cast<float>(i) * 0.1f);
    }
    voice.looped = true;
    voice.loop_start = 0u;
    voice.loop_end = 640u;
    VJ_CHECK(pipeline.trigger_voice(voice) != 0ull);

    AudioVfxSyncConfig scfg{};
    scfg.pitch_ramp_subframes = 6u;
    scfg.mute_ramp_subframes  = 2u;
    VjAudioVfxSync sync(pipeline, scfg);

    // 1. Target pitch ratio mapping
    VJ_CHECK(std::fabs(sync.target_pitch_for_vfx_mask(kAudioVfxBitNone) - 1.00f) < 0.001f);
    VJ_CHECK(std::fabs(sync.target_pitch_for_vfx_mask(kAudioVfxBitSlow) - 0.65f) < 0.001f);
    VJ_CHECK(std::fabs(sync.target_pitch_for_vfx_mask(kAudioVfxBitMach) - 1.38f) < 0.001f);
    VJ_CHECK(std::fabs(sync.target_pitch_for_vfx_mask(kAudioVfxBitBurnOut) - 0.78f) < 0.001f);

    // 2. Smooth exponential ramp from Normal (1.0) -> Slow (0.65) without abrupt single-step jump
    std::vector<float> block(480u, 0.0f);
    const AudioVfxStepReport s0 = sync.step_subframe(kAudioVfxBitSlow, block);
    VJ_CHECK(s0.current_pitch_ratio < 1.0f);
    VJ_CHECK(s0.current_pitch_ratio > 0.65f);
    VJ_CHECK(s0.applied_vfx_mode == VfxTimeScaleMode::Slow);

    float prev_pitch = s0.current_pitch_ratio;
    for (int i = 0; i < 16; ++i) {
        const AudioVfxStepReport r = sync.step_subframe(kAudioVfxBitSlow, block);
        VJ_CHECK(r.current_pitch_ratio <= prev_pitch + 0.0001f);
        prev_pitch = r.current_pitch_ratio;
        for (const float v : block) {
            VJ_CHECK(std::isfinite(v));
        }
    }
    VJ_CHECK(std::fabs(sync.current_pitch_ratio() - 0.65f) < 0.01f);

    // 3. Smooth ramp Slow (0.65) -> Mach Speed (1.38)
    const AudioVfxStepReport m0 = sync.step_subframe(kAudioVfxBitMach, block);
    VJ_CHECK(m0.current_pitch_ratio > 0.65f);
    VJ_CHECK(m0.current_pitch_ratio < 1.38f);
    for (int i = 0; i < 20; ++i) {
        (void)sync.step_subframe(kAudioVfxBitMach, block);
    }
    VJ_CHECK(std::fabs(sync.current_pitch_ratio() - 1.38f) < 0.01f);

    // 4. Mute / Unmute smooth gain ramp
    sync.set_muted(true);
    VJ_CHECK(sync.is_muted());
    for (int i = 0; i < 8; ++i) {
        (void)sync.step_subframe(kAudioVfxBitNone, block);
    }
    VJ_CHECK(sync.current_gain() < 0.01f);

    sync.set_muted(false);
    VJ_CHECK(!sync.is_muted());
    for (int i = 0; i < 8; ++i) {
        (void)sync.step_subframe(kAudioVfxBitNone, block);
    }
    VJ_CHECK(sync.current_gain() > 0.99f);

    // 5. int16 saturation & NaN/Inf safety
    VJ_CHECK(VjAudioVfxSync::float_to_i16_clamped(0.0f) == 0);
    VJ_CHECK(VjAudioVfxSync::float_to_i16_clamped(1.5f) == 32767);
    VJ_CHECK(VjAudioVfxSync::float_to_i16_clamped(-1.5f) == -32767);
    VJ_CHECK(VjAudioVfxSync::float_to_i16_clamped(std::numeric_limits<float>::quiet_NaN()) == 0);
    VJ_CHECK(VjAudioVfxSync::float_to_i16_clamped(std::numeric_limits<float>::infinity()) == 0);

    const std::vector<float> test_f = {-2.0f, 0.0f, 2.0f, std::numeric_limits<float>::quiet_NaN()};
    std::vector<int16_t> test_i16(4u, int16_t{0});
    VjAudioVfxSync::convert_to_i16_interleaved(test_f, test_i16);
    VJ_CHECK(test_i16[0] == -32767);
    VJ_CHECK(test_i16[1] == 0);
    VJ_CHECK(test_i16[2] == 32767);
    VJ_CHECK(test_i16[3] == 0);

    const AudioVfxSyncDiagnostics diag = sync.diagnostics();
    VJ_CHECK(diag.total_subframes_stepped > 40ull);
    VJ_CHECK(diag.total_sanitized_nan_inf == 0ull);

    pipeline.stop();
    std::cout << "test_audio_vfx_sync: passed=" << g_passed << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
