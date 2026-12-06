#include "vj_audio_vfx_sync.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

VjAudioVfxSync::VjAudioVfxSync(VjAudioPipeline& pipeline, const AudioVfxSyncConfig& cfg) noexcept
    : pipeline_(pipeline),
      cfg_(cfg),
      current_pitch_ratio_(cfg.normal_pitch_ratio),
      target_pitch_ratio_(cfg.normal_pitch_ratio) {}

void VjAudioVfxSync::reset() noexcept {
    current_pitch_ratio_     = cfg_.normal_pitch_ratio;
    target_pitch_ratio_      = cfg_.normal_pitch_ratio;
    current_gain_            = 1.0f;
    target_gain_             = 1.0f;
    muted_                   = false;
    total_subframes_stepped_ = 0ull;
    total_clipped_samples_   = 0ull;
    total_sanitized_nan_inf_ = 0ull;
    max_peak_observed_       = 0.0f;
    pipeline_.set_vfx_time_scale(VfxTimeScaleMode::Normal);
    pipeline_.set_muted(false);
}

float VjAudioVfxSync::target_pitch_for_vfx_mask(uint32_t vfx_bitmask) const noexcept {
    if ((vfx_bitmask & kAudioVfxBitBurnOut) != 0u) {
        return cfg_.burnout_pitch_ratio;
    }
    if ((vfx_bitmask & kAudioVfxBitSlow) != 0u) {
        return cfg_.slow_pitch_ratio;
    }
    if ((vfx_bitmask & kAudioVfxBitMach) != 0u) {
        return cfg_.mach_pitch_ratio;
    }
    if ((vfx_bitmask & kAudioVfxBitZoom) != 0u) {
        return cfg_.zoom_pitch_ratio;
    }
    return cfg_.normal_pitch_ratio;
}

VfxTimeScaleMode VjAudioVfxSync::vfx_mode_for_mask(uint32_t vfx_bitmask) noexcept {
    if ((vfx_bitmask & kAudioVfxBitSlow) != 0u || (vfx_bitmask & kAudioVfxBitBurnOut) != 0u) {
        return VfxTimeScaleMode::Slow;
    }
    if ((vfx_bitmask & kAudioVfxBitMach) != 0u) {
        return VfxTimeScaleMode::MachSpeed;
    }
    return VfxTimeScaleMode::Normal;
}

void VjAudioVfxSync::set_muted(bool muted) noexcept {
    muted_       = muted;
    target_gain_ = muted ? 0.0f : 1.0f;
}

float VjAudioVfxSync::compute_exp_alpha(uint32_t ramp_subframes) noexcept {
    if (ramp_subframes <= 1u) {
        return 1.0f;
    }
    // 1 - exp(-3 / N) reaches ~95% convergence after N subframes.
    const float alpha = 1.0f - std::exp(-3.0f / static_cast<float>(ramp_subframes));
    return std::clamp(alpha, 0.05f, 1.0f);
}

AudioVfxStepReport VjAudioVfxSync::step_subframe(
    uint32_t vfx_bitmask,
    std::span<float> out_interleaved_lr
) {
    AudioVfxStepReport rep{};
    rep.vfx_bitmask        = vfx_bitmask;
    target_pitch_ratio_    = target_pitch_for_vfx_mask(vfx_bitmask);
    rep.target_pitch_ratio = target_pitch_ratio_;

    const float pitch_alpha = compute_exp_alpha(cfg_.pitch_ramp_subframes);
    current_pitch_ratio_ += (target_pitch_ratio_ - current_pitch_ratio_) * pitch_alpha;
    if (std::fabs(target_pitch_ratio_ - current_pitch_ratio_) < 0.0005f) {
        current_pitch_ratio_ = target_pitch_ratio_;
    }

    const float prev_gain  = current_gain_;
    const float gain_alpha = compute_exp_alpha(cfg_.mute_ramp_subframes);
    current_gain_ += (target_gain_ - current_gain_) * gain_alpha;
    if (std::fabs(target_gain_ - current_gain_) < 0.0005f) {
        current_gain_ = target_gain_;
    }

    rep.current_pitch_ratio = current_pitch_ratio_;
    rep.current_gain        = current_gain_;
    rep.applied_vfx_mode    = vfx_mode_for_mask(vfx_bitmask);

    pipeline_.set_vfx_time_scale(rep.applied_vfx_mode);
    rep.pump = pipeline_.pump_one_subframe();

    if (!out_interleaved_lr.empty()) {
        rep.rendered_frames = pipeline_.pull_rendered_block(out_interleaved_lr);
        const size_t total_samples = out_interleaved_lr.size();
        const float denom = (total_samples > 1u) ? static_cast<float>(total_samples - 1u) : 1.0f;

        for (size_t i = 0u; i < total_samples; ++i) {
            float s = out_interleaved_lr[i];
            if (!std::isfinite(s)) {
                s = 0.0f;
                ++rep.sanitized_nan_inf;
                ++total_sanitized_nan_inf_;
            }

            // Linear per-sample interpolation across prev_gain -> current_gain_ for click-free fade.
            const float t = static_cast<float>(i) / denom;
            const float g = prev_gain + (current_gain_ - prev_gain) * t;
            s *= g;

            const float abs_s = std::fabs(s);
            if (abs_s >= cfg_.clip_threshold) {
                ++rep.clipped_samples;
                ++total_clipped_samples_;
            }
            if (abs_s > rep.peak_abs_sample) {
                rep.peak_abs_sample = abs_s;
            }
            if (abs_s > max_peak_observed_) {
                max_peak_observed_ = abs_s;
            }
            out_interleaved_lr[i] = std::clamp(s, -1.0f, 1.0f);
        }
    }

    ++total_subframes_stepped_;
    return rep;
}

int16_t VjAudioVfxSync::float_to_i16_clamped(float sample) noexcept {
    if (!std::isfinite(sample)) {
        return int16_t{0};
    }
    const float clamped = std::clamp(sample, -1.0f, 1.0f);
    const float scaled  = clamped * 32767.0f;
    const int32_t rounded = static_cast<int32_t>(std::lrintf(scaled));
    const int32_t sat     = std::clamp(rounded, -32768, 32767);
    return static_cast<int16_t>(sat);
}

void VjAudioVfxSync::convert_to_i16_interleaved(
    std::span<const float> src_float,
    std::span<int16_t> dst_i16
) noexcept {
    const size_t n = std::min(src_float.size(), dst_i16.size());
    for (size_t i = 0u; i < n; ++i) {
        dst_i16[i] = float_to_i16_clamped(src_float[i]);
    }
}

AudioVfxSyncDiagnostics VjAudioVfxSync::diagnostics() const noexcept {
    AudioVfxSyncDiagnostics d{};
    d.total_subframes_stepped = total_subframes_stepped_;
    d.total_clipped_samples   = total_clipped_samples_;
    d.total_sanitized_nan_inf = total_sanitized_nan_inf_;
    d.underrun_events         = pipeline_.stats().output.underrun_events;
    d.max_peak_observed       = max_peak_observed_;
    d.current_pitch_ratio     = current_pitch_ratio_;
    d.target_pitch_ratio      = target_pitch_ratio_;
    d.current_gain            = current_gain_;
    d.muted                   = muted_;
    return d;
}

} // namespace vj::runtime
