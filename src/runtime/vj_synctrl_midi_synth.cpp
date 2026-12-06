#include "runtime/vj_synctrl_midi_synth.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

VjSynctrlMidiSynth::VjSynctrlMidiSynth(size_t max_voices, uint16_t ticks_per_quarter_note)
    : tpqn_(ticks_per_quarter_note > 0u ? ticks_per_quarter_note : 480u),
      voices_(max_voices > 0u ? max_voices : 1u) {}

void VjSynctrlMidiSynth::reset() {
    tracks_.clear();
    keygroups_.clear();
    channels_.fill(SynMidiChannelState{});
    for (auto& v : voices_) {
        v = SynMidiActiveVoice{};
    }
    base_tempo_bpm_ = 120.0f;
    tempo_scale_ = 1.0f;
    elapsed_ticks_ = 0.0;
    next_voice_id_ = 1ull;
    events_dispatched_ = 0ull;
    note_ons_ = 0ull;
    note_offs_ = 0ull;
    keygroup_mutes_ = 0ull;
    voice_steals_ = 0ull;
}

bool VjSynctrlMidiSynth::parse_vlq(
    std::span<const uint8_t> bytes,
    size_t& cursor,
    uint32_t& out_val
) noexcept {
    uint32_t acc = 0u;
    for (int i = 0; i < 4; ++i) {
        if (cursor >= bytes.size()) {
            return false;
        }
        const uint8_t b = bytes[cursor++];
        acc = (acc << 7u) | static_cast<uint32_t>(b & 0x7Fu);
        if ((b & 0x80u) == 0u) {
            out_val = acc;
            return true;
        }
    }
    return false;
}

void VjSynctrlMidiSynth::add_track(std::vector<SynMidiEvent> events) {
    SynMidiTrack tr{};
    tr.events = std::move(events);
    if (tr.events.empty()) {
        tr.finished = true;
    } else {
        tr.ticks_until_next = static_cast<double>(tr.events[0].delta_ticks);
    }
    tracks_.push_back(std::move(tr));
}

void VjSynctrlMidiSynth::add_keygroup_rule(const SynMidiKeygroupRule& rule) {
    keygroups_.push_back(rule);
}

void VjSynctrlMidiSynth::set_base_tempo_bpm(float bpm) noexcept {
    base_tempo_bpm_ = std::clamp<float>(bpm, 20.0f, 400.0f);
}

void VjSynctrlMidiSynth::set_tempo_scale(float scale) noexcept {
    tempo_scale_ = std::clamp<float>(scale, 0.1f, 4.0f);
}

void VjSynctrlMidiSynth::set_channel_pitch_bend_range(uint8_t channel, float semitones) noexcept {
    const uint8_t ch = channel & 0x0Fu;
    channels_[ch].pitch_bend_range_semitones = std::clamp<float>(semitones, 0.0f, 24.0f);
    refresh_channel_voice_pitches(ch);
}

float VjSynctrlMidiSynth::channel_pitch_bend_ratio(uint8_t channel) const noexcept {
    const auto& ch = channels_[channel & 0x0Fu];
    const float norm = (static_cast<float>(ch.pitch_bend_raw) - static_cast<float>(kSynMidiPitchBendCenter)) /
                       static_cast<float>(kSynMidiPitchBendCenter);
    const float semi = norm * ch.pitch_bend_range_semitones;
    return std::pow(2.0f, semi / 12.0f);
}

const SynMidiChannelState& VjSynctrlMidiSynth::channel_state(uint8_t channel) const noexcept {
    return channels_[channel & 0x0Fu];
}

uint8_t VjSynctrlMidiSynth::resolve_exclusive_group(uint8_t channel, uint8_t note) const noexcept {
    for (const auto& rule : keygroups_) {
        if (rule.channel == channel && note >= rule.key_lo && note <= rule.key_hi) {
            return rule.exclusive_group;
        }
    }
    return 0u;
}

void VjSynctrlMidiSynth::refresh_channel_voice_pitches(uint8_t channel) noexcept {
    const float ratio = channel_pitch_bend_ratio(channel);
    for (auto& v : voices_) {
        if (v.active && v.channel == channel) {
            v.effective_pitch_ratio = ratio;
        }
    }
}

