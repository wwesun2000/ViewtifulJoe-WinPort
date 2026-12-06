#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin synctrl MIDI Sequence Track
// Player, Keygroup Polyphony Allocator & VFX Tempo Scaler
// Standalone C++20; uses distinct SynMidi* identifiers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr size_t kSynMidiChannelCount = 16u;
inline constexpr size_t kSynMidiDefaultMaxVoices = 32u;
inline constexpr uint16_t kSynMidiPitchBendCenter = 8192u;

enum class SynMidiEventKind : uint8_t {
    NoteOff = 0u,
    NoteOn,
    ControlChange,
    ProgramChange,
    PitchBend,
    SetTempo,
    EndOfTrack
};

struct SynMidiEvent {
    uint32_t delta_ticks = 0u;
    SynMidiEventKind kind = SynMidiEventKind::NoteOn;
    uint8_t channel = 0u;
    uint8_t data1 = 0u;          // note / cc / program
    uint8_t data2 = 0u;          // velocity / cc value
    uint16_t pitch_bend = kSynMidiPitchBendCenter; // 14-bit [0..16383]
    float tempo_bpm = 120.0f;    // for SetTempo
};

struct SynMidiTrack {
    std::vector<SynMidiEvent> events;
    size_t cursor = 0u;
    double ticks_until_next = 0.0;
    bool finished = false;
};

struct SynMidiKeygroupRule {
    uint8_t channel = 0u;
    uint8_t key_lo = 0u;
    uint8_t key_hi = 127u;
    uint8_t exclusive_group = 0u; // 0 = polyphonic, >0 = mute other voices in same group
};

struct SynMidiChannelState {
    uint8_t program = 0u;
    uint8_t volume = 100u;
    uint8_t pan = 64u;
    uint8_t modulation = 0u;
    uint16_t pitch_bend_raw = kSynMidiPitchBendCenter;
    float pitch_bend_range_semitones = 2.0f;
};

struct SynMidiActiveVoice {
    bool active = false;
    bool releasing = false;
    uint64_t voice_id = 0ull;
    uint8_t channel = 0u;
    uint8_t note = 0u;
    uint8_t velocity = 0u;
    uint8_t exclusive_group = 0u;
    float effective_pitch_ratio = 1.0f;
};

struct SynMidiStats {
    uint64_t events_dispatched = 0ull;
    uint64_t note_ons = 0ull;
    uint64_t note_offs = 0ull;
    uint64_t keygroup_mutes = 0ull;
    uint64_t voice_steals = 0ull;
    size_t active_voices = 0u;
    double elapsed_ticks = 0.0;
};

class VjSynctrlMidiSynth {
public:
    explicit VjSynctrlMidiSynth(
        size_t max_voices = kSynMidiDefaultMaxVoices,
        uint16_t ticks_per_quarter_note = 480u
    );

    void reset();

    // Parses a MIDI Variable-Length Quantity (VLQ) from raw bytes.
    [[nodiscard]] static bool parse_vlq(
        std::span<const uint8_t> bytes,
        size_t& cursor,
        uint32_t& out_val
    ) noexcept;

    void add_track(std::vector<SynMidiEvent> events);
    void add_keygroup_rule(const SynMidiKeygroupRule& rule);

    void set_base_tempo_bpm(float bpm) noexcept;
    [[nodiscard]] float base_tempo_bpm() const noexcept { return base_tempo_bpm_; }

    void set_tempo_scale(float scale) noexcept; // e.g. 0.5f for Slow VFX, 1.5f for Mach Speed
    [[nodiscard]] float tempo_scale() const noexcept { return tempo_scale_; }

    void set_channel_pitch_bend_range(uint8_t channel, float semitones) noexcept;
    [[nodiscard]] float channel_pitch_bend_ratio(uint8_t channel) const noexcept;
    [[nodiscard]] const SynMidiChannelState& channel_state(uint8_t channel) const noexcept;

    // Advances all tracks deterministically by dt_ms milliseconds.
    size_t advance_ms(double dt_ms);

    [[nodiscard]] bool all_tracks_finished() const noexcept;
    [[nodiscard]] const std::vector<SynMidiActiveVoice>& voices() const noexcept { return voices_; }
    [[nodiscard]] SynMidiStats stats() const noexcept;

private:
    void dispatch_event(const SynMidiEvent& ev);
    uint8_t resolve_exclusive_group(uint8_t channel, uint8_t note) const noexcept;
    void handle_note_on(uint8_t channel, uint8_t note, uint8_t velocity);
    void handle_note_off(uint8_t channel, uint8_t note);
    void refresh_channel_voice_pitches(uint8_t channel) noexcept;

    uint16_t tpqn_ = 480u;
    float base_tempo_bpm_ = 120.0f;
    float tempo_scale_ = 1.0f;
    double elapsed_ticks_ = 0.0;
    uint64_t next_voice_id_ = 1ull;

    std::vector<SynMidiTrack> tracks_;
    std::vector<SynMidiKeygroupRule> keygroups_;
    std::array<SynMidiChannelState, kSynMidiChannelCount> channels_{};
    std::vector<SynMidiActiveVoice> voices_;

    uint64_t events_dispatched_ = 0ull;
    uint64_t note_ons_ = 0ull;
    uint64_t note_offs_ = 0ull;
    uint64_t keygroup_mutes_ = 0ull;
    uint64_t voice_steals_ = 0ull;
};

} // namespace vj::runtime
