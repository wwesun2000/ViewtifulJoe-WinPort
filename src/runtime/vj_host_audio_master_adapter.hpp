#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified Host Audio Master Adapter
// Orchestrates .bkr/.sbb BGM sequencing, 64-voice AX ADSR/LPF, Aux-A/B reverb,
// GC DSP-ADPCM decoding, Slow/Mach/Zoom VFX pitch dilation, Mono/Stereo/DPLII
// downmix, synctrl MIDI tempo scaling, and WASAPI latency tuning.
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include "runtime/vj_audio_latency_tuner.hpp"
#include "runtime/vj_audio_pipeline.hpp"
#include "runtime/vj_audio_vfx_sync.hpp"
#include "runtime/vj_ax_aux_reverb_dsp.hpp"
#include "runtime/vj_ax_voice_envelope_lpf.hpp"
#include "runtime/vj_bkr_sbb_stream_sequencer.hpp"
#include "runtime/vj_dsp_adpcm_decoder.hpp"
#include "runtime/vj_synctrl_midi_synth.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

enum class AudioMasterSinkMode : uint8_t {
    Headless = 0u,
    Live     = 1u
};

struct AudioMasterConfig {
    AudioMasterSinkMode sink_mode                   = AudioMasterSinkMode::Headless;
    uint32_t            dsp_rate_hz                 = kAxEnvDefaultSampleRate; // 32000 Hz
    uint32_t            output_rate_hz              = 48000u;
    uint32_t            subframe_frames             = 160u;                    // 5 ms @ 32 kHz
    DspAdpcmMixMode     mix_mode                    = DspAdpcmMixMode::DolbyProLogicII;
    AxAuxReverbParams   aux_a_params{};
    AxAuxReverbParams   aux_b_params{};
    AudLatConfig        latency_cfg{};
    AudioVfxSyncConfig  vfx_sync_cfg{};
    float               master_gain                 = 1.0f;
    float               slow_lpf_cutoff_hz          = 3200.0f;
    bool                register_default_bgm_tracks = true;
};

struct AudioMasterFrameResult {
    uint64_t           subframes_processed    = 0ull;
    uint32_t           vfx_bitmask            = kAudioVfxBitNone;
    float              vfx_pitch_ratio        = 1.0f;
    float              bgm_pitch_ratio        = 1.0f;
    float              midi_tempo_scale       = 1.0f;
    size_t             stereo_frames_rendered = 0u;
    float              peak_abs_sample        = 0.0f;
    uint32_t           sanitized_nan_inf      = 0u;
    uint32_t           clipped_samples        = 0u;
    AudLatDecision     latency_decision{};
    BkrSeqStepSnapshot bgm_snapshot{};
    AudioVfxStepReport vfx_sync_report{};
};

struct AudioMasterStats {
    AudioMasterSinkMode     sink_mode                  = AudioMasterSinkMode::Headless;
    bool                    running                    = false;
    uint64_t                total_subframes            = 0ull;
    uint64_t                total_adpcm_frames_decoded = 0ull;
    uint64_t                total_nan_inf_sanitized    = 0ull;
    uint64_t                total_clipped_samples      = 0ull;
    float                   max_peak_observed          = 0.0f;
    DspAdpcmMixMode         mix_mode                   = DspAdpcmMixMode::DolbyProLogicII;
    AxEnvStealStats         ax_voice_stats{};
    AxAuxBusStats           aux_a_stats{};
    AxAuxBusStats           aux_b_stats{};
    SynMidiStats            midi_stats{};
    AudLatStats             latency_stats{};
    AudioVfxSyncDiagnostics vfx_sync_diag{};
};

class VjHostAudioMasterAdapter {
public:
    explicit VjHostAudioMasterAdapter(const AudioMasterConfig& cfg = AudioMasterConfig{});
    ~VjHostAudioMasterAdapter();

    VjHostAudioMasterAdapter(const VjHostAudioMasterAdapter&) = delete;
    VjHostAudioMasterAdapter& operator=(const VjHostAudioMasterAdapter&) = delete;

    // Starts / stops the master audio stack (Headless or Live sink mode).
    bool start(std::string& err_msg);
    void stop() noexcept;
    void reset();

    void set_sink_mode(AudioMasterSinkMode mode) noexcept { sink_mode_ = mode; }
    [[nodiscard]] AudioMasterSinkMode sink_mode() const noexcept { return sink_mode_; }
    [[nodiscard]] bool is_running() const noexcept { return running_; }

    void set_mix_mode(DspAdpcmMixMode mode) noexcept { mix_mode_ = mode; }
    [[nodiscard]] DspAdpcmMixMode mix_mode() const noexcept { return mix_mode_; }

    void set_master_gain(float gain) noexcept;
    [[nodiscard]] float master_gain() const noexcept { return master_gain_; }

    void set_muted(bool muted) noexcept;
    [[nodiscard]] bool is_muted() const noexcept { return vfx_sync_.is_muted(); }

    // BGM sequencer controls
    bool play_bgm_track(const std::string& track_id, float crossfade_sec = 0.0f);
    void stop_bgm();

