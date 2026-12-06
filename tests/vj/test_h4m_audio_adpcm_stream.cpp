#include "runtime/vj_h4m_audio_adpcm_stream.hpp"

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
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

void test_step_index_clamping_and_ima_decode() {
    using namespace vj::runtime;

    // Step index lower clamp at 0
    H4mAudChannelState st{0, 0};
    bool clamped = false;
    (void)VjH4mAudioAdpcmStream::decode_ima_nibble(0x00u, st, &clamped);
    CHECK(st.step_index == 0);
    CHECK(clamped);

    // Step index upper clamp at 88
    st = H4mAudChannelState{0, 87};
    (void)VjH4mAudioAdpcmStream::decode_ima_nibble(0x07u, st, &clamped); // +8 -> clamped to 88
    CHECK(st.step_index == 88);
    CHECK(clamped);

    // Predictor positive & negative saturation at +/-32767/-32768
    st = H4mAudChannelState{32000, 88};
    const int16_t hi = VjH4mAudioAdpcmStream::decode_ima_nibble(0x07u, st, nullptr);
    CHECK(hi == 32767);
    st = H4mAudChannelState{-32000, 88};
    const int16_t lo = VjH4mAudioAdpcmStream::decode_ima_nibble(0x0Fu, st, nullptr);
    CHECK(lo == -32768);
}

void test_stereo_parity_pcm16_and_eof_flush() {
    using namespace vj::runtime;
    VjH4mAudioAdpcmStream stream;

    // 1. Stereo IMA-ADPCM packet with identical L/R state & nibbles -> exact L == R parity
    H4mAudPacketHeader hdr{H4mAudCodec::ImaAdpcm, 2u, 32000u, true};
    std::vector<uint8_t> pkt = {
        0x00u, 0x00u, 10u, 0u,  // L state: pred=0, idx=10
        0x00u, 0x00u, 10u, 0u,  // R state: pred=0, idx=10
        0x42u, 0x42u,           // pair 0: identical L/R
        0x7Fu, 0x7Fu            // pair 1: identical L/R
    };
    std::vector<StereoFrame> frames;
    CHECK(stream.decode_packet(hdr, pkt, frames));
    CHECK(frames.size() == 4u);
    CHECK(frames[0].left == frames[0].right);
    CHECK(frames[1].left == frames[1].right);
    CHECK(frames[2].left == frames[2].right);
    CHECK(frames[3].left == frames[3].right);
    CHECK(frames[0].left != 0.0f);
    CHECK(stream.channel_state(0u).step_index == stream.channel_state(1u).step_index);

    // 2. Out-of-range inline step index (200) is clamped to 88 and counted
    std::vector<uint8_t> bad_idx_pkt = {
        0x00u, 0x00u, 200u, 0u, // mono state with idx=200
        0x00u
    };
    H4mAudPacketHeader mono_hdr{H4mAudCodec::ImaAdpcm, 1u, 32000u, true};
    std::vector<StereoFrame> mframes;
    CHECK(stream.decode_packet(mono_hdr, bad_idx_pkt, mframes));
    CHECK(mframes.size() == 2u);
    CHECK(mframes[0].left == mframes[0].right);
    CHECK(stream.stats().step_index_clamps >= 1ull);

    // 3. Raw PCM16BE stereo packet
    H4mAudPacketHeader pcm_hdr{H4mAudCodec::Pcm16Be, 2u, 32000u, false};
    std::vector<uint8_t> pcm_pkt = {
        0x40u, 0x00u, // L = +16384 (+0.5f)
        0xC0u, 0x00u  // R = -16384 (-0.5f)
    };
    std::vector<StereoFrame> pframes;
    CHECK(stream.decode_packet(pcm_hdr, pcm_pkt, pframes));
    CHECK(pframes.size() == 1u);
    CHECK(std::fabs(pframes[0].left - 0.5f) < 1e-5f);
    CHECK(std::fabs(pframes[0].right - (-0.5f)) < 1e-5f);

    // 4. Deferred sink attach + EOF flush drains all 7 buffered frames
    size_t sink_total = 0u;
    stream.set_frame_sink([&](std::span<const StereoFrame> sf) {
        sink_total += sf.size();
    });
    const size_t flushed = stream.flush_eof();
    CHECK(flushed == 7u);
    CHECK(sink_total == 7u);
    CHECK(stream.stats().eof_flushed);
    CHECK(stream.stats().frames_pushed_to_sink == 7ull);
    CHECK(stream.stats().packets_decoded == 3ull);

    // 5. Invalid channel count & empty payload rejected cleanly
    H4mAudPacketHeader invalid_hdr{H4mAudCodec::Pcm16Be, 3u, 32000u, false};
    CHECK(!stream.decode_packet(invalid_hdr, pcm_pkt, pframes));
    CHECK(!stream.decode_packet(pcm_hdr, {}, pframes));
}

} // namespace

int main() {
    test_step_index_clamping_and_ima_decode();
    test_stereo_parity_pcm16_and_eof_flush();

    std::cout << "VjH4mAudioAdpcmStream tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
