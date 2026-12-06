#include "runtime/vj_host_h4m_fmv_adapter.hpp"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int g_pass_count = 0;
int g_fail_count = 0;

void check_impl(bool cond, const char* expr, int line) {
    if (cond) {
        ++g_pass_count;
    } else {
        ++g_fail_count;
        std::cerr << "[FAIL] line " << line << ": " << expr << "\n";
    }
}

#define VJ_CHECK(expr) check_impl(static_cast<bool>(expr), #expr, __LINE__)

} // namespace

int main() {
    using namespace vj::runtime;

    VjHostH4mFmvAdapter adapter;

    // 1. Begin FMV on 1920x1080 surface -> strict 4:3 pillarbox (1440x1080 centered at x=240)
    H4mFmvConfig cfg{};
    cfg.sync_cfg.video_width = 16u;
    cfg.sync_cfg.video_height = 16u;
    cfg.sync_cfg.video_fps_num = 30u;
    cfg.sync_cfg.video_fps_den = 1u;
    cfg.sync_cfg.audio_sample_rate = 32000u;
    cfg.sync_cfg.total_video_frames = 10ull;
    cfg.output_width = 1920u;
    cfg.output_height = 1080u;
    cfg.subtitle_locale = vj::l10n::SubTimelineLocale::ZhCn;

    VJ_CHECK(adapter.begin_fmv(cfg));
    VJ_CHECK(adapter.is_active());
    VJ_CHECK(!adapter.is_paused());
    VJ_CHECK(!adapter.was_skipped());
    VJ_CHECK(adapter.force_43_pillarbox());

    // 2. Register trilingual subtitle cues
    vj::l10n::SubTimelineCue cue1{};
    cue1.cue_id = 1u;
    cue1.start_frame = 0ull;
    cue1.end_frame = 4ull;
    cue1.speaker_utf8 = "Joe";
    cue1.text_zh_cn = "变身吧！";
    cue1.text_en_us = "Henshin-a-go-go, baby!";
    cue1.text_ja_jp = "変身だ！";
    VJ_CHECK(adapter.add_subtitle_cue(cue1));

    vj::l10n::SubTimelineCue cue2{};
    cue2.cue_id = 2u;
    cue2.start_frame = 4ull;
    cue2.end_frame = 9ull;
    cue2.speaker_utf8 = "Silvia";
    cue2.text_zh_cn = "注意镜头！";
    cue2.text_en_us = "Watch the lens!";
    cue2.text_ja_jp = "レンズに気をつけて！";
    VJ_CHECK(adapter.add_subtitle_cue(cue2));
    VJ_CHECK(adapter.subtitles().cue_count() == 2u);

    // 3. Prepare synthetic 16x16 YUV420 planar frame & synthetic PCM16BE audio packet
    std::vector<uint8_t> y_plane(16u * 16u, uint8_t{180});
    std::vector<uint8_t> u_plane(8u * 8u, uint8_t{128});
    std::vector<uint8_t> v_plane(8u * 8u, uint8_t{128});
    H4mYuvPlanarFrame yuv{};
    yuv.width = 16u;
    yuv.height = 16u;
    yuv.range = H4mYuvRange::Bt601Limited;
    yuv.y_plane = y_plane;
    yuv.u_plane = u_plane;
    yuv.v_plane = v_plane;

    // 800 stereo PCM16BE frames = 25.00 ms @ 32 kHz (within 33.33 ms frame 0 tolerance)
    constexpr size_t kAudioFramesPerVideoFrame = 800u;
    std::vector<uint8_t> pcm_packet(kAudioFramesPerVideoFrame * 4u, uint8_t{0});
    for (size_t i = 0u; i < kAudioFramesPerVideoFrame; ++i) {
        pcm_packet[i * 4u + 0u] = 0x10u;
        pcm_packet[i * 4u + 1u] = 0x00u;
        pcm_packet[i * 4u + 2u] = 0x10u;
        pcm_packet[i * 4u + 3u] = 0x00u;
    }

    H4mAudPacketHeader aud_hdr{};
    aud_hdr.codec = H4mAudCodec::Pcm16Be;
    aud_hdr.channels = 2u;
    aud_hdr.sample_rate_hz = 32000u;
    aud_hdr.has_inline_adpcm_state = false;

    std::vector<StereoFrame> decoded_audio;
    std::vector<uint8_t> rgba_out;

    // 4. Decode audio packet + step frame 0 and check 4:3 pillarbox + ZhCn subtitle
    VJ_CHECK(adapter.decode_audio_packet(aud_hdr, pcm_packet, decoded_audio));
    VJ_CHECK(decoded_audio.size() == kAudioFramesPerVideoFrame);

    const H4mFmvPresentationState s0 = adapter.step_planar_frame(&yuv, rgba_out);
    VJ_CHECK(s0.active);
    VJ_CHECK(s0.force_43_pillarbox);
    VJ_CHECK(s0.sync_action == H4mSyncFrameAction::Present);
    VJ_CHECK(s0.frame_converted_rgba8);
    VJ_CHECK(rgba_out.size() == 16u * 16u * 4u);
    VJ_CHECK(s0.sync_viewport.pillarbox_active);
    VJ_CHECK(s0.sync_viewport.width == 1440u);
    VJ_CHECK(s0.sync_viewport.height == 1080u);
    VJ_CHECK(s0.sync_viewport.x == 240u);
    VJ_CHECK(s0.composite_rect.has_masks);
    VJ_CHECK(s0.composite_rect.content_w == 1440u);
    VJ_CHECK(s0.yuv_mask.strict_4x3_pillarboxed);
    VJ_CHECK(s0.subtitles.active_cues.size() == 1u);
    VJ_CHECK(s0.subtitles.active_cues[0].cue_id == 1u);
    VJ_CHECK(s0.subtitles.active_cues[0].resolved_text == "变身吧！");

    // 5. Test pause freezes audio-master clock and subtitle advancement
    adapter.pause();
    VJ_CHECK(adapter.is_paused());
    const double pts_before_pause = adapter.sync_clock().audio_master_pts_ms();
    VJ_CHECK(adapter.decode_audio_packet(aud_hdr, pcm_packet, decoded_audio));
    VJ_CHECK(adapter.sync_clock().audio_master_pts_ms() == pts_before_pause);

    const H4mFmvPresentationState s_paused = adapter.step_planar_frame(&yuv, rgba_out);
    VJ_CHECK(s_paused.paused);
    VJ_CHECK(!s_paused.frame_converted_rgba8);

    // 6. Resume, switch locale to EnUs, seek to frame 5, verify cue 2 in English
    adapter.resume();
    VJ_CHECK(!adapter.is_paused());
    adapter.set_subtitle_locale(vj::l10n::SubTimelineLocale::EnUs);
    VJ_CHECK(adapter.seek_to_frame(5ull));
    const H4mFmvPresentationState s_seek = adapter.current_state();
    VJ_CHECK(s_seek.presented_frame == 5ull);
    VJ_CHECK(s_seek.subtitles.active_cues.size() == 1u);
    VJ_CHECK(s_seek.subtitles.active_cues[0].cue_id == 2u);
    VJ_CHECK(s_seek.subtitles.active_cues[0].resolved_text == "Watch the lens!");

    // 7. Resize output surface to 2560x1080 (21:9 ultrawide) and verify 4:3 lock
    adapter.set_output_dimensions(2560u, 1080u);
    const H4mFmvPresentationState s_uw = adapter.current_state();
    VJ_CHECK(s_uw.sync_viewport.width == 1440u);
    VJ_CHECK(s_uw.sync_viewport.x == 560u);
    VJ_CHECK(s_uw.sync_viewport.pillarbox_active);

    // 8. START-button skip clears active playback & subtitles cleanly
    adapter.skip_fmv();
    VJ_CHECK(!adapter.is_active());
    VJ_CHECK(adapter.was_skipped());
    const H4mFmvPresentationState s_skip = adapter.current_state();
    VJ_CHECK(s_skip.skipped);
    VJ_CHECK(s_skip.eof_reached);
    VJ_CHECK(s_skip.subtitles.active_cues.empty());

    std::cout << "test_host_h4m_fmv_adapter: " << g_pass_count
              << " passed, " << g_fail_count << " failed.\n";
    return (g_fail_count == 0) ? 0 : 1;
}
