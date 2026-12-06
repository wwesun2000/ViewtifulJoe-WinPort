#include "runtime/vj_host_audio_master_adapter.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

AudioPipelineConfig VjHostAudioMasterAdapter::make_pipeline_config(const AudioMasterConfig& cfg) noexcept {
    AudioPipelineConfig pcfg{};
    pcfg.dsp_rate_hz = (cfg.dsp_rate_hz > 0u) ? cfg.dsp_rate_hz : kAxEnvDefaultSampleRate;
    pcfg.output_rate_hz = (cfg.output_rate_hz > 0u) ? cfg.output_rate_hz : 48000u;
    pcfg.dsp_subframe_frames = (cfg.subframe_frames > 0u) ? cfg.subframe_frames : 160u;
    pcfg.enable_aux_b = true;
    pcfg.enable_limiter = true;
    return pcfg;
}

BkrSeqVfxMode VjHostAudioMasterAdapter::bkr_mode_from_vfx_mask(uint32_t vfx_bitmask) noexcept {
    if ((vfx_bitmask & kAudioVfxBitSlow) != 0u) {
        return BkrSeqVfxMode::Slow;
    }
    if ((vfx_bitmask & kAudioVfxBitMach) != 0u) {
        return BkrSeqVfxMode::MachSpeed;
    }
    if ((vfx_bitmask & kAudioVfxBitZoom) != 0u) {
        return BkrSeqVfxMode::Zoom;
    }
    return BkrSeqVfxMode::Normal;
}

VjHostAudioMasterAdapter::VjHostAudioMasterAdapter(const AudioMasterConfig& cfg)
    : cfg_(cfg),
      sink_mode_(cfg.sink_mode),
      mix_mode_(cfg.mix_mode),
      master_gain_(std::clamp<float>(cfg.master_gain, 0.0f, 2.0f)),
      pipeline_(make_pipeline_config(cfg)),
      vfx_sync_(pipeline_, cfg.vfx_sync_cfg),
      aux_reverb_((cfg.dsp_rate_hz > 0u) ? cfg.dsp_rate_hz : kAxEnvDefaultSampleRate),
      ax_voices_(kAxEnvDefaultMaxVoices, (cfg.dsp_rate_hz > 0u) ? cfg.dsp_rate_hz : kAxEnvDefaultSampleRate),
      latency_tuner_(cfg.latency_cfg) {
    aux_reverb_.configure_bus(AxAuxBusId::AuxA, cfg_.aux_a_params);
    aux_reverb_.configure_bus(AxAuxBusId::AuxB, cfg_.aux_b_params);
    if (cfg_.register_default_bgm_tracks) {
        bgm_seq_.register_default_stage_tracks();
    }
}

VjHostAudioMasterAdapter::~VjHostAudioMasterAdapter() {
    stop();
}

bool VjHostAudioMasterAdapter::start(std::string& err_msg) {
    err_msg.clear();
    if (running_) {
        return true;
    }
    if (!pipeline_.start(err_msg)) {
        if (sink_mode_ == AudioMasterSinkMode::Headless) {
            // Headless mode still permits deterministic DSP mixing even if host device is absent.
            err_msg.clear();
            running_ = true;
            return true;
        }
        return false;
    }
    running_ = true;
    return true;
}

void VjHostAudioMasterAdapter::stop() noexcept {
    if (running_) {
        pipeline_.stop();
        running_ = false;
    }
}

void VjHostAudioMasterAdapter::reset() {
    pipeline_.reset();
    vfx_sync_.reset();
    bgm_seq_.reset();
    if (cfg_.register_default_bgm_tracks) {
        bgm_seq_.register_default_stage_tracks();
    }
    aux_reverb_.reset();
    aux_reverb_.configure_bus(AxAuxBusId::AuxA, cfg_.aux_a_params);
    aux_reverb_.configure_bus(AxAuxBusId::AuxB, cfg_.aux_b_params);
    ax_voices_.reset();
    midi_synth_.reset();
    latency_tuner_.reset();
    adpcm_decoder_.reset();

    tracked_voice_handles_.clear();
    last_vfx_bitmask_ = kAudioVfxBitNone;
    total_subframes_ = 0ull;
    total_nan_inf_sanitized_ = 0ull;
    total_clipped_samples_ = 0ull;
    max_peak_observed_ = 0.0f;
}

