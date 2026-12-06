#include "vj_wasapi_output.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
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
        std::cerr << "FAIL at line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check((expr), #expr, __LINE__)

void test_lock_free_ring_wraparound_and_underrun_zero_fill() {
    using namespace vj::runtime;

    // 64-frame power-of-2 ring
    LockFreeAudioRing ring(64u);
    VJ_CHECK(ring.capacity_frames() == 64u);
    VJ_CHECK(ring.available_read() == 0u);
    VJ_CHECK(ring.available_write() == 64u);

    // Push 48 frames, pop 40 -> leaves 8 frames at indices [40..47]
    std::vector<float> in1(48u * 2u);
    for (size_t i = 0u; i < 48u; ++i) {
        in1[i * 2u + 0u] = static_cast<float>(i + 1u);
        in1[i * 2u + 1u] = -static_cast<float>(i + 1u);
    }
    VJ_CHECK(ring.push_frames(in1) == 48u);

    std::vector<float> out1(40u * 2u, 999.0f);
    VJ_CHECK(ring.pop_frames(out1) == 40u);
    VJ_CHECK(std::abs(out1[0] - 1.0f) < 1e-6f && std::abs(out1[79] - (-40.0f)) < 1e-6f);

    // Push 40 more frames -> forces wraparound across 64-frame boundary!
    std::vector<float> in2(40u * 2u);
    for (size_t i = 0u; i < 40u; ++i) {
        in2[i * 2u + 0u] = static_cast<float>(100u + i);
        in2[i * 2u + 1u] = static_cast<float>(200u + i);
    }
    VJ_CHECK(ring.push_frames(in2) == 40u);
    VJ_CHECK(ring.available_read() == 48u);

    // Pop 64 frames (only 48 available -> last 16 frames MUST be strictly zero-filled!)
    std::vector<float> out2(64u * 2u, 777.0f);
    VJ_CHECK(ring.pop_frames(out2) == 48u);
    VJ_CHECK(std::abs(out2[0] - 41.0f) < 1e-6f);          // leftover frame 41
    VJ_CHECK(std::abs(out2[8u * 2u] - 100.0f) < 1e-6f);   // wrapped frame 0
    VJ_CHECK(std::abs(out2[47u * 2u] - 139.0f) < 1e-6f);  // wrapped frame 39
    for (size_t i = 48u * 2u; i < 64u * 2u; ++i) {
        VJ_CHECK(out2[i] == 0.0f);
    }
}

void test_wasapi_headless_sink_volume_mute_and_stats() {
    using namespace vj::runtime;

    WasapiOutputConfig cfg{};
    cfg.sample_rate_hz          = 48000u;
    cfg.ring_capacity_frames    = 128u;
    cfg.requested_mode          = AudioSinkMode::WasapiSharedEvent;
    cfg.allow_headless_fallback = true;
    cfg.master_volume           = 0.5f;
    cfg.muted                   = false;

    VjWasapiOutput out(cfg);
    std::string err;
    VJ_CHECK(out.start(err));
    VJ_CHECK(out.is_running());

    // Submit 16 frames of (0.8, -0.4)
    std::vector<float> src(16u * 2u);
    for (size_t i = 0u; i < 16u; ++i) {
        src[i * 2u + 0u] = 0.8f;
        src[i * 2u + 1u] = -0.4f;
    }
    VJ_CHECK(out.submit_stereo_frames(src) == 16u);

    // Pump 24 frames -> 16 frames scaled by 0.5 volume + 8 underrun zero-filled frames
    std::vector<float> dst(24u * 2u, 1.0f);
    VJ_CHECK(out.pump_output_block(dst) == 16u);
    VJ_CHECK(std::abs(dst[0] - 0.4f) < 1e-6f && std::abs(dst[1] - (-0.2f)) < 1e-6f);
    VJ_CHECK(dst[16u * 2u] == 0.0f && dst[23u * 2u + 1u] == 0.0f);

    // Mute attenuation zeroes entire output block
    out.set_muted(true);
    VJ_CHECK(out.submit_stereo_frames(src) == 16u);
    std::vector<float> muted_dst(16u * 2u, 5.0f);
    VJ_CHECK(out.pump_output_block(muted_dst) == 16u);
    bool all_zero = true;
    for (float s : muted_dst) {
        if (s != 0.0f) { all_zero = false; break; }
    }
    VJ_CHECK(all_zero);

    const auto st = out.stats();
    VJ_CHECK(st.frames_pushed == 32u);
    VJ_CHECK(st.frames_rendered == 40u);
    VJ_CHECK(st.underrun_events == 1u && st.underrun_frames == 8u);
    out.stop();
    VJ_CHECK(!out.is_running());
}

} // namespace

int main() {
    test_lock_free_ring_wraparound_and_underrun_zero_fill();
    test_wasapi_headless_sink_volume_mute_and_stats();

    std::cout << "test_wasapi_output: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
