#include "runtime/vj_host_audio_master_adapter.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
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

    AudioMasterConfig cfg{};
    cfg.sink_mode = AudioMasterSinkMode::Headless;
    cfg.mix_mode = DspAdpcmMixMode::DolbyProLogicII;
    cfg.subframe_frames = 160u;
    cfg.master_gain = 0.9f;

    VjHostAudioMasterAdapter master(cfg);

    // 1. Start in Headless mode and verify initial state
    std::string err_msg;
    VJ_CHECK(master.start(err_msg));
    VJ_CHECK(master.is_running());
    VJ_CHECK(master.sink_mode() == AudioMasterSinkMode::Headless);
    VJ_CHECK(master.mix_mode() == DspAdpcmMixMode::DolbyProLogicII);
    VJ_CHECK(master.bgm_sequencer().registered_track_count() >= 1u);

    // 2. Start BGM track & register synthetic MIDI track
    VJ_CHECK(master.play_bgm_track("stage00", 0.25f));
    std::vector<SynMidiEvent> midi_events;
    SynMidiEvent note_on{};
    note_on.delta_ticks = 0u;
    note_on.kind = SynMidiEventKind::NoteOn;
    note_on.channel = 0u;
    note_on.data1 = 60u;
    note_on.data2 = 100u;
    midi_events.push_back(note_on);
    SynMidiEvent note_off{};
    note_off.delta_ticks = 240u;
    note_off.kind = SynMidiEventKind::NoteOff;
    note_off.channel = 0u;
    note_off.data1 = 60u;
    midi_events.push_back(note_off);
    master.midi_synth().add_track(midi_events);

    // 3. Configure synthetic ADPCM coefficients & trigger both PCM and ADPCM AX voices
    std::array<int16_t, kDspAdpcmCoeffCount> coeffs{};
    coeffs[0] = 1024;
    coeffs[1] = -256;
    master.adpcm_decoder().configure(coeffs, 0, 0);

    std::vector<uint8_t> adpcm_data(kDspAdpcmFrameBytes * 4u, uint8_t{0x12});
    AxEnvVoiceConfig vcfg{};
    vcfg.priority = 24u;
    vcfg.loop = true;
    vcfg.adsr.attack_ms = 1.0f;
    vcfg.adsr.sustain_level = 0.85f;
    const uint64_t adpcm_handle = master.trigger_adpcm_voice(vcfg, adpcm_data);
    VJ_CHECK(adpcm_handle != 0ull);
    VJ_CHECK(master.adpcm_decoder().state().frames_decoded == 4ull);

    std::vector<float> sine_pcm(320u, 0.0f);
    for (size_t i = 0u; i < sine_pcm.size(); ++i) {
        sine_pcm[i] = 0.55f * std::sin(static_cast<float>(i) * 0.15f);
    }
    const uint64_t pcm_handle = master.trigger_pcm_voice(vcfg, sine_pcm);
    VJ_CHECK(pcm_handle != 0ull);
    VJ_CHECK(master.ax_voices().stats().active_voices == 2u);

    // 4. Run Normal -> Slow -> Mach VFX transitions and check stereo output integrity
    std::vector<float> stereo_buf(cfg.subframe_frames * 2u, 0.0f);

    // Normal phase (6 subframes = 30 ms)
    AudioMasterFrameResult r_norm{};
    for (int i = 0; i < 6; ++i) {
        r_norm = master.step_subframe(kAudioVfxBitNone, stereo_buf);
    }
    VJ_CHECK(r_norm.stereo_frames_rendered == cfg.subframe_frames);
    VJ_CHECK(r_norm.sanitized_nan_inf == 0u);
    VJ_CHECK(r_norm.clipped_samples == 0u);
    VJ_CHECK(r_norm.peak_abs_sample > 0.001f);
    VJ_CHECK(r_norm.peak_abs_sample <= 1.0f);
    VJ_CHECK(std::fabs(r_norm.vfx_pitch_ratio - 1.0f) < 0.05f);

    bool all_finite_norm = true;
    for (float s : stereo_buf) {
        if (!std::isfinite(s) || std::fabs(s) > 1.0f) {
            all_finite_norm = false;
            break;
        }
    }
    VJ_CHECK(all_finite_norm);

    // Slow phase (16 subframes = 80 ms: VFX Slow pitch dilation + LPF + latency guard)
    AudioMasterFrameResult r_slow{};
    for (int i = 0; i < 16; ++i) {
        r_slow = master.step_subframe(kAudioVfxBitSlow, stereo_buf);
    }
    VJ_CHECK(r_slow.vfx_bitmask == kAudioVfxBitSlow);
    VJ_CHECK(r_slow.vfx_pitch_ratio < 0.85f);
    VJ_CHECK(r_slow.bgm_pitch_ratio < 0.85f);
    VJ_CHECK(r_slow.midi_tempo_scale < 0.85f);
    VJ_CHECK(r_slow.latency_decision.vfx_guard_active);
    VJ_CHECK(r_slow.sanitized_nan_inf == 0u);
    VJ_CHECK(r_slow.clipped_samples == 0u);
    VJ_CHECK(r_slow.peak_abs_sample <= 1.0f);

    const AxEnvVoiceSlot* slow_slot = master.ax_voices().find_voice(pcm_handle);
    VJ_CHECK(slow_slot != nullptr && slow_slot->cfg.lpf_enabled);

    // Mach Speed phase (28 subframes = 140 ms: VFX Mach pitch dilation + LPF disabled)
    AudioMasterFrameResult r_mach{};
    for (int i = 0; i < 28; ++i) {
        r_mach = master.step_subframe(kAudioVfxBitMach, stereo_buf);
    }
    VJ_CHECK(r_mach.vfx_bitmask == kAudioVfxBitMach);
    VJ_CHECK(r_mach.vfx_pitch_ratio > 1.15f);
    VJ_CHECK(r_mach.bgm_pitch_ratio > 1.15f);
    VJ_CHECK(r_mach.midi_tempo_scale > 1.15f);
    VJ_CHECK(r_mach.sanitized_nan_inf == 0u);
    VJ_CHECK(r_mach.clipped_samples == 0u);
    VJ_CHECK(r_mach.peak_abs_sample <= 1.0f);

    const AxEnvVoiceSlot* mach_slot = master.ax_voices().find_voice(pcm_handle);
    VJ_CHECK(mach_slot != nullptr && !mach_slot->cfg.lpf_enabled);

    // 5. Verify float -> int16 stereo quantization and Mono/Stereo downmix switching
    std::vector<int16_t> i16_buf(stereo_buf.size(), int16_t{0});
    VjHostAudioMasterAdapter::render_to_i16(stereo_buf, i16_buf);
    bool non_zero_i16 = false;
    for (int16_t v : i16_buf) {
        if (v != 0) {
            non_zero_i16 = true;
            break;
        }
    }
    VJ_CHECK(non_zero_i16);

    master.set_mix_mode(DspAdpcmMixMode::Mono);
    VJ_CHECK(master.mix_mode() == DspAdpcmMixMode::Mono);
    const AudioMasterFrameResult r_mono = master.step_subframe(kAudioVfxBitNone, stereo_buf);
    VJ_CHECK(std::fabs(stereo_buf[0] - stereo_buf[1]) < 1e-5f);
    VJ_CHECK(r_mono.sanitized_nan_inf == 0u);

    // 6. Verify mute ramp, voice release, stats, and clean stop
    master.set_muted(true);
    VJ_CHECK(master.is_muted());
    VJ_CHECK(master.release_voice(pcm_handle));
    VJ_CHECK(master.stop_voice(adpcm_handle));

    const AudioMasterStats st = master.stats();
    VJ_CHECK(st.total_subframes == 51ull);
    VJ_CHECK(st.total_adpcm_frames_decoded == 4ull);
    VJ_CHECK(st.total_nan_inf_sanitized == 0ull);
    VJ_CHECK(st.total_clipped_samples == 0ull);
    VJ_CHECK(st.max_peak_observed <= 1.0f);
    VJ_CHECK(st.aux_a_stats.frames_processed > 0ull);
    VJ_CHECK(st.aux_b_stats.frames_processed > 0ull);

    master.stop();
    VJ_CHECK(!master.is_running());

    std::cout << "test_host_audio_master_adapter: " << g_pass_count
              << " passed, " << g_fail_count << " failed.\n";
    return (g_fail_count == 0) ? 0 : 1;
}
