#include "vj_v8_audio_ring_resiliency.hpp"

#include <algorithm>
#include <cmath>

namespace vj {

namespace {
constexpr float kSoftKneeThreshold = 0.84139514f; // -1.5 dBFS
constexpr float kSoftKneeCeiling   = 0.99900000f;
} // namespace

void VjV8AudioRingResiliency::reset() noexcept {
    ring_lr_.fill(0.0f);
    write_idx_.store(0u, std::memory_order_relaxed);
    read_idx_.store(0u, std::memory_order_relaxed);
    pacer_rate_ratio_ = 1.0;
    frac_phase_ = 0.0;
    prev_in_l_ = 0.0f;
    prev_in_r_ = 0.0f;
    last_out_l_ = 0.0f;
    last_out_r_ = 0.0f;
    in_underrun_ = false;
    fade_out_pos_ = 0u;
    fade_in_remaining_ = 0u;
    stats_ = VjV8AudioResiliencyStats{};
}

float VjV8AudioRingResiliency::soft_limit_minus_1_5_dbfs(float x, bool& engaged) noexcept {
    const float abs_x = std::fabs(x);
    if (abs_x <= kSoftKneeThreshold) {
        engaged = false;
        return x;
    }
    engaged = true;
    const float headroom = kSoftKneeCeiling - kSoftKneeThreshold;
    const float excess = abs_x - kSoftKneeThreshold;
    const float shaped = kSoftKneeThreshold + headroom * std::tanh(excess / headroom);
    const float clamped = std::min(kSoftKneeCeiling, shaped);
    return (x < 0.0f) ? -clamped : clamped;
}

void VjV8AudioRingResiliency::set_pacer_rate_ratio(double rate_ratio) noexcept {
    pacer_rate_ratio_ = std::clamp(rate_ratio, 0.995, 1.005);
}

size_t VjV8AudioRingResiliency::available_frames() const noexcept {
    const size_t w = write_idx_.load(std::memory_order_acquire);
    const size_t r = read_idx_.load(std::memory_order_acquire);
    return w - r;
}

bool VjV8AudioRingResiliency::push_one_frame_48k(float left, float right) noexcept {
    const size_t w = write_idx_.load(std::memory_order_relaxed);
    const size_t r = read_idx_.load(std::memory_order_acquire);
    if ((w - r) >= kVjV8AudioRingCapacityFrames) {
        ++stats_.overrun_dropped_frames;
        return false;
    }
    const size_t slot = (w & kRingMask) * 2u;
    ring_lr_[slot] = left;
    ring_lr_[slot + 1u] = right;
    write_idx_.store(w + 1u, std::memory_order_release);
    return true;
}

size_t VjV8AudioRingResiliency::push_ax_32khz_stereo(const float* interleaved_lr, size_t stereo_frames_32k) noexcept {
    if (interleaved_lr == nullptr || stereo_frames_32k == 0u) {
        return 0u;
    }
    const double step = (static_cast<double>(kVjV8AxInputRateHz) / static_cast<double>(kVjV8WasapiOutputRateHz)) * pacer_rate_ratio_;
    size_t produced = 0u;
    size_t idx = 0u;
    while (idx < stereo_frames_32k) {
        const float cur_l = interleaved_lr[idx * 2u];
        const float cur_r = interleaved_lr[idx * 2u + 1u];
        while (frac_phase_ < 1.0) {
            const float alpha = static_cast<float>(frac_phase_);
            const float interp_l = prev_in_l_ + (cur_l - prev_in_l_) * alpha;
            const float interp_r = prev_in_r_ + (cur_r - prev_in_r_) * alpha;
            bool eng_l = false;
            bool eng_r = false;
            const float lim_l = soft_limit_minus_1_5_dbfs(interp_l, eng_l);
            const float lim_r = soft_limit_minus_1_5_dbfs(interp_r, eng_r);
            if (eng_l) {
                ++stats_.limiter_engaged_samples;
            }
            if (eng_r) {
                ++stats_.limiter_engaged_samples;
            }
            if (push_one_frame_48k(lim_l, lim_r)) {
                ++produced;
            }
            frac_phase_ += step;
        }
        frac_phase_ -= 1.0;
        prev_in_l_ = cur_l;
        prev_in_r_ = cur_r;
        ++idx;
    }
    stats_.frames_pushed_32k += stereo_frames_32k;
    stats_.frames_resampled_48k += produced;
    return produced;
}

size_t VjV8AudioRingResiliency::pop_wasapi_48khz_stereo(float* out_interleaved_lr, size_t requested_frames_48k) noexcept {
    if (out_interleaved_lr == nullptr || requested_frames_48k == 0u) {
        return 0u;
    }
    size_t r = read_idx_.load(std::memory_order_relaxed);
    const size_t w = write_idx_.load(std::memory_order_acquire);
    size_t real_popped = 0u;

    for (size_t i = 0u; i < requested_frames_48k; ++i) {
        float out_l = 0.0f;
        float out_r = 0.0f;

        if (r < w) {
            const size_t slot = (r & kRingMask) * 2u;
            out_l = ring_lr_[slot];
            out_r = ring_lr_[slot + 1u];
            ++r;
            ++real_popped;

            if (in_underrun_) {
                in_underrun_ = false;
                fade_in_remaining_ = kVjV8UnderrunFadeSamples;
            }
            if (fade_in_remaining_ > 0u) {
                const float gain = static_cast<float>(kVjV8UnderrunFadeSamples - fade_in_remaining_ + 1u) /
                                   static_cast<float>(kVjV8UnderrunFadeSamples);
                out_l *= gain;
                out_r *= gain;
                --fade_in_remaining_;
            }
            last_out_l_ = out_l;
            last_out_r_ = out_r;
        } else {
            if (!in_underrun_) {
                in_underrun_ = true;
                fade_out_pos_ = 0u;
                ++stats_.underrun_events;
            }
            if (fade_out_pos_ < kVjV8UnderrunFadeSamples) {
                const float gain = 1.0f - (static_cast<float>(fade_out_pos_ + 1u) /
                                           static_cast<float>(kVjV8UnderrunFadeSamples));
                out_l = last_out_l_ * gain;
                out_r = last_out_r_ * gain;
                ++fade_out_pos_;
            } else {
                out_l = 0.0f;
                out_r = 0.0f;
            }
        }

        out_interleaved_lr[i * 2u] = out_l;
        out_interleaved_lr[i * 2u + 1u] = out_r;
        stats_.peak_output_abs = std::max(stats_.peak_output_abs, std::max(std::fabs(out_l), std::fabs(out_r)));
    }

    read_idx_.store(r, std::memory_order_release);
    stats_.frames_popped_48k += requested_frames_48k;
    return real_popped;
}

} // namespace vj
