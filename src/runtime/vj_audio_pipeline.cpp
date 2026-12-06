#include "vj_audio_pipeline.hpp"

#include <cmath>

namespace vj::runtime {

WasapiOutputConfig VjAudioPipeline::normalize_wasapi_config(const AudioPipelineConfig& cfg) noexcept {
    WasapiOutputConfig out = cfg.wasapi;
    out.sample_rate_hz = (cfg.output_rate_hz == 0u) ? 48000u : cfg.output_rate_hz;
    return out;
}

AuxBConfig VjAudioPipeline::normalize_aux_b_config(const AudioPipelineConfig& cfg) noexcept {
    AuxBConfig out = cfg.aux_b;
    out.sample_rate_hz = (cfg.output_rate_hz == 0u) ? 48000u : cfg.output_rate_hz;
    return out;
}

SoftLimiterConfig VjAudioPipeline::normalize_limiter_config(const AudioPipelineConfig& cfg) noexcept {
    SoftLimiterConfig out = cfg.limiter;
    out.sample_rate_hz = (cfg.output_rate_hz == 0u) ? 48000u : cfg.output_rate_hz;
    return out;
}

VjAudioPipeline::VjAudioPipeline(const AudioPipelineConfig& cfg)
    : dsp_rate_hz_(cfg.dsp_rate_hz == 0u ? kDspNativeSampleRate : cfg.dsp_rate_hz),
      output_rate_hz_(cfg.output_rate_hz == 0u ? 48000u : cfg.output_rate_hz),
      dsp_subframe_frames_(cfg.dsp_subframe_frames == 0u ? 160u : cfg.dsp_subframe_frames),
      mixer_(dsp_rate_hz_),
      resampler_(dsp_rate_hz_, output_rate_hz_),
      aux_b_(normalize_aux_b_config(cfg)),
      limiter_(normalize_limiter_config(cfg)),
      output_(normalize_wasapi_config(cfg)),
      aux_b_enabled_(cfg.enable_aux_b),
      limiter_enabled_(cfg.enable_limiter) {
    dsp_scratch_.reserve(dsp_subframe_frames_);
    stereo_in_scratch_.reserve(dsp_subframe_frames_);
    interleaved_scratch_.reserve(static_cast<size_t>(dsp_subframe_frames_) * 4u);
}

VjAudioPipeline::~VjAudioPipeline() {
    stop();
}

bool VjAudioPipeline::start(std::string& err_msg) {
    return output_.start(err_msg);
}

void VjAudioPipeline::stop() noexcept {
    output_.stop();
}

void VjAudioPipeline::reset() {
    mixer_.reset();
    resampler_.reset();
    aux_b_.reset();
    limiter_.reset();
    total_pumps_ = 0ull;
    total_dsp_frames_ = 0ull;
    total_output_frames_generated_ = 0ull;
    total_output_frames_submitted_ = 0ull;
}

void VjAudioPipeline::set_vfx_time_scale(VfxTimeScaleMode mode) noexcept {
    mixer_.set_vfx_time_scale(mode);
}

uint64_t VjAudioPipeline::trigger_voice(const DspVoiceDesc& desc) {
    return mixer_.trigger_voice(desc);
}

bool VjAudioPipeline::release_voice(uint64_t handle) noexcept {
    return mixer_.release_voice(handle);
}

bool VjAudioPipeline::stop_voice_immediate(uint64_t handle) noexcept {
    return mixer_.stop_voice_immediate(handle);
}

void VjAudioPipeline::configure_aux_b(const AuxBConfig& cfg) {
    AuxBConfig normalized = cfg;
    normalized.sample_rate_hz = output_rate_hz_;
    aux_b_.configure(normalized);
}

void VjAudioPipeline::configure_limiter(const SoftLimiterConfig& cfg) noexcept {
    SoftLimiterConfig normalized = cfg;
    normalized.sample_rate_hz = output_rate_hz_;
    limiter_.configure(normalized);
}

void VjAudioPipeline::set_master_volume(float volume) noexcept {
    output_.set_master_volume(volume);
}

void VjAudioPipeline::set_muted(bool muted) noexcept {
    output_.set_muted(muted);
}

AudioPumpResult VjAudioPipeline::pump_dsp_frames(size_t dsp_frame_count) {
    AudioPumpResult res{};
    res.vfx_pitch_scale = current_vfx_pitch_scale();
    if (dsp_frame_count == 0u) {
        res.active_voices = mixer_.stats().active_voices;
        return res;
    }

    dsp_scratch_.assign(dsp_frame_count, DspMixerFrame{});
    mixer_.mix_frames(dsp_scratch_);

    stereo_in_scratch_.resize(dsp_frame_count);
    for (size_t i = 0u; i < dsp_frame_count; ++i) {
        stereo_in_scratch_[i].left = dsp_scratch_[i].left;
        stereo_in_scratch_[i].right = dsp_scratch_[i].right;
    }

    std::vector<StereoFrame> resampled = resampler_.process(stereo_in_scratch_);

    if (aux_b_enabled_ && !resampled.empty()) {
        aux_b_.process_in_place(resampled);
    }
    if (limiter_enabled_ && !resampled.empty()) {
        limiter_.process_in_place(resampled);
    }

    interleaved_scratch_.resize(resampled.size() * 2u);
    float peak_abs = 0.0f;
    for (size_t i = 0u; i < resampled.size(); ++i) {
        const float l = resampled[i].left;
        const float r = resampled[i].right;
        interleaved_scratch_[i * 2u + 0u] = l;
        interleaved_scratch_[i * 2u + 1u] = r;
        const float al = std::fabs(l);
        const float ar = std::fabs(r);
        if (al > peak_abs) {
            peak_abs = al;
        }
        if (ar > peak_abs) {
            peak_abs = ar;
        }
    }

    const size_t submitted =
        interleaved_scratch_.empty() ? 0u : output_.submit_stereo_frames(interleaved_scratch_);
    const size_t dropped = (resampled.size() >= submitted) ? (resampled.size() - submitted) : 0u;

    ++total_pumps_;
    total_dsp_frames_ += dsp_frame_count;
    total_output_frames_generated_ += resampled.size();
    total_output_frames_submitted_ += submitted;

    res.dsp_frames_mixed = dsp_frame_count;
    res.resampled_frames = resampled.size();
    res.frames_submitted = submitted;
    res.frames_dropped = dropped;
    res.peak_abs_output = peak_abs;
    res.active_voices = mixer_.stats().active_voices;
    return res;
}

AudioPumpResult VjAudioPipeline::pump_one_subframe() {
    return pump_dsp_frames(dsp_subframe_frames_);
}

size_t VjAudioPipeline::pull_rendered_block(std::span<float> dst_interleaved_lr) noexcept {
    return output_.pump_output_block(dst_interleaved_lr);
}

AudioPipelineStats VjAudioPipeline::stats() const noexcept {
    AudioPipelineStats st{};
    st.mixer = mixer_.stats();
    st.output = output_.stats();
    st.vfx_mode = mixer_.vfx_time_scale();
    st.total_pumps = total_pumps_;
    st.total_dsp_frames = total_dsp_frames_;
    st.total_output_frames_generated = total_output_frames_generated_;
    st.total_output_frames_submitted = total_output_frames_submitted_;
    st.limiter_gain_reduction = limiter_.current_gain_reduction();
    st.limiter_peak_observed = limiter_.peak_observed();
    st.aux_b_enabled = aux_b_enabled_;
    st.limiter_enabled = limiter_enabled_;
    return st;
}

} // namespace vj::runtime
