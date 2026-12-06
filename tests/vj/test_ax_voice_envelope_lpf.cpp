#include "runtime/vj_ax_voice_envelope_lpf.hpp"

#include <cmath>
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
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

float rms(const std::vector<float>& b) {
    double acc = 0.0;
    for (float x : b) acc += static_cast<double>(x) * static_cast<double>(x);
    return static_cast<float>(std::sqrt(acc / static_cast<double>(b.size())));
}

void test_adsr_envelope_and_pitch_resampling() {
    using namespace vj::runtime;
    VjAxVoiceEnvelopeLpf eng(8u, 32000u);
    CHECK(eng.sample_rate() == 32000u);

    std::vector<float> dc(2000u, 1.0f);
    AxEnvVoiceConfig cfg{};
    cfg.priority = 10u;
    cfg.loop = true;
    cfg.adsr = {10.0f, 10.0f, 0.5f, 10.0f}; // 320 samples per stage at 32 kHz

    const uint64_t h = eng.acquire_voice(cfg, dc);
    CHECK(h != 0ull);
    CHECK(eng.find_voice(h) != nullptr);
    CHECK(eng.find_voice(h)->stage == AxEnvStage::Attack);

    // Render 320 samples (Attack ramps 0 -> 1)
    std::vector<float> out(320u, 0.0f);
    eng.render_mix(out);
    CHECK(out.front() < 0.05f);
    CHECK(out.back() > 0.95f);
    CHECK(eng.find_voice(h)->stage == AxEnvStage::Decay);

    // Render 400 samples (Decay settles to Sustain=0.5)
    std::vector<float> out2(400u, 0.0f);
    eng.render_mix(out2);
    CHECK(eng.find_voice(h)->stage == AxEnvStage::Sustain);
    CHECK(std::fabs(out2.back() - 0.5f) < 1e-4f);

    // Trigger release -> decays to 0 and deactivates voice
    CHECK(eng.trigger_release(h));
    CHECK(eng.find_voice(h)->stage == AxEnvStage::Release);
    std::vector<float> out3(400u, 0.0f);
    eng.render_mix(out3);
    CHECK(out3.back() == 0.0f);
    CHECK(eng.find_voice(h) == nullptr);
    CHECK(eng.stats().active_voices == 0u);

    // Slow-motion fractional pitch (0.5x) stretches a 4-sample ramp cleanly
    std::vector<float> ramp = {0.0f, 1.0f, 2.0f, 3.0f};
    AxEnvVoiceConfig pcfg{};
    pcfg.pitch_ratio = 0.5f;
    pcfg.adsr = {0.0f, 0.0f, 1.0f, 1.0f};
    const uint64_t hp = eng.acquire_voice(pcfg, ramp);
    std::vector<float> pout(6u, 0.0f);
    eng.render_mix(pout);
    CHECK(std::fabs(pout[0] - 0.0f) < 1e-4f);
    CHECK(std::fabs(pout[1] - 0.5f) < 1e-4f);
    CHECK(std::fabs(pout[2] - 1.0f) < 1e-4f);
    CHECK(std::fabs(pout[3] - 1.5f) < 1e-4f);
    CHECK(eng.stop_voice(hp));
}

void test_slow_vfx_lpf_attenuation() {
    using namespace vj::runtime;
    VjAxVoiceEnvelopeLpf eng(4u, 32000u);

    // Generate high-frequency 8 kHz sine wave (Nyquist/2 at 32 kHz)
    std::vector<float> hf(1024u, 0.0f);
    for (size_t i = 0u; i < hf.size(); ++i) {
        hf[i] = std::sin(6.2831853f * 8000.0f * static_cast<float>(i) / 32000.0f);
    }

    AxEnvVoiceConfig cfg{};
    cfg.adsr = {0.0f, 0.0f, 1.0f, 1.0f};
    cfg.lpf_enabled = false;
    const uint64_t h1 = eng.acquire_voice(cfg, hf);
    std::vector<float> bright(1024u, 0.0f);
    eng.render_mix(bright);
    const float rms_bright = rms(bright);
    (void)eng.stop_voice(h1);

    // Same signal with Slow-VFX muffled LPF at 600 Hz must be heavily attenuated
    cfg.lpf_enabled = true;
    cfg.lpf_cutoff_hz = 600.0f;
    const uint64_t h2 = eng.acquire_voice(cfg, hf);
    CHECK(h2 != 0ull);
    std::vector<float> muffled(1024u, 0.0f);
    eng.render_mix(muffled);
    const float rms_muffled = rms(muffled);

    CHECK(rms_bright > 0.6f);
    CHECK(rms_muffled < rms_bright * 0.25f);
    CHECK(VjAxVoiceEnvelopeLpf::compute_lpf_alpha(600.0f, 32000u) <
          VjAxVoiceEnvelopeLpf::compute_lpf_alpha(8000.0f, 32000u));
}

void test_priority_voice_stealing() {
    using namespace vj::runtime;
    VjAxVoiceEnvelopeLpf eng(3u, 32000u);
    std::vector<float> tone(256u, 0.5f);

    AxEnvVoiceConfig c_high{}; c_high.priority = 20u; c_high.loop = true;
    AxEnvVoiceConfig c_low{};  c_low.priority = 5u;   c_low.loop = true;
    AxEnvVoiceConfig c_mid{};  c_mid.priority = 12u;  c_mid.loop = true;

    const uint64_t h_high = eng.acquire_voice(c_high, tone);
    const uint64_t h_low  = eng.acquire_voice(c_low, tone);
    const uint64_t h_mid  = eng.acquire_voice(c_mid, tone);
    CHECK(eng.stats().active_voices == 3u);

    // Acquiring a priority-15 voice must steal h_low (prio 5)
    AxEnvVoiceConfig c_new{}; c_new.priority = 15u; c_new.loop = true;
    bool stole = false;
    const uint64_t h_new = eng.acquire_voice(c_new, tone, &stole);
    CHECK(h_new != 0ull && stole);
    CHECK(eng.find_voice(h_low) == nullptr);
    CHECK(eng.find_voice(h_high) != nullptr);
    CHECK(eng.find_voice(h_mid) != nullptr);
    CHECK(eng.stats().voices_stolen == 1ull);

    // Acquiring a priority-1 voice when all slots are >= 12 must be rejected
    AxEnvVoiceConfig c_tiny{}; c_tiny.priority = 1u;
    bool stole2 = true;
    const uint64_t h_rej = eng.acquire_voice(c_tiny, tone, &stole2);
    CHECK(h_rej == 0ull && !stole2);
    CHECK(eng.stats().acquire_rejected == 1ull);
}

} // namespace

int main() {
    test_adsr_envelope_and_pitch_resampling();
    test_slow_vfx_lpf_attenuation();
    test_priority_voice_stealing();

    std::cout << "VjAxVoiceEnvelopeLpf tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
