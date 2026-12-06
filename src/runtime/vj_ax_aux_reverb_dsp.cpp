#include "runtime/vj_ax_aux_reverb_dsp.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

namespace {

constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kMaxDelayMs = 250.0f;

[[nodiscard]] float sanitize_sample(float x) noexcept {
    if (!std::isfinite(x)) {
        return 0.0f;
    }
    return x;
}

} // namespace

VjAxAuxReverbDsp::VjAxAuxReverbDsp(uint32_t sample_rate)
    : sample_rate_(sample_rate >= 8000u ? sample_rate : kAxAuxDefaultSampleRate) {
    resize_bus_lines(buses_[0]);
    resize_bus_lines(buses_[1]);
}

void VjAxAuxReverbDsp::reset() noexcept {
    for (auto& b : buses_) {
        std::fill(b.delay_l.begin(), b.delay_l.end(), 0.0f);
        std::fill(b.delay_r.begin(), b.delay_r.end(), 0.0f);
        b.write_idx_l = 0u;
        b.write_idx_r = 0u;
        b.lp_state_l = 0.0f;
        b.lp_state_r = 0.0f;
        b.lfo_phase = 0.0f;
        b.stats = AxAuxBusStats{};
    }
}

void VjAxAuxReverbDsp::set_sample_rate(uint32_t sample_rate) {
    sample_rate_ = (sample_rate >= 8000u) ? sample_rate : kAxAuxDefaultSampleRate;
    resize_bus_lines(buses_[0]);
    resize_bus_lines(buses_[1]);
}

void VjAxAuxReverbDsp::resize_bus_lines(BusChannelState& st) {
    const float max_ms = std::clamp<float>(
        std::max<float>(st.params.delay_ms_left, st.params.delay_ms_right) + st.params.chorus_depth_ms + 4.0f,
        10.0f,
        kMaxDelayMs
    );
    const size_t needed = static_cast<size_t>(std::ceil((max_ms * 0.001f) * static_cast<float>(sample_rate_))) + 8u;
    st.delay_l.assign(needed, 0.0f);
    st.delay_r.assign(needed, 0.0f);
    st.write_idx_l = 0u;
    st.write_idx_r = 0u;
    st.lp_state_l = 0.0f;
    st.lp_state_r = 0.0f;
    st.lfo_phase = 0.0f;
}

void VjAxAuxReverbDsp::configure_bus(AxAuxBusId bus, const AxAuxReverbParams& params) {
    auto& st = buses_[static_cast<size_t>(bus) & 1u];
    st.params = params;
    st.params.delay_ms_left = std::clamp<float>(params.delay_ms_left, 1.0f, kMaxDelayMs - 10.0f);
    st.params.delay_ms_right = std::clamp<float>(params.delay_ms_right, 1.0f, kMaxDelayMs - 10.0f);
    st.params.feedback = std::clamp<float>(params.feedback, 0.0f, 0.95f);
    st.params.damping = std::clamp<float>(params.damping, 0.0f, 0.95f);
    st.params.wet_mix = std::clamp<float>(params.wet_mix, 0.0f, 1.0f);
    st.params.dry_mix = std::clamp<float>(params.dry_mix, 0.0f, 1.0f);
    st.params.chorus_rate_hz = std::clamp<float>(params.chorus_rate_hz, 0.05f, 12.0f);
    st.params.chorus_depth_ms = std::clamp<float>(params.chorus_depth_ms, 0.0f, 15.0f);
    resize_bus_lines(st);
}

const AxAuxReverbParams& VjAxAuxReverbDsp::bus_params(AxAuxBusId bus) const noexcept {
    return buses_[static_cast<size_t>(bus) & 1u].params;
}

void VjAxAuxReverbDsp::register_aux_callback(AxAuxBusId bus, AxAuxBusCallback cb) {
    buses_[static_cast<size_t>(bus) & 1u].callback = std::move(cb);
}

void VjAxAuxReverbDsp::clear_aux_callback(AxAuxBusId bus) {
    buses_[static_cast<size_t>(bus) & 1u].callback = nullptr;
}

float VjAxAuxReverbDsp::soft_clip(float x) noexcept {
    const float sx = sanitize_sample(x);
    if (std::fabs(sx) <= 0.75f) {
        return sx;
    }
    return std::tanh(sx);
}

float VjAxAuxReverbDsp::read_fractional_delay(
    const std::vector<float>& buf,
    size_t write_idx,
    float delay_samples
) noexcept {
    if (buf.empty()) {
        return 0.0f;
    }
    const size_t n = buf.size();
    const float clamped = std::clamp<float>(delay_samples, 1.0f, static_cast<float>(n - 2u));
    const size_t d_int = static_cast<size_t>(clamped);
    const float frac = clamped - static_cast<float>(d_int);
    const size_t idx0 = (write_idx + n - d_int) % n;
    const size_t idx1 = (write_idx + n - d_int - 1u) % n;
    return buf[idx0] * (1.0f - frac) + buf[idx1] * frac;
}

