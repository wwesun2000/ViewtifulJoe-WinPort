#include "../../src/runtime/vj_v8_audio_ring_resiliency.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace vj;

    VjV8AudioRingResiliency engine{};

    // Soft-knee limiter test: overdrive 2.5x must stay <= 0.999f
    bool engaged = false;
    const float limited = VjV8AudioRingResiliency::soft_limit_minus_1_5_dbfs(2.5f, engaged);
    assert(engaged);
    assert(limited > 0.841f && limited <= 0.999f);

    // 10,000-block stress test with drift nudging & intentional periodic underruns
    std::array<float, 160u * 2u> in_32k{};
    std::array<float, 240u * 2u> out_48k{};

    for (uint32_t blk = 0u; blk < 10000u; ++blk) {
        const double ratio = (blk % 2u == 0u) ? 1.002 : 0.998;
        engine.set_pacer_rate_ratio(ratio);

        if (blk % 500u != 250u) {
            for (size_t i = 0u; i < 160u; ++i) {
                const float phase = static_cast<float>(blk * 160u + i) * 0.04f;
                in_32k[i * 2u] = 1.15f * std::sin(phase);
                in_32k[i * 2u + 1u] = 1.15f * std::cos(phase);
            }
            (void)engine.push_ax_32khz_stereo(in_32k.data(), 160u);
        }

        (void)engine.pop_wasapi_48khz_stereo(out_48k.data(), 240u);
        for (float sample : out_48k) {
            assert(std::isfinite(sample));
            assert(std::fabs(sample) <= 0.9991f);
        }
    }

    const auto& st = engine.stats();
    assert(st.frames_popped_48k == 10000ull * 240ull);
    assert(st.limiter_engaged_samples > 0ull);
    assert(st.peak_output_abs <= 0.9991f);

    // Explicit underrun fade-out -> fade-in smoothness verification
    engine.reset();
    for (size_t i = 0u; i < 160u; ++i) {
        in_32k[i * 2u] = 0.6f;
        in_32k[i * 2u + 1u] = -0.6f;
    }
    (void)engine.push_ax_32khz_stereo(in_32k.data(), 160u);
    (void)engine.pop_wasapi_48khz_stereo(out_48k.data(), 240u);
    // Drain into underrun
    (void)engine.pop_wasapi_48khz_stereo(out_48k.data(), 240u);
    assert(engine.stats().underrun_events >= 1ull);
    assert(std::fabs(out_48k[239u * 2u]) < 1e-5f); // Faded smoothly to silence

    std::cout << "[PASS] test_v8_audio_ring_resiliency (10,000-block stress + underrun fade OK)\n";
    return 0;
}
