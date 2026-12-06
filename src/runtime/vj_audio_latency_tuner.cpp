#include "runtime/vj_audio_latency_tuner.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

VjAudioLatencyTuner::VjAudioLatencyTuner(AudLatConfig cfg) noexcept {
    configure(cfg);
}

void VjAudioLatencyTuner::configure(const AudLatConfig& cfg) noexcept {
    cfg_ = cfg;
    if (cfg_.sample_rate_hz < 8000u) {
        cfg_.sample_rate_hz = 48000u;
    }
    cfg_.min_target_ms = std::clamp<float>(cfg_.min_target_ms, 2.0f, 40.0f);
    cfg_.max_target_ms = std::clamp<float>(cfg_.max_target_ms, cfg_.min_target_ms, 80.0f);
    cfg_.preferred_target_ms = std::clamp<float>(cfg_.preferred_target_ms, cfg_.min_target_ms, cfg_.max_target_ms);
    cfg_.max_rate_skew = std::clamp<float>(cfg_.max_rate_skew, 0.001f, 0.05f);
    reset();
}

void VjAudioLatencyTuner::reset() noexcept {
    target_ms_ = cfg_.preferred_target_ms;
    jitter_ema_ms_ = 0.0f;
    prev_frame_ms_ = 16.667f;
    has_prev_frame_ = false;
    vfx_guard_remaining_ = 0u;
    total_updates_ = 0ull;
    total_underruns_ = 0ull;
    total_overruns_ = 0ull;
    stable_streak_ = 0u;
}

void VjAudioLatencyTuner::notify_vfx_transition(uint32_t guard_frames) noexcept {
    if (guard_frames > vfx_guard_remaining_) {
        vfx_guard_remaining_ = guard_frames;
    }
}

uint32_t VjAudioLatencyTuner::ms_to_frames(float ms) const noexcept {
    const float clamped = (ms > 0.0f) ? ms : 0.0f;
    return static_cast<uint32_t>(std::lround((clamped * 0.001f) * static_cast<float>(cfg_.sample_rate_hz)));
}

AudLatDecision VjAudioLatencyTuner::update(const AudLatFrameFeedback& fb) noexcept {
    total_updates_ += 1ull;

    if (has_prev_frame_) {
        const float delta = std::fabs(fb.frame_time_ms - prev_frame_ms_);
        jitter_ema_ms_ = 0.85f * jitter_ema_ms_ + 0.15f * delta;
    }
    prev_frame_ms_ = fb.frame_time_ms;
    has_prev_frame_ = true;

    if (fb.had_underrun) {
        total_underruns_ += 1ull;
        stable_streak_ = 0u;
        target_ms_ = std::clamp<float>(target_ms_ + cfg_.underrun_boost_ms, cfg_.min_target_ms, cfg_.max_target_ms);
    } else if (fb.had_overrun) {
        total_overruns_ += 1ull;
        stable_streak_ = 0u;
        target_ms_ = std::clamp<float>(target_ms_ - cfg_.relax_step_ms * 2.0f, cfg_.min_target_ms, cfg_.max_target_ms);
    } else {
        stable_streak_ += 1u;
        if (stable_streak_ >= cfg_.stable_frames_before_relax) {
            const float floor_with_jitter = std::clamp<float>(
                cfg_.preferred_target_ms + jitter_ema_ms_,
                cfg_.min_target_ms,
                cfg_.max_target_ms
            );
            if (target_ms_ > floor_with_jitter) {
                target_ms_ = std::max<float>(floor_with_jitter, target_ms_ - cfg_.relax_step_ms);
            } else if (target_ms_ < floor_with_jitter) {
                target_ms_ = std::min<float>(floor_with_jitter, target_ms_ + cfg_.relax_step_ms);
            }
        }
    }

    const bool guard_on = (vfx_guard_remaining_ > 0u);
    if (guard_on) {
        vfx_guard_remaining_ -= 1u;
    }

    const float eff_target = std::clamp<float>(
        target_ms_ + (guard_on ? cfg_.vfx_transition_guard_ms : 0.0f),
        cfg_.min_target_ms,
        cfg_.max_target_ms
    );

    // Proportional rate-skew controller: if buffer is above target -> speed up consumption (>1.0)
    const float err_ms = fb.current_buffered_ms - eff_target;
    const float raw_skew = std::clamp<float>(err_ms * 0.0015f, -cfg_.max_rate_skew, cfg_.max_rate_skew);

    AudLatDecision dec{};
    dec.target_watermark_ms = eff_target;
    dec.target_watermark_frames = ms_to_frames(eff_target);
    dec.rate_adjust_ratio = 1.0f + raw_skew;
    dec.jitter_ema_ms = jitter_ema_ms_;
    dec.vfx_guard_active = guard_on;
    return dec;
}

AudLatStats VjAudioLatencyTuner::stats() const noexcept {
    return AudLatStats{
        total_updates_,
        total_underruns_,
        total_overruns_,
        stable_streak_,
        target_ms_,
        jitter_ema_ms_
    };
}

} // namespace vj::runtime