void VjHostAudioMasterAdapter::set_master_gain(float gain) noexcept {
    if (!std::isfinite(gain)) {
        return;
    }
    master_gain_ = std::clamp<float>(gain, 0.0f, 2.0f);
    pipeline_.set_master_volume(std::clamp<float>(master_gain_, 0.0f, 1.0f));
}

void VjHostAudioMasterAdapter::set_muted(bool muted) noexcept {
    vfx_sync_.set_muted(muted);
    pipeline_.set_muted(muted);
}

bool VjHostAudioMasterAdapter::play_bgm_track(const std::string& track_id, float crossfade_sec) {
    return bgm_seq_.play_track(track_id, crossfade_sec);
}

void VjHostAudioMasterAdapter::stop_bgm() {
    bgm_seq_.stop();
}

uint64_t VjHostAudioMasterAdapter::trigger_pcm_voice(
    const AxEnvVoiceConfig& cfg,
    std::span<const float> pcm_samples,
    bool* out_stole
) {
    const uint64_t handle = ax_voices_.acquire_voice(cfg, pcm_samples, out_stole);
    if (handle != 0ull) {
        tracked_voice_handles_.push_back(handle);
    }
    return handle;
}

uint64_t VjHostAudioMasterAdapter::trigger_adpcm_voice(
    const AxEnvVoiceConfig& cfg,
    std::span<const uint8_t> adpcm_bytes,
    bool* out_stole
) {
    adpcm_i16_scratch_.clear();
    const size_t frames = adpcm_decoder_.decode_frames(adpcm_bytes, adpcm_i16_scratch_);
    if (frames == 0u || adpcm_i16_scratch_.empty()) {
        if (out_stole != nullptr) {
            *out_stole = false;
        }
        return 0ull;
    }

    adpcm_f32_scratch_.resize(adpcm_i16_scratch_.size());
    constexpr float kInvI16Scale = 1.0f / 32768.0f;
    for (size_t i = 0u; i < adpcm_i16_scratch_.size(); ++i) {
        adpcm_f32_scratch_[i] = static_cast<float>(adpcm_i16_scratch_[i]) * kInvI16Scale;
    }
    return trigger_pcm_voice(cfg, adpcm_f32_scratch_, out_stole);
}

bool VjHostAudioMasterAdapter::release_voice(uint64_t handle) noexcept {
    return ax_voices_.trigger_release(handle);
}

bool VjHostAudioMasterAdapter::stop_voice(uint64_t handle) noexcept {
    return ax_voices_.stop_voice(handle);
}

void VjHostAudioMasterAdapter::apply_vfx_to_active_voices(
    uint32_t vfx_bitmask,
    float pitch_ratio
) noexcept {
    const bool slow_lpf = (vfx_bitmask & kAudioVfxBitSlow) != 0u;
    size_t write_idx = 0u;
    for (size_t i = 0u; i < tracked_voice_handles_.size(); ++i) {
        const uint64_t h = tracked_voice_handles_[i];
        const AxEnvVoiceSlot* slot = ax_voices_.find_voice(h);
        if (slot != nullptr && slot->active) {
            (void)ax_voices_.set_voice_pitch(h, pitch_ratio);
            (void)ax_voices_.set_voice_lpf(h, slow_lpf, cfg_.slow_lpf_cutoff_hz);
            tracked_voice_handles_[write_idx++] = h;
        }
    }
    tracked_voice_handles_.resize(write_idx);
}