void VjAxAuxReverbDsp::process_bus(AxAuxBusId bus, std::span<float> left, std::span<float> right) {
    auto& st = buses_[static_cast<size_t>(bus) & 1u];
    const size_t count = std::min<size_t>(left.size(), right.size());
    if (count == 0u) {
        return;
    }

    if (st.callback) {
        st.callback(left.subspan(0u, count), right.subspan(0u, count));
        st.stats.callback_invocations += 1ull;
    }

    const auto& p = st.params;
    const float sr_f = static_cast<float>(sample_rate_);
    const float base_delay_l = p.delay_ms_left * 0.001f * sr_f;
    const float base_delay_r = p.delay_ms_right * 0.001f * sr_f;
    const float depth_samples = p.chorus_depth_ms * 0.001f * sr_f;
    const float lfo_inc = (kTwoPi * p.chorus_rate_hz) / sr_f;

    for (size_t i = 0u; i < count; ++i) {
        const float in_l = sanitize_sample(left[i]);
        const float in_r = sanitize_sample(right[i]);
        float out_l = in_l;
        float out_r = in_r;

        if (p.mode == AxAuxEffectMode::StereoDelay) {
            const float del_l = read_fractional_delay(st.delay_l, st.write_idx_l, base_delay_l);
            const float del_r = read_fractional_delay(st.delay_r, st.write_idx_r, base_delay_r);
            st.delay_l[st.write_idx_l] = in_l + del_l * p.feedback;
            st.delay_r[st.write_idx_r] = in_r + del_r * p.feedback;
            st.write_idx_l = (st.write_idx_l + 1u) % st.delay_l.size();
            st.write_idx_r = (st.write_idx_r + 1u) % st.delay_r.size();
            out_l = in_l * p.dry_mix + del_l * p.wet_mix;
            out_r = in_r * p.dry_mix + del_r * p.wet_mix;
        } else if (p.mode == AxAuxEffectMode::ReverbStd) {
            const float raw_l = read_fractional_delay(st.delay_l, st.write_idx_l, base_delay_l);
            const float raw_r = read_fractional_delay(st.delay_r, st.write_idx_r, base_delay_r);
            st.lp_state_l = raw_l * (1.0f - p.damping) + st.lp_state_l * p.damping;
            st.lp_state_r = raw_r * (1.0f - p.damping) + st.lp_state_r * p.damping;
            // Cross-coupled stereo feedback for natural spatial diffusion
            st.delay_l[st.write_idx_l] = in_l + (0.7f * st.lp_state_l + 0.3f * st.lp_state_r) * p.feedback;
            st.delay_r[st.write_idx_r] = in_r + (0.7f * st.lp_state_r + 0.3f * st.lp_state_l) * p.feedback;
            st.write_idx_l = (st.write_idx_l + 1u) % st.delay_l.size();
            st.write_idx_r = (st.write_idx_r + 1u) % st.delay_r.size();
            out_l = in_l * p.dry_mix + st.lp_state_l * p.wet_mix;
            out_r = in_r * p.dry_mix + st.lp_state_r * p.wet_mix;
        } else if (p.mode == AxAuxEffectMode::Chorus) {
            const float mod_l = 0.5f * (1.0f + std::sin(st.lfo_phase)) * depth_samples;
            const float mod_r = 0.5f * (1.0f + std::cos(st.lfo_phase)) * depth_samples;
            const float del_l = read_fractional_delay(st.delay_l, st.write_idx_l, base_delay_l + mod_l);
            const float del_r = read_fractional_delay(st.delay_r, st.write_idx_r, base_delay_r + mod_r);
            st.delay_l[st.write_idx_l] = in_l + del_l * (p.feedback * 0.5f);
            st.delay_r[st.write_idx_r] = in_r + del_r * (p.feedback * 0.5f);
            st.write_idx_l = (st.write_idx_l + 1u) % st.delay_l.size();
            st.write_idx_r = (st.write_idx_r + 1u) % st.delay_r.size();
            st.lfo_phase += lfo_inc;
            if (st.lfo_phase >= kTwoPi) {
                st.lfo_phase -= kTwoPi;
            }
            out_l = in_l * p.dry_mix + del_l * p.wet_mix;
            out_r = in_r * p.dry_mix + del_r * p.wet_mix;
        }

        if (std::fabs(out_l) > 0.75f || std::fabs(out_r) > 0.75f) {
            st.stats.soft_clips_engaged += 1ull;
        }
        const float fin_l = soft_clip(out_l);
        const float fin_r = soft_clip(out_r);
        left[i] = fin_l;
        right[i] = fin_r;

        const float pk = std::max<float>(std::fabs(fin_l), std::fabs(fin_r));
        if (pk > st.stats.peak_output_abs) {
            st.stats.peak_output_abs = pk;
        }
    }
    st.stats.frames_processed += count;
}

AxAuxBusStats VjAxAuxReverbDsp::bus_stats(AxAuxBusId bus) const noexcept {
    return buses_[static_cast<size_t>(bus) & 1u].stats;
}

} // namespace vj::runtime
