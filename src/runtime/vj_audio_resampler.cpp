#include "vj_audio_resampler.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;

inline float read_frac_delay(const std::vector<float>& ring, size_t write_idx, float delay_samples) noexcept {
    const size_t n = ring.size();
    if (n == 0u) {
        return 0.0f;
    }
    const float max_d = static_cast<float>(n - 2u);
    const float d     = std::clamp(delay_samples, 1.0f, max_d);
    const float rpos  = static_cast<float>(write_idx) - d;
    float wrapped     = rpos;
    while (wrapped < 0.0f) {
        wrapped += static_cast<float>(n);
    }
    const size_t i0   = static_cast<size_t>(wrapped) % n;
    const size_t i1   = (i0 + 1u) % n;
    const float  frac = wrapped - std::floor(wrapped);
    return ring[i0] + (ring[i1] - ring[i0]) * frac;
}

} // namespace

// ============================================================================
// 1. StereoCatmullRomResampler
// ============================================================================

StereoCatmullRomResampler::StereoCatmullRomResampler(uint32_t input_rate_hz, uint32_t output_rate_hz) noexcept {
    configure(input_rate_hz, output_rate_hz);
}

void StereoCatmullRomResampler::configure(uint32_t input_rate_hz, uint32_t output_rate_hz) noexcept {
    input_rate_hz_  = std::max(8000u, input_rate_hz);
    output_rate_hz_ = std::max(8000u, output_rate_hz);
    step_ratio_     = static_cast<double>(input_rate_hz_) / static_cast<double>(output_rate_hz_);
    reset();
}

void StereoCatmullRomResampler::reset() noexcept {
    phase_  = 0.0;
    primed_ = false;
    history_.fill(StereoFrame{});
}

float StereoCatmullRomResampler::catmull_rom_4tap(float y0, float y1, float y2, float y3, float t) noexcept {
    const float a0 = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
    const float a1 =  1.0f * y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float a2 = -0.5f * y0 + 0.5f * y2;
    const float a3 =  y1;
    return ((a0 * t + a1) * t + a2) * t + a3;
}

std::vector<StereoFrame> StereoCatmullRomResampler::process(std::span<const StereoFrame> input) {
    std::vector<StereoFrame> out;
    if (input.empty()) {
        return out;
    }

    // Build contiguous working window: 4 history frames + incoming chunk
    std::vector<StereoFrame> work;
    work.reserve(4u + input.size());
    if (!primed_) {
        // Seed initial 4-tap boundary with the first frame to preserve exact DC invariance at startup
        history_.fill(input[0]);
        primed_ = true;
    }
    work.insert(work.end(), history_.begin(), history_.end());
    work.insert(work.end(), input.begin(), input.end());

    const size_t expected_out = static_cast<size_t>(std::ceil(static_cast<double>(input.size()) / step_ratio_)) + 4u;
    out.reserve(expected_out);

    // Valid interpolation window uses indices [idx, idx+1, idx+2, idx+3] where idx+3 < work.size().
    // Base offset 1 corresponds to history_[1] -> history_[2] -> history_[3] -> input[0] ...
    const double max_pos = static_cast<double>(input.size());
    while (phase_ < max_pos) {
        const size_t base = static_cast<size_t>(std::floor(phase_));
        const float  frac = static_cast<float>(phase_ - static_cast<double>(base));
        if (base + 3u >= work.size()) {
            break;
        }
        const StereoFrame& s0 = work[base + 0u];
        const StereoFrame& s1 = work[base + 1u];
        const StereoFrame& s2 = work[base + 2u];
        const StereoFrame& s3 = work[base + 3u];

        StereoFrame f{};
        f.left  = catmull_rom_4tap(s0.left,  s1.left,  s2.left,  s3.left,  frac);
        f.right = catmull_rom_4tap(s0.right, s1.right, s2.right, s3.right, frac);
        out.push_back(f);
        phase_ += step_ratio_;
    }

    phase_ -= static_cast<double>(input.size());
    if (phase_ < 0.0) {
        phase_ = 0.0;
    }

    // Save last 4 frames of work as next chunk's history
    for (size_t i = 0u; i < 4u; ++i) {
        history_[i] = work[work.size() - 4u + i];
    }
    return out;
}

// ============================================================================
// 2. AuxBEffectChain (Schroeder Reverb + Stereo Chorus)
// ============================================================================

void AuxBEffectChain::CombFilter::init(size_t delay_samples) {
    buf.assign(std::max<size_t>(16u, delay_samples), 0.0f);
    idx   = 0u;
    store = 0.0f;
}