    // 64-voice AX PCM & DSP-ADPCM voice controls
    [[nodiscard]] uint64_t trigger_pcm_voice(
        const AxEnvVoiceConfig& cfg,
        std::span<const float> pcm_samples,
        bool* out_stole = nullptr
    );
    [[nodiscard]] uint64_t trigger_adpcm_voice(
        const AxEnvVoiceConfig& cfg,
        std::span<const uint8_t> adpcm_bytes,
        bool* out_stole = nullptr
    );
    bool release_voice(uint64_t handle) noexcept;
    bool stop_voice(uint64_t handle) noexcept;

    // Orchestrates one audio subframe across BGM, MIDI, 64-voice AX ADSR/LPF,
    // Aux-A/B reverb, VFX pitch dilation, DPLII downmix, soft-clipping, and latency tuning.
    AudioMasterFrameResult step_subframe(
        uint32_t vfx_bitmask,
        std::span<float> out_interleaved_lr,
        float buffered_ms = 12.0f,
        float host_frame_ms = 16.667f,
        bool had_underrun = false,
        bool had_overrun = false
    );

    static void render_to_i16(
        std::span<const float> src_lr,
        std::span<int16_t> dst_i16
    ) noexcept;

    // Subsystem accessors
    [[nodiscard]] VjAudioPipeline& pipeline() noexcept { return pipeline_; }
    [[nodiscard]] const VjAudioPipeline& pipeline() const noexcept { return pipeline_; }

    [[nodiscard]] VjAudioVfxSync& vfx_sync() noexcept { return vfx_sync_; }
    [[nodiscard]] const VjAudioVfxSync& vfx_sync() const noexcept { return vfx_sync_; }

    [[nodiscard]] VjBkrSbbStreamSequencer& bgm_sequencer() noexcept { return bgm_seq_; }
    [[nodiscard]] const VjBkrSbbStreamSequencer& bgm_sequencer() const noexcept { return bgm_seq_; }

    [[nodiscard]] VjAxAuxReverbDsp& aux_reverb() noexcept { return aux_reverb_; }
    [[nodiscard]] const VjAxAuxReverbDsp& aux_reverb() const noexcept { return aux_reverb_; }

    [[nodiscard]] VjAxVoiceEnvelopeLpf& ax_voices() noexcept { return ax_voices_; }
    [[nodiscard]] const VjAxVoiceEnvelopeLpf& ax_voices() const noexcept { return ax_voices_; }

    [[nodiscard]] VjSynctrlMidiSynth& midi_synth() noexcept { return midi_synth_; }
    [[nodiscard]] const VjSynctrlMidiSynth& midi_synth() const noexcept { return midi_synth_; }

    [[nodiscard]] VjAudioLatencyTuner& latency_tuner() noexcept { return latency_tuner_; }
    [[nodiscard]] const VjAudioLatencyTuner& latency_tuner() const noexcept { return latency_tuner_; }

    [[nodiscard]] VjDspAdpcmDecoder& adpcm_decoder() noexcept { return adpcm_decoder_; }
    [[nodiscard]] const VjDspAdpcmDecoder& adpcm_decoder() const noexcept { return adpcm_decoder_; }

    [[nodiscard]] AudioMasterStats stats() const noexcept;

private:
    static AudioPipelineConfig make_pipeline_config(const AudioMasterConfig& cfg) noexcept;
    static BkrSeqVfxMode bkr_mode_from_vfx_mask(uint32_t vfx_bitmask) noexcept;
    void apply_vfx_to_active_voices(uint32_t vfx_bitmask, float pitch_ratio) noexcept;

    AudioMasterConfig       cfg_{};
    AudioMasterSinkMode     sink_mode_  = AudioMasterSinkMode::Headless;
    DspAdpcmMixMode         mix_mode_   = DspAdpcmMixMode::DolbyProLogicII;
    float                   master_gain_ = 1.0f;
    bool                    running_    = false;
    uint32_t                last_vfx_bitmask_ = kAudioVfxBitNone;

    VjAudioPipeline         pipeline_;
    VjAudioVfxSync          vfx_sync_;
    VjBkrSbbStreamSequencer bgm_seq_{};
    VjAxAuxReverbDsp        aux_reverb_;
    VjAxVoiceEnvelopeLpf    ax_voices_;
    VjSynctrlMidiSynth      midi_synth_{};
    VjAudioLatencyTuner     latency_tuner_;
    VjDspAdpcmDecoder       adpcm_decoder_{};

    std::vector<uint64_t>   tracked_voice_handles_{};
    std::vector<int16_t>    adpcm_i16_scratch_{};
    std::vector<float>      adpcm_f32_scratch_{};
    std::vector<float>      pipeline_lr_scratch_{};
    std::vector<float>      ax_mono_scratch_{};
    std::vector<float>      aux_a_l_scratch_{};
    std::vector<float>      aux_a_r_scratch_{};
    std::vector<float>      aux_b_l_scratch_{};
    std::vector<float>      aux_b_r_scratch_{};

    uint64_t                total_subframes_         = 0ull;
    uint64_t                total_nan_inf_sanitized_ = 0ull;
    uint64_t                total_clipped_samples_   = 0ull;
    float                   max_peak_observed_       = 0.0f;
};

} // namespace vj::runtime
