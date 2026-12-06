#include "runtime/vj_ax_aux_reverb_dsp.hpp"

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

float rms_energy(const std::vector<float>& buf) {
    double sum = 0.0;
    for (float v : buf) {
        sum += static_cast<double>(v) * static_cast<double>(v);
    }
    return static_cast<float>(std::sqrt(sum / static_cast<double>(buf.size())));
}

void test_impulse_decay_and_reset_silence() {
    using namespace vj::runtime;
    VjAxAuxReverbDsp dsp(32000u);
    CHECK(dsp.sample_rate() == 32000u);

    AxAuxReverbParams p{};
    p.mode = AxAuxEffectMode::ReverbStd;
    p.delay_ms_left = 10.0f;  // 320 samples
    p.delay_ms_right = 12.0f; // 384 samples
    p.feedback = 0.6f;
    p.damping = 0.2f;
    p.wet_mix = 0.8f;
    p.dry_mix = 0.2f;
    dsp.configure_bus(AxAuxBusId::AuxA, p);

    // Send impulse block (512 samples)
    std::vector<float> l(512u, 0.0f);
    std::vector<float> r(512u, 0.0f);
    l[0] = 0.9f;
    r[0] = 0.9f;
    dsp.process_bus(AxAuxBusId::AuxA, l, r);

    // Dry impulse at sample 0 + first echo around sample 320
    CHECK(std::fabs(l[0]) > 0.1f);
    CHECK(std::fabs(l[320]) > 0.1f);
    CHECK(std::fabs(r[384]) > 0.1f);

    // Subsequent silence blocks must show monotonic energy decay
    std::vector<float> tail1_l(512u, 0.0f), tail1_r(512u, 0.0f);
    dsp.process_bus(AxAuxBusId::AuxA, tail1_l, tail1_r);
    const float e1 = rms_energy(tail1_l);
    CHECK(e1 > 1e-4f);

    std::vector<float> tail2_l(512u, 0.0f), tail2_r(512u, 0.0f);
    dsp.process_bus(AxAuxBusId::AuxA, tail2_l, tail2_r);
    const float e2 = rms_energy(tail2_l);
    CHECK(e2 < e1);

    // Advance several more blocks and verify decay toward silence
    float e_last = e2;
    for (int k = 0; k < 20; ++k) {
        std::vector<float> zl(512u, 0.0f), zr(512u, 0.0f);
        dsp.process_bus(AxAuxBusId::AuxA, zl, zr);
        e_last = rms_energy(zl);
    }
    CHECK(e_last < e1 * 0.05f);

    // Reset clears all state to exact silence immediately
    dsp.reset();
    std::vector<float> post_l(256u, 0.0f), post_r(256u, 0.0f);
    dsp.process_bus(AxAuxBusId::AuxA, post_l, post_r);
    CHECK(rms_energy(post_l) == 0.0f);
    CHECK(rms_energy(post_r) == 0.0f);
    CHECK(dsp.bus_stats(AxAuxBusId::AuxA).peak_output_abs == 0.0f);
}

void test_soft_clipping_wet_dry_chorus_and_callback() {
    using namespace vj::runtime;
    VjAxAuxReverbDsp dsp(48000u);
    CHECK(dsp.sample_rate() == 48000u);

    // Soft-clipping guarantees strict [-1.0, 1.0] output even on extreme overdrive
    CHECK(std::fabs(VjAxAuxReverbDsp::soft_clip(0.5f) - 0.5f) < 1e-6f);
    CHECK(VjAxAuxReverbDsp::soft_clip(10.0f) <= 1.0f && VjAxAuxReverbDsp::soft_clip(10.0f) > 0.99f);
    CHECK(VjAxAuxReverbDsp::soft_clip(-10.0f) >= -1.0f && VjAxAuxReverbDsp::soft_clip(-10.0f) < -0.99f);

    // Wet=0, Dry=1 behaves as clean dry pass-through
    AxAuxReverbParams dry_only{};
    dry_only.mode = AxAuxEffectMode::StereoDelay;
    dry_only.wet_mix = 0.0f;
    dry_only.dry_mix = 1.0f;
    dsp.configure_bus(AxAuxBusId::AuxB, dry_only);

    std::vector<float> l(64u, 0.4f), r(64u, -0.4f);
    dsp.process_bus(AxAuxBusId::AuxB, l, r);
    CHECK(std::fabs(l[0] - 0.4f) < 1e-5f && std::fabs(r[0] - (-0.4f)) < 1e-5f);
    CHECK(std::fabs(l[63] - 0.4f) < 1e-5f);

    // Extreme input overdrive engages soft clipper and stays within [-1, 1]
    std::vector<float> hot_l(128u, 4.0f), hot_r(128u, -4.0f);
    dsp.process_bus(AxAuxBusId::AuxB, hot_l, hot_r);
    bool all_safe = true;
    for (size_t i = 0u; i < hot_l.size(); ++i) {
        if (!std::isfinite(hot_l[i]) || std::fabs(hot_l[i]) > 1.0f ||
            !std::isfinite(hot_r[i]) || std::fabs(hot_r[i]) > 1.0f) {
            all_safe = false;
        }
    }
    CHECK(all_safe);
    CHECK(dsp.bus_stats(AxAuxBusId::AuxB).soft_clips_engaged > 0ull);
    CHECK(dsp.bus_stats(AxAuxBusId::AuxB).peak_output_abs <= 1.0f);

    // Chorus mode + AXRegisterAuxACallback invocation
    AxAuxReverbParams ch{};
    ch.mode = AxAuxEffectMode::Chorus;
    ch.delay_ms_left = 8.0f;
    ch.delay_ms_right = 9.0f;
    ch.chorus_rate_hz = 2.0f;
    ch.chorus_depth_ms = 2.0f;
    ch.wet_mix = 0.5f;
    ch.dry_mix = 0.5f;
    dsp.configure_bus(AxAuxBusId::AuxA, ch);

    bool cb_ran = false;
    dsp.register_aux_callback(AxAuxBusId::AuxA, [&](std::span<float> cl, std::span<float> cr) {
        cb_ran = true;
        for (size_t i = 0u; i < cl.size(); ++i) {
            cl[i] *= 0.5f;
            cr[i] *= 0.5f;
        }
    });

    std::vector<float> cl(512u, 0.5f), cr(512u, 0.5f);
    dsp.process_bus(AxAuxBusId::AuxA, cl, cr);
    CHECK(cb_ran);
    CHECK(dsp.bus_stats(AxAuxBusId::AuxA).callback_invocations == 1ull);
    CHECK(dsp.bus_stats(AxAuxBusId::AuxA).frames_processed == 512ull);
    CHECK(std::fabs(cl[0] - 0.125f) < 1e-4f); // 0.5 * 0.5 (cb) * 0.5 (dry_mix)

    dsp.clear_aux_callback(AxAuxBusId::AuxA);
    CHECK(dsp.bus_params(AxAuxBusId::AuxA).mode == AxAuxEffectMode::Chorus);
}

} // namespace

int main() {
    test_impulse_decay_and_reset_silence();
    test_soft_clipping_wet_dry_chorus_and_callback();

    std::cout << "VjAxAuxReverbDsp tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
