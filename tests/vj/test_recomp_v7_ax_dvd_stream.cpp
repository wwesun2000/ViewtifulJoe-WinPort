#include "../../src/decompiled/vj_recomp_v7_ax_dvd_stream.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace vj::decompiled;

    VjV7RecompAxDvdStream engine{};
    engine.reset();

    // 1. Build 2 frames (16 bytes) of valid DSP-ADPCM data (scale=8, pred=0, alternating +/- nibbles)
    std::array<uint8_t, 16> adpcm_buf{};
    adpcm_buf[0] = 0x08u; // pred 0, scale 2^8
    for (size_t i = 1u; i < 8u; ++i) adpcm_buf[i] = 0x3Du; // +3, -3
    adpcm_buf[8] = 0x08u;
    for (size_t i = 9u; i < 16u; ++i) adpcm_buf[i] = 0x4Cu; // +4, -4

    VjV7DspAdpcmState st{};
    st.coefs[0] = 1024;
    st.coefs[1] = 0;
    st.loop_start_nibble = 2u;
    st.end_nibble = 32u;
    st.loop_enabled = true;

    // Stress: start 8 voices simultaneously to exercise soft-clipping headroom
    for (uint32_t s = 0u; s < 8u; ++s) {
        assert(engine.start_voice(s, adpcm_buf.data(), adpcm_buf.size(), st, 0.9f, 0.9f, kVjV7AxSourceHz));
    }
    assert(engine.active_voice_count() == 8u);

    std::array<int16_t, 512> stereo_out{};
    engine.mix_stereo_48khz(stereo_out.data(), stereo_out.size() / 2u);

    bool has_nonzero = false;
    for (int16_t sample : stereo_out) {
        if (sample != 0) has_nonzero = true;
        assert(sample <= 32767 && sample >= -32768);
    }
    assert(has_nonzero);
    assert(engine.active_voice_count() == 8u); // Looping voices remain active

    // 2. Deterministic DVD async queue drainage (DEC-024 256-round invariant)
    assert(engine.enqueue_dvd_job(1u, 16384u, 4096u, kVjV7AddrDvdAramWorkerPoll));
    assert(engine.enqueue_dvd_job(2u, 8192u, 4096u, kVjV7AddrAudioSeqTick));
    assert(engine.pending_dvd_jobs() == 2u);

    const auto drain = engine.drain_dvd_async_queue();
    assert(!drain.hit_round_ceiling);
    assert(drain.jobs_completed == 2u);
    assert(drain.rounds_executed == 4u);
    assert(engine.pending_dvd_jobs() == 0u);

    // 3. Ceiling test: huge transfer exceeding 256 rounds hits ceiling honestly
    assert(engine.enqueue_dvd_job(3u, 300u * 4096u, 4096u, kVjV7AddrFiberSchedulerTick));
    const auto ceil_res = engine.drain_dvd_async_queue(256u);
    assert(ceil_res.hit_round_ceiling);
    assert(ceil_res.rounds_executed == 256u);
    assert(engine.pending_dvd_jobs() == 1u);

    std::cout << "[PASS] test_recomp_v7_ax_dvd_stream\n";
    return 0;
}
