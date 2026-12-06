#include "vj_audio_resampler.hpp"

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

void test_resampler_dc_invariance_and_sine_frequency() {
    using namespace vj::runtime;

    // 1. DC invariance across multi-chunk streaming (32 kHz -> 48 kHz and 96 kHz)
    for (uint32_t out_rate : { 44100u, 48000u, 96000u }) {
        StereoCatmullRomResampler rs(32000u, out_rate);
        std::vector<StereoFrame> chunk(160u, StereoFrame{ 0.625f, -0.375f });
        double max_err_l = 0.0;
        double max_err_r = 0.0;
        size_t total_out = 0u;
        for (int blk = 0; blk < 4; ++blk) {
            const auto out = rs.process(chunk);
            total_out += out.size();
            for (const auto& f : out) {
                max_err_l = std::max(max_err_l, std::abs(static_cast<double>(f.left) - 0.625));
                max_err_r = std::max(max_err_r, std::abs(static_cast<double>(f.right) - (-0.375)));
            }
        }
        VJ_CHECK(total_out > 600u);
        VJ_CHECK(max_err_l < 1e-5);
        VJ_CHECK(max_err_r < 1e-5);
    }

    // 2. 1000 Hz sine-wave frequency preservation (32 kHz -> 48 kHz)
    StereoCatmullRomResampler rs48(32000u, 48000u);
    std::vector<StereoFrame> sine_in(3200u); // 100 ms @ 32 kHz = 100 exact cycles of 1000 Hz
    for (size_t i = 0u; i < sine_in.size(); ++i) {
        const float s = static_cast<float>(std::sin(kTwoPi * 1000.0 * static_cast<double>(i) / 32000.0));
        sine_in[i]    = StereoFrame{ s, s };
    }
    const auto sine_out = rs48.process(sine_in);
    VJ_CHECK(sine_out.size() >= 4790u && sine_out.size() <= 4810u);

    // Count positive-going zero crossings in the interior [240..4560] to measure frequency
    uint32_t crossings = 0u;
    float    max_amp   = 0.0f;
    for (size_t i = 240u; i + 1u < 4560u; ++i) {
        max_amp = std::max(max_amp, std::abs(sine_out[i].left));
        if (sine_out[i].left <= 0.0f && sine_out[i + 1u].left > 0.0f) {
            ++crossings;
        }
    }
    // 4320 samples @ 48 kHz == 90 ms -> expect ~90 crossings (1000 Hz)
    const double measured_hz = static_cast<double>(crossings) / (4320.0 / 48000.0);
    VJ_CHECK(std::abs(measured_hz - 1000.0) < 15.0);
    VJ_CHECK(max_amp > 0.97f && max_amp <= 1.02f);
}

void test_aux_b_reverb_chorus_and_soft_limiter_headroom() {
    using namespace vj::runtime;

    // Impulse into Schroeder reverb + stereo chorus must produce non-zero stereo decorrelated tail
    AuxBConfig acfg{};
    acfg.sample_rate_hz = 48000u;
    acfg.reverb_wet     = 0.35f;
    acfg.chorus_wet     = 0.25f;
    AuxBEffectChain aux(acfg);

    std::vector<StereoFrame> buf(4096u, StereoFrame{ 0.0f, 0.0f });
    buf[0] = StereoFrame{ 1.0f, 1.0f };
    aux.process_in_place(buf);

    double tail_energy = 0.0;
    double stereo_diff = 0.0;
    for (size_t i = 256u; i < buf.size(); ++i) {
        tail_energy += static_cast<double>(buf[i].left) * buf[i].left +
                       static_cast<double>(buf[i].right) * buf[i].right;
        stereo_diff += std::abs(static_cast<double>(buf[i].left) - static_cast<double>(buf[i].right));
    }
    VJ_CHECK(tail_energy > 0.01);
    VJ_CHECK(stereo_diff > 0.01);

    // Soft peak limiter anti-clipping headroom under heavy +18 dB (8x) overdrive
    SoftLimiterConfig lcfg{};
    lcfg.sample_rate_hz = 48000u;
    lcfg.threshold      = 0.85f;
    lcfg.ceiling        = 0.98f;
    SoftPeakLimiter limiter(lcfg);

    std::vector<StereoFrame> hot(1024u);
    for (size_t i = 0u; i < hot.size(); ++i) {
        const float s = 8.0f * static_cast<float>(std::sin(kTwoPi * 440.0 * static_cast<double>(i) / 48000.0));
        hot[i]        = StereoFrame{ s, -s };
    }
    limiter.process_in_place(hot);

    float max_out = 0.0f;
    for (const auto& f : hot) {
        max_out = std::max(max_out, std::max(std::abs(f.left), std::abs(f.right)));
    }
    VJ_CHECK(max_out <= 0.9801f);
    VJ_CHECK(limiter.peak_observed() <= 0.9801f);
    VJ_CHECK(limiter.current_gain_reduction() < 0.5f);
}

} // namespace

int main() {
    test_resampler_dc_invariance_and_sine_frequency();
    test_aux_b_reverb_chorus_and_soft_limiter_headroom();

    std::cout << "test_audio_resampler: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