AudioMasterFrameResult VjHostAudioMasterAdapter::step_subframe(
    uint32_t vfx_bitmask,
    std::span<float> out_interleaved_lr,
    float buffered_ms,
    float host_frame_ms,
    bool had_underrun,
    bool had_overrun
) {
    AudioMasterFrameResult res{};
    res.vfx_bitmask = vfx_bitmask;

    if (vfx_bitmask != last_vfx_bitmask_) {
        latency_tuner_.notify_vfx_transition(20u);
        last_vfx_bitmask_ = vfx_bitmask;
    }

    const uint32_t dsp_rate = (cfg_.dsp_rate_hz > 0u) ? cfg_.dsp_rate_hz : kAxEnvDefaultSampleRate;
    const size_t max_out_frames = out_interleaved_lr.size() / 2u;
    const size_t subframe_frames = (max_out_frames > 0u)
        ? std::min<size_t>(max_out_frames, static_cast<size_t>(cfg_.subframe_frames > 0u ? cfg_.subframe_frames : 160u))
        : static_cast<size_t>(cfg_.subframe_frames > 0u ? cfg_.subframe_frames : 160u);
    const float subframe_sec = static_cast<float>(subframe_frames) / static_cast<float>(dsp_rate);
    const double subframe_ms = static_cast<double>(subframe_sec) * 1000.0;

    // 1. Step BGM .bkr/.sbb stream sequencer with VFX pitch mode
    bgm_seq_.set_vfx_mode(bkr_mode_from_vfx_mask(vfx_bitmask));
    res.bgm_snapshot = bgm_seq_.step(subframe_sec);
    res.bgm_pitch_ratio = res.bgm_snapshot.current_pitch;

    // 2. Step VjAudioVfxSync + underlying VjAudioPipeline
    pipeline_lr_scratch_.assign(subframe_frames * 2u, 0.0f);
    res.vfx_sync_report = vfx_sync_.step_subframe(vfx_bitmask, pipeline_lr_scratch_);
    res.vfx_pitch_ratio = res.vfx_sync_report.current_pitch_ratio;

    // 3. Synchronize synctrl MIDI tempo scale & advance tracks
    const float safe_tempo_scale = std::clamp<float>(res.vfx_pitch_ratio, 0.25f, 2.5f);
    midi_synth_.set_tempo_scale(safe_tempo_scale);
    (void)midi_synth_.advance_ms(subframe_ms);
    res.midi_tempo_scale = midi_synth_.tempo_scale();

    // 4. Update active AX voices for VFX pitch & Slow-mode LPF, then render mono mix
    apply_vfx_to_active_voices(vfx_bitmask, res.vfx_pitch_ratio);
    ax_mono_scratch_.assign(subframe_frames, 0.0f);
    ax_voices_.render_mix(ax_mono_scratch_);

    // 5. Route AX mix + pipeline bed into Aux-A & Aux-B reverb/chorus buses
    aux_a_l_scratch_.resize(subframe_frames);
    aux_a_r_scratch_.resize(subframe_frames);
    aux_b_l_scratch_.resize(subframe_frames);
    aux_b_r_scratch_.resize(subframe_frames);

    for (size_t i = 0u; i < subframe_frames; ++i) {
        const float pipe_l = std::isfinite(pipeline_lr_scratch_[i * 2u]) ? pipeline_lr_scratch_[i * 2u] : 0.0f;
        const float pipe_r = std::isfinite(pipeline_lr_scratch_[i * 2u + 1u]) ? pipeline_lr_scratch_[i * 2u + 1u] : 0.0f;
        const float ax_s   = std::isfinite(ax_mono_scratch_[i]) ? ax_mono_scratch_[i] : 0.0f;

        aux_a_l_scratch_[i] = pipe_l + ax_s * 0.70f;
        aux_a_r_scratch_[i] = pipe_r + ax_s * 0.70f;
        aux_b_l_scratch_[i] = ax_s * 0.35f;
        aux_b_r_scratch_[i] = ax_s * 0.35f;
    }

    aux_reverb_.process_bus(AxAuxBusId::AuxA, aux_a_l_scratch_, aux_a_r_scratch_);
    aux_reverb_.process_bus(AxAuxBusId::AuxB, aux_b_l_scratch_, aux_b_r_scratch_);

    // 6. Downmix 5.1 -> Stereo / Mono / Dolby Pro Logic II, sanitize NaN/Inf, soft-clip
    const float effective_gain = master_gain_ * res.vfx_sync_report.current_gain;
    float peak_abs = 0.0f;
    uint32_t sanitized = res.vfx_sync_report.sanitized_nan_inf;
    uint32_t clipped = 0u;

    for (size_t i = 0u; i < subframe_frames; ++i) {
        DspAdpcmSurround51Frame s51{};
        s51.fl = aux_a_l_scratch_[i];
        s51.fr = aux_a_r_scratch_[i];
        s51.fc = ax_mono_scratch_[i] * 0.35f;
        s51.lfe = 0.0f;
        s51.sl = aux_b_l_scratch_[i];
        s51.sr = aux_b_r_scratch_[i];

        const DspAdpcmStereoFrame st = VjDspAdpcmDecoder::downmix_51_to_stereo(s51, mix_mode_);
        float out_l = st.left * effective_gain;
        float out_r = st.right * effective_gain;

        if (!std::isfinite(out_l)) {
            out_l = 0.0f;
            ++sanitized;
        }
        if (!std::isfinite(out_r)) {
            out_r = 0.0f;
            ++sanitized;
        }

        out_l = VjAxAuxReverbDsp::soft_clip(out_l);
        out_r = VjAxAuxReverbDsp::soft_clip(out_r);

        if (out_l > 1.0f || out_l < -1.0f) {
            out_l = std::clamp<float>(out_l, -1.0f, 1.0f);
            ++clipped;
        }
        if (out_r > 1.0f || out_r < -1.0f) {
            out_r = std::clamp<float>(out_r, -1.0f, 1.0f);
            ++clipped;
        }

        peak_abs = std::max<float>(peak_abs, std::max<float>(std::fabs(out_l), std::fabs(out_r)));

        if (i < max_out_frames) {
            out_interleaved_lr[i * 2u]      = out_l;
            out_interleaved_lr[i * 2u + 1u] = out_r;
        }
    }

    // 7. Update dynamic WASAPI latency watermark tuner
    AudLatFrameFeedback fb{};
    fb.current_buffered_ms = buffered_ms;
    fb.frame_time_ms = host_frame_ms;
    fb.had_underrun = had_underrun;
    fb.had_overrun = had_overrun;
    res.latency_decision = latency_tuner_.update(fb);

    ++total_subframes_;
    total_nan_inf_sanitized_ += sanitized;
    total_clipped_samples_ += clipped;
    max_peak_observed_ = std::max<float>(max_peak_observed_, peak_abs);

    res.subframes_processed = total_subframes_;
    res.stereo_frames_rendered = (max_out_frames > 0u) ? subframe_frames : 0u;
    res.peak_abs_sample = peak_abs;
    res.sanitized_nan_inf = sanitized;
    res.clipped_samples = clipped;
    return res;
}

void VjHostAudioMasterAdapter::render_to_i16(
    std::span<const float> src_lr,
    std::span<int16_t> dst_i16
) noexcept {
    VjAudioVfxSync::convert_to_i16_interleaved(src_lr, dst_i16);
}

AudioMasterStats VjHostAudioMasterAdapter::stats() const noexcept {
    AudioMasterStats s{};
    s.sink_mode = sink_mode_;
    s.running = running_;
    s.total_subframes = total_subframes_;
    s.total_adpcm_frames_decoded = adpcm_decoder_.state().frames_decoded;
    s.total_nan_inf_sanitized = total_nan_inf_sanitized_;
    s.total_clipped_samples = total_clipped_samples_;
    s.max_peak_observed = max_peak_observed_;
    s.mix_mode = mix_mode_;
    s.ax_voice_stats = ax_voices_.stats();
    s.aux_a_stats = aux_reverb_.bus_stats(AxAuxBusId::AuxA);
    s.aux_b_stats = aux_reverb_.bus_stats(AxAuxBusId::AuxB);
    s.midi_stats = midi_synth_.stats();
    s.latency_stats = latency_tuner_.stats();
    s.vfx_sync_diag = vfx_sync_.diagnostics();
    return s;
}

} // namespace vj::runtime
