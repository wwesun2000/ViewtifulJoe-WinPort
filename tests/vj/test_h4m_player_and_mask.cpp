#include "vj_h4m_player.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(expr) \
    do { \
        if (!(expr)) { \
            std::fprintf(stderr, "[FAIL] line %d: %s\n", __LINE__, #expr); \
            ++g_failures; \
        } \
    } while (false)

void put_be16(std::vector<uint8_t>& b, size_t off, uint16_t v) {
    b[off + 0u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>(v & 0xFFu);
}

void put_be32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    b[off + 0u] = static_cast<uint8_t>((v >> 24u) & 0xFFu);
    b[off + 1u] = static_cast<uint8_t>((v >> 16u) & 0xFFu);
    b[off + 2u] = static_cast<uint8_t>((v >> 8u) & 0xFFu);
    b[off + 3u] = static_cast<uint8_t>(v & 0xFFu);
}

void append_be16(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void append_be32(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    b.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    b.push_back(static_cast<uint8_t>(v & 0xFFu));
}

// Builds a zero-copyright synthetic HVQM4 1.5 stream with configurable GOP count
std::vector<uint8_t> build_synthetic_h4m_stream_gops(uint32_t gop_count, uint32_t video_per_gop, uint32_t audio_samps) {
    std::vector<uint8_t> buf(0x44u, 0u);
    std::memcpy(buf.data(), "HVQM4 1.5", 9u);

    auto make_audio_payload = [](uint32_t num_samples) {
        std::vector<uint8_t> p(4u + 8u + (num_samples - 1u), 0x24u);
        put_be32(p, 0u, num_samples);
        put_be16(p, 4u, 120u); p[6u] = 10u; p[7u] = 0u;
        put_be16(p, 8u, 140u); p[10u] = 12u; p[11u] = 0u;
        return p;
    };

    uint32_t prev_gop_size = 0u;
    for (uint32_t g = 0u; g < gop_count; ++g) {
        const std::vector<uint8_t> aud = make_audio_payload(audio_samps);
        const std::vector<uint8_t> vid(16u, static_cast<uint8_t>(0x5Au ^ (g * 17u)));
        const uint32_t body_sz = static_cast<uint32_t>((8u + aud.size()) + video_per_gop * (8u + vid.size()));

        append_be32(buf, prev_gop_size);
        append_be32(buf, body_sz);
        append_be32(buf, video_per_gop); // video_frames
        append_be32(buf, 1u);            // audio_frames
        append_be32(buf, 0u);            // flags

        append_be16(buf, vj::media::kH4mChunkAudio);
        append_be16(buf, 0u);
        append_be32(buf, static_cast<uint32_t>(aud.size()));
        buf.insert(buf.end(), aud.begin(), aud.end());

        for (uint32_t v = 0u; v < video_per_gop; ++v) {
            uint16_t vfmt = vj::media::kH4mVideoIFrame;
            if (g == 0u && v == 1u) vfmt = vj::media::kH4mVideoPFrame;
            else if (g == 1u && v == 0u) vfmt = vj::media::kH4mVideoBFrame;
            else if (g == 1u && v == 1u) vfmt = vj::media::kH4mVideoIFrame;
            else if (v == 1u) vfmt = vj::media::kH4mVideoPFrame;
            else if (v >= 2u) vfmt = vj::media::kH4mVideoBFrame;
            append_be16(buf, vj::media::kH4mChunkVideo);
            append_be16(buf, vfmt);
            append_be32(buf, static_cast<uint32_t>(vid.size()));
            buf.insert(buf.end(), vid.begin(), vid.end());
        }
        prev_gop_size = 20u + body_sz;
    }

    const uint32_t total_body = static_cast<uint32_t>(buf.size() - 0x44u);
    put_be32(buf, 0x10u, 0x44u);
    put_be32(buf, 0x14u, total_body);
    put_be32(buf, 0x18u, gop_count);
    put_be32(buf, 0x1Cu, gop_count * video_per_gop);
    put_be32(buf, 0x20u, gop_count);
    put_be32(buf, 0x24u, 33367u);  // 29.97 fps
    put_be32(buf, 0x28u, 32u);
    put_be32(buf, 0x2Cu, 4096u);
    put_be32(buf, 0x30u, audio_samps);
    put_be16(buf, 0x34u, 64u);
    put_be16(buf, 0x36u, 48u);
    buf[0x38u] = 2u;
    buf[0x39u] = 2u;
    buf[0x3Cu] = 2u;
    buf[0x3Du] = 16u;
    buf[0x3Eu] = vj::media::kH4mAudioImaAdpcm;
    buf[0x3Fu] = 1u;
    put_be32(buf, 0x40u, 32000u);
    return buf;
}

std::vector<uint8_t> build_synthetic_h4m_stream() {
    return build_synthetic_h4m_stream_gops(2u, 2u, 1068u);
}

void test_h4m_playback_av_sync_and_ima_adpcm() {
    const std::vector<uint8_t> stream = build_synthetic_h4m_stream();

    vj::media::H4mPlayer player;
    CHECK(player.open(stream));
    CHECK(player.is_open());
    CHECK(!player.is_eof());
    CHECK(player.seq_obj().width == 64u && player.seq_obj().height == 48u);
    CHECK(player.seq_obj().usec_per_frame == 33367u);
    CHECK(player.seq_obj().audio_sample_rate == 32000u);

    std::vector<int16_t> pcm;
    const auto t1 = player.step_to_time_usec(33367ull, pcm);
    CHECK(t1.video_frame_updated);
    CHECK(t1.video_frame_index == 1u);
    CHECK(t1.video_chunk_format == vj::media::kH4mVideoIFrame);
    CHECK(t1.video_pts_usec == 33367ull);
    CHECK(t1.audio_stereo_frames_decoded == 1068u);
    CHECK(pcm.size() == 1068u * 2u);
    CHECK(!t1.eof_reached);

    const auto t2 = player.step_to_time_usec(66734ull, pcm);
    CHECK(t2.video_frame_updated && t2.video_frame_index == 2u);
    CHECK(t2.video_chunk_format == vj::media::kH4mVideoPFrame);
    CHECK(t2.video_pts_usec == 66734ull);

    const auto t3 = player.step_to_time_usec(100101ull, pcm);
    CHECK(t3.video_frame_updated && t3.video_frame_index == 3u);
    CHECK(t3.video_chunk_format == vj::media::kH4mVideoBFrame);
    CHECK((t2.audio_stereo_frames_decoded + t3.audio_stereo_frames_decoded) == 1068u);

    const auto t4 = player.step_to_time_usec(140000ull, pcm);
    CHECK(t4.video_frame_updated && t4.video_frame_index == 4u);
    CHECK(t4.video_chunk_format == vj::media::kH4mVideoIFrame);
    CHECK(t4.eof_reached && player.is_eof());
    CHECK(player.total_audio_stereo_frames() == 2136ull);
    CHECK(pcm.size() == 2136u * 2u);
}

void test_h4m_4_3_pillarbox_mask_composition() {
    const std::vector<uint8_t> stream = build_synthetic_h4m_stream();
    vj::media::H4mPlayer player;
    CHECK(player.open(stream));
    std::vector<int16_t> pcm;
    (void)player.step_to_time_usec(33367ull, pcm);

    // 1. 16:9 canvas (320x180) -> centered 240x180 at x=40, left bar [0..39], right bar [280..319]
    std::vector<uint8_t> out16;
    const auto r16 = player.composite_masked_rgba8(320u, 180u, out16, vj::media::H4mMaskStyle::SolidBlack);
    CHECK(r16.has_masks);
    CHECK(r16.content_x == 40u && r16.content_w == 240u && r16.content_h == 180u);
    CHECK(r16.left_bar_w == 40u && r16.right_bar_x == 280u && r16.right_bar_w == 40u);
    CHECK(out16.size() == 320u * 180u * 4u);

    const size_t left_edge  = (90u * 320u + 39u) * 4u;
    const size_t content_0  = (90u * 320u + 40u) * 4u;
    const size_t right_edge = (90u * 320u + 280u) * 4u;
    CHECK(out16[left_edge + 0u] == 0u && out16[left_edge + 1u] == 0u && out16[left_edge + 2u] == 0u && out16[left_edge + 3u] == 255u);
    CHECK(out16[content_0 + 0u] > 100u);
    CHECK(out16[right_edge + 0u] == 0u && out16[right_edge + 1u] == 0u && out16[right_edge + 2u] == 0u);

    // 2. 21:9 canvas (420x180) -> centered 240x180 at x=90, left bar [0..89], right bar [330..419]
    std::vector<uint8_t> out21;
    const auto r21 = player.composite_masked_rgba8(420u, 180u, out21, vj::media::H4mMaskStyle::CinemaFilmStrip);
    CHECK(r21.has_masks);
    CHECK(r21.content_x == 90u && r21.content_w == 240u && r21.left_bar_w == 90u && r21.right_bar_x == 330u);
    const size_t film_px = (0u * 420u + 0u) * 4u;
    CHECK(out21[film_px + 0u] == 0x1Bu && out21[film_px + 1u] == 0x20u && out21[film_px + 2u] == 0x36u);
}

void test_h4m_multi_gop_streaming_and_pts_drift_clamp() {
    // 6 GOPs x 3 video frames = 18 video frames, 1 audio chunk (3204 samples = ~100.1 ms) per GOP
    const std::vector<uint8_t> long_stream = build_synthetic_h4m_stream_gops(6u, 3u, 3204u);

    vj::media::H4mPlayer player;
    CHECK(player.open_streaming_header(std::span<const uint8_t>(long_stream.data(), 0x44u)));
    CHECK(player.is_streaming_mode());
    CHECK(player.parsed_gop_count() == 0u);
    CHECK(!player.is_eof());

    // Incrementally feed the stream in 256-byte slices while stepping playback continuously
    size_t fed = 0x44u;
    uint64_t t_usec = 0ull;
    std::vector<int16_t> pcm;
    while (fed < long_stream.size()) {
        const size_t slice = (std::min)(static_cast<size_t>(256u), long_stream.size() - fed);
        (void)player.feed_stream_bytes(std::span<const uint8_t>(long_stream.data() + fed, slice));
        fed += slice;
        t_usec += 16683ull;
        (void)player.step_to_time_usec(t_usec, pcm);
    }
    CHECK(player.parsed_gop_count() == 6u);

    // Finish stepping cleanly through remaining frames
    for (int i = 0; i < 40 && !player.is_eof(); ++i) {
        t_usec += 33367ull;
        (void)player.step_to_time_usec(t_usec, pcm);
    }
    CHECK(player.is_eof());
    CHECK(player.current_video_frame() == 18u);
    CHECK(player.total_audio_stereo_frames() == 6ull * 3204ull);

    // Verify PTS stall jump (> 250 ms) triggers drift clamping rather than burst-skipping the entire movie
    player.reset_playback();
    pcm.clear();
    const auto s0 = player.step_to_time_usec(33367ull, pcm);
    CHECK(s0.video_frame_index == 1u && !s0.drift_clamped);

    const auto s_stall = player.step_to_time_usec(3000000ull, pcm); // +2.96 sec sudden stall
    CHECK(s_stall.drift_clamped);
    CHECK(player.drift_clamp_count() >= 1u);
    CHECK(!s_stall.eof_reached);
    CHECK(s_stall.video_frame_index < 18u);
}

void test_h4m_start_skip_and_reset() {
    const std::vector<uint8_t> stream = build_synthetic_h4m_stream_gops(4u, 2u, 2136u);
    vj::media::H4mPlayer player;
    CHECK(player.open(stream));

    std::vector<int16_t> pcm;
    const auto t1 = player.step_to_time_usec(33367ull, pcm);
    CHECK(t1.video_frame_index == 1u && !player.was_skipped());

    // Simulate START key press mid-cutscene
    player.skip_and_reset(true);
    CHECK(player.is_eof());
    CHECK(player.was_skipped());
    CHECK(player.current_video_frame() == 0u);
    CHECK(player.current_video_pts_usec() == 0ull);
    CHECK(player.current_audio_pts_usec() == 0ull);

    // Verify framebuffer was cleanly cleared to opaque black (zero stale crimson pixels)
    const auto& fb = player.decoded_frame_rgba8();
    CHECK(fb.size() == 64u * 48u * 4u);
    CHECK(fb[0] == 0u && fb[1] == 0u && fb[2] == 0u && fb[3] == 255u);

    // Subsequent step while skipped stays EOF
    const auto t_after_skip = player.step_to_time_usec(66734ull, pcm);
    CHECK(t_after_skip.eof_reached && !t_after_skip.video_frame_updated);

    // Resetting playback allows clean replay from frame 0
    player.reset_playback();
    CHECK(!player.was_skipped() && !player.is_eof());
    const auto t_replay = player.step_to_time_usec(33367ull, pcm);
    CHECK(t_replay.video_frame_updated && t_replay.video_frame_index == 1u);
}

void test_h4m_odd_resolution_pillarbox_even_alignment() {
    const std::vector<uint8_t> stream = build_synthetic_h4m_stream();
    vj::media::H4mPlayer player;
    CHECK(player.open(stream));
    std::vector<int16_t> pcm;
    (void)player.step_to_time_usec(33367ull, pcm);

    // Odd 16:9 resolution (321x181) and odd 21:9 resolution (421x181)
    const std::pair<uint32_t, uint32_t> odd_sizes[] = { {321u, 181u}, {421u, 181u}, {1365u, 767u} };
    for (const auto& [w, h] : odd_sizes) {
        std::vector<uint8_t> out_black;
        const auto rb = player.composite_masked_rgba8(w, h, out_black, vj::media::H4mMaskStyle::SolidBlack);
        CHECK(rb.has_masks);
        CHECK((rb.content_x & 1u) == 0u); // Even left seam
        CHECK((rb.content_w & 1u) == 0u); // Even content width
        CHECK(rb.left_bar_w + rb.content_w + rb.right_bar_w == w);
        CHECK(rb.right_bar_x == rb.content_x + rb.content_w);

        // Verify zero color bleed immediately outside left & right seams on mid-row
        const uint32_t mid_y = h / 2u;
        const size_t l_px = (static_cast<size_t>(mid_y) * w + (rb.content_x - 1u)) * 4u;
        const size_t c_px = (static_cast<size_t>(mid_y) * w + rb.content_x) * 4u;
        const size_t r_px = (static_cast<size_t>(mid_y) * w + rb.right_bar_x) * 4u;
        CHECK(out_black[l_px + 0u] == 0u && out_black[l_px + 1u] == 0u && out_black[l_px + 2u] == 0u);
        CHECK(out_black[c_px + 0u] > 100u);
        CHECK(out_black[r_px + 0u] == 0u && out_black[r_px + 1u] == 0u && out_black[r_px + 2u] == 0u);

        // CinemaFilmStrip mode: verify seam pixels are FilmNavy (never bleeding video crimson)
        std::vector<uint8_t> out_film;
        const auto rf = player.composite_masked_rgba8(w, h, out_film, vj::media::H4mMaskStyle::CinemaFilmStrip);
        CHECK(rf.content_x == rb.content_x && rf.content_w == rb.content_w);
        CHECK(out_film[l_px + 0u] == 0x1Bu && out_film[l_px + 1u] == 0x20u && out_film[l_px + 2u] == 0x36u);
        CHECK(out_film[r_px + 0u] == 0x1Bu && out_film[r_px + 1u] == 0x20u && out_film[r_px + 2u] == 0x36u);
    }
}

} // namespace

int main() {
    test_h4m_playback_av_sync_and_ima_adpcm();
    test_h4m_4_3_pillarbox_mask_composition();
    test_h4m_multi_gop_streaming_and_pts_drift_clamp();
    test_h4m_start_skip_and_reset();
    test_h4m_odd_resolution_pillarbox_even_alignment();

    if (g_failures != 0) {
        std::fprintf(stderr, "[FAIL] test_h4m_player_and_mask: %d failure(s).\n", g_failures);
        return 1;
    }
    std::printf("[PASS] test_h4m_player_and_mask: all checks passed.\n");
    return 0;
}