void VjSynctrlMidiSynth::handle_note_on(uint8_t channel, uint8_t note, uint8_t velocity) {
    if (velocity == 0u) {
        handle_note_off(channel, note);
        return;
    }
    const uint8_t ch = channel & 0x0Fu;
    const uint8_t grp = resolve_exclusive_group(ch, note);

    if (grp != 0u) {
        for (auto& v : voices_) {
            if (v.active && v.channel == ch && v.exclusive_group == grp) {
                v.active = false;
                v.releasing = false;
                keygroup_mutes_ += 1ull;
            }
        }
    }

    size_t slot_idx = voices_.size();
    for (size_t i = 0u; i < voices_.size(); ++i) {
        if (!voices_[i].active) {
            slot_idx = i;
            break;
        }
    }

    if (slot_idx == voices_.size()) {
        // Steal oldest releasing voice, else oldest active voice.
        slot_idx = 0u;
        for (size_t i = 1u; i < voices_.size(); ++i) {
            if (voices_[i].releasing != voices_[slot_idx].releasing) {
                if (voices_[i].releasing) slot_idx = i;
            } else if (voices_[i].voice_id < voices_[slot_idx].voice_id) {
                slot_idx = i;
            }
        }
        voice_steals_ += 1ull;
    }

    auto& v = voices_[slot_idx];
    v.active = true;
    v.releasing = false;
    v.voice_id = next_voice_id_++;
    v.channel = ch;
    v.note = note;
    v.velocity = velocity;
    v.exclusive_group = grp;
    v.effective_pitch_ratio = channel_pitch_bend_ratio(ch);
    note_ons_ += 1ull;
}

void VjSynctrlMidiSynth::handle_note_off(uint8_t channel, uint8_t note) {
    const uint8_t ch = channel & 0x0Fu;
    for (auto& v : voices_) {
        if (v.active && v.channel == ch && v.note == note) {
            v.active = false;
            v.releasing = false;
            note_offs_ += 1ull;
        }
    }
}

void VjSynctrlMidiSynth::dispatch_event(const SynMidiEvent& ev) {
    const uint8_t ch = ev.channel & 0x0Fu;
    events_dispatched_ += 1ull;
    switch (ev.kind) {
        case SynMidiEventKind::NoteOn:
            handle_note_on(ch, ev.data1, ev.data2);
            break;
        case SynMidiEventKind::NoteOff:
            handle_note_off(ch, ev.data1);
            break;
        case SynMidiEventKind::ControlChange:
            if (ev.data1 == 1u) {
                channels_[ch].modulation = ev.data2;
            } else if (ev.data1 == 7u) {
                channels_[ch].volume = ev.data2;
            } else if (ev.data1 == 10u) {
                channels_[ch].pan = ev.data2;
            }
            break;
        case SynMidiEventKind::ProgramChange:
            channels_[ch].program = ev.data1;
            break;
        case SynMidiEventKind::PitchBend:
            channels_[ch].pitch_bend_raw = (ev.pitch_bend > 16383u) ? 16383u : ev.pitch_bend;
            refresh_channel_voice_pitches(ch);
            break;
        case SynMidiEventKind::SetTempo:
            set_base_tempo_bpm(ev.tempo_bpm);
            break;
        case SynMidiEventKind::EndOfTrack:
            break;
    }
}

size_t VjSynctrlMidiSynth::advance_ms(double dt_ms) {
    if (dt_ms <= 0.0) {
        return 0u;
    }
    const double eff_bpm = static_cast<double>(base_tempo_bpm_) * static_cast<double>(tempo_scale_);
    const double dt_ticks = dt_ms * (eff_bpm / 60000.0) * static_cast<double>(tpqn_);
    elapsed_ticks_ += dt_ticks;

    size_t dispatched_now = 0u;
    for (auto& tr : tracks_) {
        if (tr.finished) {
            continue;
        }
        double rem = dt_ticks;
        while (!tr.finished && tr.cursor < tr.events.size()) {
            if (rem + 1e-9 < tr.ticks_until_next) {
                tr.ticks_until_next -= rem;
                break;
            }
            rem -= tr.ticks_until_next;
            const auto& ev = tr.events[tr.cursor++];
            dispatch_event(ev);
            ++dispatched_now;
            if (ev.kind == SynMidiEventKind::EndOfTrack || tr.cursor >= tr.events.size()) {
                tr.finished = true;
                break;
            }
            tr.ticks_until_next = static_cast<double>(tr.events[tr.cursor].delta_ticks);
        }
    }
    return dispatched_now;
}

bool VjSynctrlMidiSynth::all_tracks_finished() const noexcept {
    for (const auto& tr : tracks_) {
        if (!tr.finished) return false;
    }
    return true;
}

SynMidiStats VjSynctrlMidiSynth::stats() const noexcept {
    size_t act = 0u;
    for (const auto& v : voices_) {
        if (v.active) ++act;
    }
    return SynMidiStats{
        events_dispatched_,
        note_ons_,
        note_offs_,
        keygroup_mutes_,
        voice_steals_,
        act,
        elapsed_ticks_
    };
}

} // namespace vj::runtime
