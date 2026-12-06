#include "vj_dsp_adpcm_decoder.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_assertions = 0;
int g_failures   = 0;

void check_true(bool cond, const char* expr, int line) {
    ++g_assertions;
    if (!cond) {
        ++g_failures;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_EXPECT(expr) check_true(static_cast<bool>(expr), #expr, __LINE__)

void test_fixed_point_adpcm_decode_and_clamping() {
    vj::runtime::VjDspAdpcmDecoder dec;

    // Predictor 0: coef1 = 2048 (1.0), coef2 = 0 (pure accumulator: s[n] = yn1 + nib * scale)
    // Predictor 1: coef1 = 2048, coef2 = -1024 (-0.5)
    std::array<int16_t, 16u> coeffs{};
    coeffs[0] = 2048;
    coeffs[1] = 0;
    coeffs[2] = 2048;
    coeffs[3] = -1024;

    vj::runtime::DspAdpcmLoopContext loop_ctx{};
    loop_ctx.pred_scale = 0x00u;
    loop_ctx.yn1        = 100;
    loop_ctx.yn2        = 50;

    dec.configure(coeffs, 0, 0, loop_ctx);

    // Frame header: pred=0, shift=4 (scale = 16)
    // Nibbles: +1, +2, -1(0xF), -2(0xE), rest 0
    // Expected samples: 16, 48, 32, 0, 0, ...
    std::array<uint8_t, 8u> frame{};
    frame[0] = 0x04u;
    frame[1] = 0x12u; // +1, +2
    frame[2] = 0xFEu; // -1, -2
    std::array<int16_t, 14u> out{};
    dec.decode_frame(frame, out);

    VJ_EXPECT(out[0] == 16);
    VJ_EXPECT(out[1] == 48);
    VJ_EXPECT(out[2] == 32);
    VJ_EXPECT(out[3] == 0);
    VJ_EXPECT(out[13] == 0);
    VJ_EXPECT(dec.state().frames_decoded == 1ull);
    VJ_EXPECT(dec.state().clips_clamped == 0ull);

    // Saturation clamping test: shift=12 (scale = 4096), nibbles = +7 repeated -> saturates at +32767
    std::array<uint8_t, 8u> clip_frame{};
    clip_frame[0] = 0x0Cu; // pred 0, shift 12 -> scale 4096
    clip_frame[1] = 0x77u; // +7 (+28672), +7 (+57344 -> clamped to 32767)
    clip_frame[2] = 0x88u; // -8 (-32768 -> -1), -8 (-32769 -> clamped to -32768)
    dec.decode_frame(clip_frame, out);
    VJ_EXPECT(out[0] == 28672);
    VJ_EXPECT(out[1] == 32767);
    VJ_EXPECT(out[2] == -1);
    VJ_EXPECT(out[3] == -32768);
    VJ_EXPECT(dec.state().clips_clamped >= 2ull);

    // Loop context preload reset restores yn1=100, yn2=50
    dec.apply_loop_context();
    VJ_EXPECT(dec.state().yn1 == 100);
    VJ_EXPECT(dec.state().yn2 == 50);

    // Multi-frame decode (2 frames = 28 samples)
    std::vector<uint8_t> two_frames;
    two_frames.insert(two_frames.end(), frame.begin(), frame.end());
    two_frames.insert(two_frames.end(), frame.begin(), frame.end());
    std::vector<int16_t> pcm_stream;
    VJ_EXPECT(dec.decode_frames(two_frames, pcm_stream) == 2u);
    VJ_EXPECT(pcm_stream.size() == 28u);
    VJ_EXPECT(pcm_stream[0] == 116); // yn1=100 + 1*16 = 116
}

void test_surround_51_to_stereo_mono_and_dpl2() {
    // Pure Center channel should distribute equally to Left and Right in all modes
    vj::runtime::DspAdpcmSurround51Frame center_only{};
    center_only.fc = 1.0f;

    const auto st_c   = vj::runtime::VjDspAdpcmDecoder::downmix_51_to_stereo(center_only, vj::runtime::DspAdpcmMixMode::Stereo);
    const auto mono_c = vj::runtime::VjDspAdpcmDecoder::downmix_51_to_stereo(center_only, vj::runtime::DspAdpcmMixMode::Mono);
    const auto dpl2_c = vj::runtime::VjDspAdpcmDecoder::downmix_51_to_stereo(center_only, vj::runtime::DspAdpcmMixMode::DolbyProLogicII);

    VJ_EXPECT(std::fabs(st_c.left - st_c.right) < 1e-5f && st_c.left > 0.0f);
    VJ_EXPECT(std::fabs(mono_c.left - mono_c.right) < 1e-5f && mono_c.left > 0.0f);
    VJ_EXPECT(std::fabs(dpl2_c.left - dpl2_c.right) < 1e-5f && dpl2_c.left > 0.0f);

    // Dolby Pro Logic II surround left (SL = +1.0) produces inverted phase on Lt vs Rt with |Lt| > |Rt|
    vj::runtime::DspAdpcmSurround51Frame sl_only{};
    sl_only.sl = 1.0f;
    const auto dpl2_sl = vj::runtime::VjDspAdpcmDecoder::downmix_51_to_stereo(sl_only, vj::runtime::DspAdpcmMixMode::DolbyProLogicII);
    VJ_EXPECT(dpl2_sl.left < 0.0f);
    VJ_EXPECT(dpl2_sl.right > 0.0f);
    VJ_EXPECT(std::fabs(dpl2_sl.left) > std::fabs(dpl2_sl.right));

    // Full-scale 5.1 input stays strictly within [-1.0, 1.0] (energy normalized)
    vj::runtime::DspAdpcmSurround51Frame full{1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    const auto dpl2_full = vj::runtime::VjDspAdpcmDecoder::downmix_51_to_stereo(full, vj::runtime::DspAdpcmMixMode::DolbyProLogicII);
    const auto st_full   = vj::runtime::VjDspAdpcmDecoder::downmix_51_to_stereo(full, vj::runtime::DspAdpcmMixMode::Stereo);
    VJ_EXPECT(dpl2_full.left >= -1.0f && dpl2_full.left <= 1.0f);
    VJ_EXPECT(dpl2_full.right >= -1.0f && dpl2_full.right <= 1.0f);
    VJ_EXPECT(st_full.left >= -1.0f && st_full.left <= 1.0f);
    VJ_EXPECT(st_full.right >= -1.0f && st_full.right <= 1.0f);

    // Mono mode guarantees exact L == R even on asymmetric front-left-only input
    vj::runtime::DspAdpcmSurround51Frame fl_only{};
    fl_only.fl = 0.8f;
    const auto mono_fl = vj::runtime::VjDspAdpcmDecoder::downmix_51_to_stereo(fl_only, vj::runtime::DspAdpcmMixMode::Mono);
    VJ_EXPECT(std::fabs(mono_fl.left - mono_fl.right) < 1e-6f);

    // Quantize to int16_t
    const auto q = vj::runtime::VjDspAdpcmDecoder::quantize_stereo_pcm16(vj::runtime::DspAdpcmStereoFrame{1.5f, -1.5f});
    VJ_EXPECT(q[0] == 32767 && q[1] == -32767);
}

} // namespace

int main() {
    test_fixed_point_adpcm_decode_and_clamping();
    test_surround_51_to_stereo_mono_and_dpl2();

    std::cout << "test_dsp_adpcm_decoder: " << g_assertions << " assertions, "
              << g_failures << " failures.\n";
    return (g_failures == 0) ? 0 : 1;
}
