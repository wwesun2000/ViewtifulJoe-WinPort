#include "vj_tas_replay.hpp"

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

void test_rle_recording_binary_and_text_roundtrip() {
    using namespace vj::runtime;

    VjTasRecorder rec;
    TasMovieMetadata meta{};
    meta.game_id          = "GVFJ08";
    meta.video_hz_millihz = 59940u;
    meta.seed             = 0x20030626u;
    meta.description      = "Stage1_VFX_Slow_Mach_Zoom_Demo";
    rec.begin(meta);

    // 1) Neutral idle for 30 frames (recorded one-by-one -> must coalesce into 1 RLE run)
    TasPadFrame neutral{};
    for (int i = 0; i < 30; ++i) {
        rec.record_frame(neutral);
    }

    // 2) VFX Slow (L trigger = 220) + Right Stick Dash + Punch (Y=0x0800) for 45 frames
    TasPadFrame vfx_slow{};
    vfx_slow.buttons   = 0x0800u;
    vfx_slow.l_trigger = 220u;
    vfx_slow.stick_x   = 96;
    vfx_slow.stick_y   = -12;
    rec.record_frames(vfx_slow, 45u);

    // 3) VFX Mach Speed (R trigger = 255) + Zoom (C-Stick down) for 25 frames
    TasPadFrame vfx_mach_zoom{};
    vfx_mach_zoom.buttons   = 0x0400u;
    vfx_mach_zoom.r_trigger = 255u;
    vfx_mach_zoom.c_y       = -100;
    rec.record_frames(vfx_mach_zoom, 25u);

    VJ_CHECK(rec.total_frames() == 100u);
    VJ_CHECK(rec.run_count() == 3u);

    // Binary .vjrec roundtrip
    const auto bin = serialize_vjrec(rec.movie());
    TasMovie decoded{};
    const auto rep = deserialize_vjrec(bin, decoded);
    VJ_CHECK(rep.ok);
    VJ_CHECK(decoded.meta.game_id == "GVFJ08");
    VJ_CHECK(decoded.meta.seed == 0x20030626u);
    VJ_CHECK(decoded.meta.description == meta.description);
    VJ_CHECK(decoded.total_frames == 100u);
    VJ_CHECK(decoded.runs == rec.movie().runs);

    // Human-readable text export/import roundtrip
    const std::string txt = export_vjrec_text(decoded);
    TasMovie from_txt{};
    const auto txt_rep = import_vjrec_text(txt, from_txt);
    VJ_CHECK(txt_rep.ok);
    VJ_CHECK(from_txt.total_frames == 100u);
    VJ_CHECK(from_txt.runs == rec.movie().runs);
    VJ_CHECK(from_txt.meta.game_id == "GVFJ08");
}

void test_frame_exact_playback_seek_and_corruption_rejection() {
    using namespace vj::runtime;

    VjTasRecorder rec;
    rec.begin(TasMovieMetadata{});
    TasPadFrame f0{}; f0.buttons = 0x0001u;
    TasPadFrame f1{}; f1.buttons = 0x0100u; f1.l_trigger = 180u;
    TasPadFrame f2{}; f2.buttons = 0x0200u; f2.r_trigger = 240u;
    rec.record_frames(f0, 10u); // frames 0..9
    rec.record_frames(f1, 20u); // frames 10..29
    rec.record_frames(f2, 5u);  // frames 30..34

    VjTasPlayer player;
    VJ_CHECK(player.load_movie(rec.movie()));
    VJ_CHECK(player.total_frames() == 35u);

    // Sequential frame-exact playback
    for (uint32_t expected = 0u; expected < 35u; ++expected) {
        TasPadFrame cur{};
        uint32_t idx = 999u;
        VJ_CHECK(player.next_frame(cur, idx));
        VJ_CHECK(idx == expected);
        if (expected < 10u) {
            VJ_CHECK(cur == f0);
        } else if (expected < 30u) {
            VJ_CHECK(cur == f1);
        } else {
            VJ_CHECK(cur == f2);
        }
    }
    VJ_CHECK(player.is_finished());

    // Seek-to-frame & random-access peek
    TasPadFrame peeked{};
    VJ_CHECK(player.peek_frame(29u, peeked) && peeked == f1);
    VJ_CHECK(player.peek_frame(30u, peeked) && peeked == f2);
    VJ_CHECK(!player.peek_frame(35u, peeked));

    VJ_CHECK(player.seek(29u));
    TasPadFrame out{};
    uint32_t frame_no = 0u;
    VJ_CHECK(player.next_frame(out, frame_no) && frame_no == 29u && out == f1);
    VJ_CHECK(player.next_frame(out, frame_no) && frame_no == 30u && out == f2);
    VJ_CHECK(!player.seek(36u));

    // Corrupted binary stream rejection: CRC32 bit-flip & truncated buffer
    auto bin = serialize_vjrec(rec.movie());
    bin[10u] ^= 0x01u;
    TasMovie bad{};
    VJ_CHECK(!deserialize_vjrec(bin, bad).ok);

    auto trunc = serialize_vjrec(rec.movie());
    trunc.resize(16u);
    VJ_CHECK(!deserialize_vjrec(trunc, bad).ok);

    // Malformed text import rejection
    VJ_CHECK(!import_vjrec_text("frames=0 btn=0x0001 L=0 R=0 S=0,0 C=0,0\n", bad).ok);
}

} // namespace

int main() {
    test_rle_recording_binary_and_text_roundtrip();
    test_frame_exact_playback_seek_and_corruption_rejection();

    std::cout << "test_tas_replay: passed=" << g_passed
              << " failed=" << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