void AuxBEffectChain::CombFilter::clear() {
    std::fill(buf.begin(), buf.end(), 0.0f);
    idx   = 0u;
    store = 0.0f;
}

float AuxBEffectChain::CombFilter::process(float x, float feedback, float damp) noexcept {
    const float y = buf[idx];
    store         = y * (1.0f - damp) + store * damp;
    buf[idx]      = x + store * feedback;
    idx           = (idx + 1u) % buf.size();
    return y;
}

void AuxBEffectChain::AllPassFilter::init(size_t delay_samples) {
    buf.assign(std::max<size_t>(8u, delay_samples), 0.0f);
    idx = 0u;
}

void AuxBEffectChain::AllPassFilter::clear() {
    std::fill(buf.begin(), buf.end(), 0.0f);
    idx = 0u;
}

float AuxBEffectChain::AllPassFilter::process(float x, float gain) noexcept {
    const float delayed = buf[idx];
    const float out     = -x + delayed;
    buf[idx]            = x + delayed * gain;
    idx                 = (idx + 1u) % buf.size();
    return out;
}

AuxBEffectChain::AuxBEffectChain(AuxBConfig cfg) {
    configure(cfg);
}

void AuxBEffectChain::configure(const AuxBConfig& cfg) {
    cfg_                  = cfg;
    cfg_.sample_rate_hz   = std::max(8000u, cfg.sample_rate_hz);
    cfg_.reverb_wet       = std::clamp(cfg.reverb_wet, 0.0f, 1.0f);
    cfg_.reverb_room_size = std::clamp(cfg.reverb_room_size, 0.1f, 0.94f);
    cfg_.reverb_damping   = std::clamp(cfg.reverb_damping, 0.0f, 0.85f);
    cfg_.chorus_wet       = std::clamp(cfg.chorus_wet, 0.0f, 1.0f);

    const double sr_scale = static_cast<double>(cfg_.sample_rate_hz) / 44100.0;
    static constexpr std::array<size_t, 4> kCombBaseL = { 1116u, 1188u, 1277u, 1356u };
    static constexpr std::array<size_t, 4> kCombBaseR = { 1139u, 1211u, 1300u, 1379u };
    static constexpr std::array<size_t, 2> kApBaseL   = { 556u, 441u };
    static constexpr std::array<size_t, 2> kApBaseR   = { 579u, 464u };

    for (size_t i = 0u; i < 4u; ++i) {
        comb_l_[i].init(static_cast<size_t>(std::llround(static_cast<double>(kCombBaseL[i]) * sr_scale)));
        comb_r_[i].init(static_cast<size_t>(std::llround(static_cast<double>(kCombBaseR[i]) * sr_scale)));
    }
    for (size_t i = 0u; i < 2u; ++i) {
        ap_l_[i].init(static_cast<size_t>(std::llround(static_cast<double>(kApBaseL[i]) * sr_scale)));
        ap_r_[i].init(static_cast<size_t>(std::llround(static_cast<double>(kApBaseR[i]) * sr_scale)));
    }

    const size_t chorus_len = static_cast<size_t>(std::ceil(static_cast<double>(cfg_.sample_rate_hz) * 0.04)) + 16u;
    chorus_buf_l_.assign(chorus_len, 0.0f);
    chorus_buf_r_.assign(chorus_len, 0.0f);
    chorus_write_idx_ = 0u;
    chorus_lfo_phase_ = 0.0;
}

void AuxBEffectChain::reset() {
    for (auto& c : comb_l_) { c.clear(); }
    for (auto& c : comb_r_) { c.clear(); }
    for (auto& a : ap_l_)   { a.clear(); }
    for (auto& a : ap_r_)   { a.clear(); }
    std::fill(chorus_buf_l_.begin(), chorus_buf_l_.end(), 0.0f);
    std::fill(chorus_buf_r_.begin(), chorus_buf_r_.end(), 0.0f);
    chorus_write_idx_ = 0u;
    chorus_lfo_phase_ = 0.0;
}

