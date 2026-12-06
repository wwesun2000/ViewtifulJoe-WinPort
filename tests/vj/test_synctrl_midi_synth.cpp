#include "runtime/vj_synctrl_midi_synth.hpp"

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

void test_vlq_and_multitrack_sync() {
    using namespace vj::runtime;
    // VLQ decoding: 0x81 0x40 -> (1 << 7) | 0x40 = 192
    const uint8_t vlq_bytes[3] = {0x81u, 0x40u, 0x7Fu};
    size_t cur = 0u;
    uint32_t v1 = 0u, v2 = 0u;
    CHECK(VjSynctrlMidiSynth::parse_vlq(vlq_bytes, cur, v1));
    CHECK(v1 == 192u && cur == 2u);
    CHECK(VjSynctrlMidiSynth::parse_vlq(vlq_bytes, cur, v2));
    CHECK(v2 == 127u && cur == 3u);

    // 120 BPM, 480 TPQN -> 1 quarter note = 500 ms = 480 ticks
    VjSynctrlMidiSynth synth(4u, 480u);
    synth.set_base_tempo_bpm(120.0f);

    // Track 0: NoteOn C4 at tick 0, NoteOff C4 at tick 480
    std::vector<SynMidiEvent> t0 = {
        {0u,   SynMidiEventKind::NoteOn,  0u, 60u, 100u, kSynMidiPitchBendCenter, 120.0f},
        {480u, SynMidiEventKind::NoteOff, 0u, 60u, 0u,   kSynMidiPitchBendCenter, 120.0f},
        {0u,   SynMidiEventKind::EndOfTrack, 0u, 0u, 0u, kSynMidiPitchBendCenter, 120.0f}
    };
    // Track 1: NoteOn E4 at tick 240 (250 ms), NoteOff E4 at tick 480 (500 ms)
    std::vector<SynMidiEvent> t1 = {
        {240u, SynMidiEventKind::NoteOn,  1u, 64u, 90u, kSynMidiPitchBendCenter, 120.0f},
        {240u, SynMidiEventKind::NoteOff, 1u, 64u, 0u,  kSynMidiPitchBendCenter, 120.0f},
        {0u,   SynMidiEventKind::EndOfTrack, 1u, 0u, 0u, kSynMidiPitchBendCenter, 120.0f}
    };

    synth.add_track(t0);
    synth.add_track(t1);

    // At 100 ms (96 ticks): only Track 0 NoteOn has fired
    CHECK(synth.advance_ms(100.0) == 1u);
    CHECK(synth.stats().active_voices == 1u);
    CHECK(!synth.all_tracks_finished());

    // Advance 200 ms -> total 300 ms (288 ticks): Track 1 NoteOn fires
    CHECK(synth.advance_ms(200.0) == 1u);
    CHECK(synth.stats().active_voices == 2u);

    // Advance 200 ms -> total 500 ms (480 ticks): both NoteOffs + EndOfTrack fire
    CHECK(synth.advance_ms(200.0) == 4u);
    CHECK(synth.stats().active_voices == 0u);
    CHECK(synth.stats().note_ons == 2ull && synth.stats().note_offs == 2ull);
    CHECK(synth.all_tracks_finished());
}

void test_pitch_bend_keygroup_and_slow_tempo_dilation() {
    using namespace vj::runtime;
    VjSynctrlMidiSynth synth(4u, 480u);
    synth.set_base_tempo_bpm(120.0f);
    synth.set_channel_pitch_bend_range(0u, 12.0f); // +/- 1 octave

    // Keygroup exclusive group 1 on channel 9 (percussion hi-hat notes 42..46)
    synth.add_keygroup_rule(SynMidiKeygroupRule{9u, 42u, 46u, 1u});

    // Slow VFX: 0.5x tempo scale -> 480 ticks now takes 1000 ms instead of 500 ms!
    synth.set_tempo_scale(0.5f);

    std::vector<SynMidiEvent> tr = {
        {0u,   SynMidiEventKind::NoteOn,        0u, 60u, 110u, kSynMidiPitchBendCenter, 120.0f},
        {0u,   SynMidiEventKind::PitchBend,     0u, 0u,  0u,   16383u,                  120.0f}, // +1 octave (~2.0x)
        {0u,   SynMidiEventKind::ControlChange, 0u, 1u,  96u,  kSynMidiPitchBendCenter, 120.0f}, // mod wheel
        {0u,   SynMidiEventKind::NoteOn,        9u, 42u, 100u, kSynMidiPitchBendCenter, 120.0f},
        {240u, SynMidiEventKind::NoteOn,        9u, 46u, 100u, kSynMidiPitchBendCenter, 120.0f}, // mutes note 42!
        {240u, SynMidiEventKind::EndOfTrack,    0u, 0u,  0u,   kSynMidiPitchBendCenter, 120.0f}
    };
    synth.add_track(tr);

    // At 250 ms under 0.5x Slow tempo = 120 ticks -> only tick-0 events have fired
    CHECK(synth.advance_ms(250.0) == 4u);
    CHECK(synth.stats().active_voices == 2u);
    CHECK(synth.stats().keygroup_mutes == 0ull);
    CHECK(synth.channel_state(0u).modulation == 96u);
    CHECK(std::fabs(synth.channel_pitch_bend_ratio(0u) - 2.0f) < 0.01f);

    // Check active voice on channel 0 picked up ~2.0x pitch bend ratio
    bool found_bent_voice = false;
    for (const auto& v : synth.voices()) {
        if (v.active && v.channel == 0u && std::fabs(v.effective_pitch_ratio - 2.0f) < 0.01f) {
            found_bent_voice = true;
        }
    }
    CHECK(found_bent_voice);

    // Advance another 300 ms (total 550 ms -> 264 ticks): tick-240 hi-hat fires and mutes note 42
    CHECK(synth.advance_ms(300.0) == 1u);
    CHECK(synth.stats().keygroup_mutes == 1ull);
    CHECK(synth.stats().active_voices == 2u); // ch0 note 60 + ch9 note 46
    CHECK(!synth.all_tracks_finished());

    // Advance 500 ms -> total 1050 ms (> 480 ticks): finishes track
    CHECK(synth.advance_ms(500.0) == 1u);
    CHECK(synth.all_tracks_finished());
}

} // namespace

int main() {
    test_vlq_and_multitrack_sync();
    test_pitch_bend_keygroup_and_slow_tempo_dilation();

    std::cout << "VjSynctrlMidiSynth tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return (g_failed == 0) ? 0 : 1;
}