void AuxBEffectChain::process_in_place(std::span<StereoFrame> frames) {
    const double lfo_inc   = kTwoPi * static_cast<double>(cfg_.chorus_rate_hz) / static_cast<double>(cfg_.sample_rate_hz);
    const float  sr_ms     = static_cast<float>(cfg_.sample_rate_hz) / 1000.0f;
    const float  base_d    = cfg_.chorus_base_ms * sr_ms;
    const float  depth_d   = cfg_.chorus_depth_ms * sr_ms;

    for (auto& f : frames) {
        const float dry_l = f.left;
        const float dry_r = f.right;

        // 1. Stereo Chorus AUX-B (quadrature LFO L/R decorrelation)
        chorus_buf_l_[chorus_write_idx_] = dry_l;
        chorus_buf_r_[chorus_write_idx_] = dry_r;

        const float mod_l = static_cast<float>(std::sin(chorus_lfo_phase_));
        const float mod_r = static_cast<float>(std::cos(chorus_lfo_phase_));
        const float ch_l  = read_frac_delay(chorus_buf_l_, chorus_write_idx_, base_d + depth_d * mod_l);
        const float ch_r  = read_frac_delay(chorus_buf_r_, chorus_write_idx_, base_d + depth_d * mod_r);

        chorus_write_idx_ = (chorus_write_idx_ + 1u) % chorus_buf_l_.size();
        chorus_lfo_phase_ += lfo_inc;
        if (chorus_lfo_phase_ >= kTwoPi) {
            chorus_lfo_phase_ -= kTwoPi;
        }

        // 2. Schroeder Multi-Tap Reverb (4 parallel damped combs + 2 series all-pass)
        const float mono_in = 0.5f * (dry_l + dry_r) * 0.25f;
        float rev_l = 0.0f;
        float rev_r = 0.0f;
        for (size_t i = 0u; i < 4u; ++i) {
            rev_l += comb_l_[i].process(mono_in, cfg_.reverb_room_size, cfg_.reverb_damping);
            rev_r += comb_r_[i].process(mono_in, cfg_.reverb_room_size, cfg_.reverb_damping);
        }
        for (size_t i = 0u; i < 2u; ++i) {
            rev_l = ap_l_[i].process(rev_l, 0.5f);
            rev_r = ap_r_[i].process(rev_r, 0.5f);
        }

        f.left  = dry_l + cfg_.chorus_wet * ch_l + cfg_.reverb_wet * rev_l;
        f.right = dry_r + cfg_.chorus_wet * ch_r + cfg_.reverb_wet * rev_r;
    }
}

// ============================================================================
// 3. SoftPeakLimiter
// ============================================================================

SoftPeakLimiter::SoftPeakLimiter(SoftLimiterConfig cfg) noexcept {
    configure(cfg);
}

void SoftPeakLimiter::configure(const SoftLimiterConfig& cfg) noexcept {
    cfg_                = cfg;
    cfg_.sample_rate_hz = std::max(8000u, cfg.sample_rate_hz);
    cfg_.ceiling        = std::clamp(cfg.ceiling, 0.2f, 1.0f);
    cfg_.threshold      = std::clamp(cfg.threshold, 0.1f, cfg_.ceiling * 0.95f);

    const double sr     = static_cast<double>(cfg_.sample_rate_hz);
    const double att_s  = std::max(0.0001, static_cast<double>(cfg_.attack_ms) * 0.001);
    const double rel_s  = std::max(0.001,  static_cast<double>(cfg_.release_ms) * 0.001);
    attack_coeff_       = static_cast<float>(std::exp(-1.0 / (att_s * sr)));
    release_coeff_      = static_cast<float>(std::exp(-1.0 / (rel_s * sr)));
    reset();
}

void SoftPeakLimiter::reset() noexcept {
    env_           = 0.0f;
    current_gain_  = 1.0f;
    peak_observed_ = 0.0f;
}

float SoftPeakLimiter::soft_clip_sample(float x) const noexcept {
    const float abs_x = std::abs(x);
    if (abs_x <= cfg_.threshold) {
        return x;
    }
    const float headroom = std::max(1e-4f, cfg_.ceiling - cfg_.threshold);
    const float excess   = (abs_x - cfg_.threshold) / headroom;
    const float shaped   = cfg_.threshold + headroom * std::tanh(excess);
    return (x >= 0.0f) ? shaped : -shaped;
}

void SoftPeakLimiter::process_in_place(std::span<StereoFrame> frames) noexcept {
    for (auto& f : frames) {
        const float peak = std::max(std::abs(f.left), std::abs(f.right));
        if (peak > env_) {
            env_ = attack_coeff_ * env_ + (1.0f - attack_coeff_) * peak;
        } else {
            env_ = release_coeff_ * env_ + (1.0f - release_coeff_) * peak;
        }

        const float target_gain = (env_ > cfg_.threshold) ? (cfg_.threshold / env_) : 1.0f;
        current_gain_           = std::min(1.0f, target_gain);

        f.left  = soft_clip_sample(f.left * current_gain_);
        f.right = soft_clip_sample(f.right * current_gain_);

        peak_observed_ = std::max(peak_observed_, std::max(std::abs(f.left), std::abs(f.right)));
    }
}

} // namespace vj::runtime
