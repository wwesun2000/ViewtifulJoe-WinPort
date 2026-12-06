#include "runtime/vj_prod_audio_vfx_wasapi_bridge.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace vj::runtime {

namespace {

constexpr float kPiF = 3.14159265358979323846f;
constexpr float kDpliiCenterCoeff = 0.70710678f;
constexpr float kDpliiSurroundLeftCoeff  = 0.86602540f;
constexpr float kDpliiSurroundRightCoeff = 0.50000000f;

inline float clamp_f32(float v, float lo, float hi) noexcept {
    return (std::max)(lo, (std::min)(hi, v));
}

} // namespace

size_t VjProdAudioVfxWasapiBridge::next_power_of_two(size_t n) noexcept {
    size_t p = 64u;
    while (p < n && p < (size_t{ 1u } << 20u)) {
        p <<= 1u;
    }
    return p;
}

float VjProdAudioVfxWasapiBridge::catmull_rom_4tap(
    float y0, float y1, float y2, float y3, float t
) noexcept {
    const float t2 = t * t;
    const float t3 = t2 * t;
    const float a0 = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
    const float a1 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
    const float a2 = -0.5f * y0 + 0.5f * y2;
    const float a3 = y1;
    return ((a0 * t3) + (a1 * t2) + (a2 * t) + a3);
}

float VjProdAudioVfxWasapiBridge::sanitize_finite(float x, uint32_t& sanitized_counter) noexcept {
    if (!std::isfinite(x)) {
        ++sanitized_counter;
        return 0.0f;
    }
    return x;
}

VjProdAudioVfxWasapiBridge::VjProdAudioVfxWasapiBridge(const ProdAudioBridgeConfig& cfg)
    : cfg_(cfg)
    , mix_matrix_(cfg.mix_matrix)
    , master_volume_(clamp_f32(cfg.master_volume, 0.0f, 2.0f))
    , muted_(cfg.muted)
{
    if (cfg_.dsp_rate_hz == 0u) {
        cfg_.dsp_rate_hz = kProdAudioDspRateHz;
    }
    if (cfg_.output_rate_hz == 0u) {
        cfg_.output_rate_hz = kProdAudioOutputRateHz;
    }
    if (cfg_.subframe_frames_32k == 0u) {
        cfg_.subframe_frames_32k = kProdAudioSubframe32k;
    }
    if (cfg_.period_frames_48k == 0u) {
        cfg_.period_frames_48k = kProdAudioSubframe48k;
    }
    cfg_.slow_pitch_ratio  = clamp_f32(cfg_.slow_pitch_ratio, 0.25f, 1.0f);
    cfg_.mach_pitch_ratio  = clamp_f32(cfg_.mach_pitch_ratio, 1.0f, 2.5f);
    cfg_.zoom_pitch_ratio  = clamp_f32(cfg_.zoom_pitch_ratio, 0.5f, 1.25f);
    cfg_.pitch_ramp_alpha  = clamp_f32(cfg_.pitch_ramp_alpha, 0.05f, 1.0f);
    cfg_.limiter_threshold = clamp_f32(cfg_.limiter_threshold, 0.25f, 0.99f);
    cfg_.limiter_ceiling   = clamp_f32(cfg_.limiter_ceiling, cfg_.limiter_threshold, 1.0f);

    configure_aux_reverb(cfg_.aux_reverb);

    ring_capacity_ = next_power_of_two((std::max)(size_t{ 256u }, static_cast<size_t>(cfg_.ring_capacity_frames)));
    ring_mask_     = ring_capacity_ - 1u;
    ring_storage_.assign(ring_capacity_ * 2u, 0.0f);

    aux_delay_ring_.assign(kProdAudioAuxDelayMaxFrames, StereoFrame{});
    mix_32k_scratch_.resize(cfg_.subframe_frames_32k);
    aux_send_scratch_.resize(cfg_.subframe_frames_32k);
    resampled_48k_scratch_.reserve(static_cast<size_t>(cfg_.subframe_frames_32k) * 4u);
    pcm16_float_scratch_.reserve(static_cast<size_t>(cfg_.period_frames_48k) * 4u);

    reset();
}

bool VjProdAudioVfxWasapiBridge::start(std::string& err_msg) {
    err_msg.clear();
    if (cfg_.dsp_rate_hz < 8000u || cfg_.output_rate_hz < 8000u) {
        err_msg = "Invalid audio sample rate configuration.";
        return false;
    }
    running_.store(true, std::memory_order_release);
    return true;
}

void VjProdAudioVfxWasapiBridge::stop() noexcept {
    running_.store(false, std::memory_order_release);
}

void VjProdAudioVfxWasapiBridge::reset() {
    for (auto& v : voices_) {
        v = VoiceSlot{};
    }
    next_handle_          = 1ull;
    next_age_order_       = 1ull;
    last_vfx_mask_        = kProdAudioVfxNone;
    smoothed_pitch_ratio_ = 1.0f;
    slow_lpf_l_           = 0.0f;
    slow_lpf_r_           = 0.0f;
    dplii_ap_state_       = 0.0f;
    prev_out_l_           = 0.0f;
    prev_out_r_           = 0.0f;
    has_prev_out_         = false;

    std::fill(aux_delay_ring_.begin(), aux_delay_ring_.end(), StereoFrame{});
    aux_write_pos_ = 0u;
    aux_lp_l_      = 0.0f;
    aux_lp_r_      = 0.0f;

    resampler_ = PhaseResamplerState{};

    latency_ = LatencyControllerState{};
    latency_.target_ms = clamp_f32(
        cfg_.latency_cfg.preferred_target_ms,
        cfg_.latency_cfg.min_target_ms,
        cfg_.latency_cfg.max_target_ms
    );

    limiter_env_ = 0.0f;

    ring_write_pos_.store(0ull, std::memory_order_relaxed);
    ring_read_pos_.store(0ull, std::memory_order_relaxed);
    std::fill(ring_storage_.begin(), ring_storage_.end(), 0.0f);

    total_subframes_            = 0ull;
    total_frames_32k_           = 0ull;
    total_frames_48k_           = 0ull;
    total_ring_pushed_          = 0ull;
    total_ring_popped_          = 0ull;
    total_underrun_events_      = 0ull;
    total_underrun_frames_      = 0ull;
    total_overrun_frames_       = 0ull;
    total_voice_steals_         = 0ull;
    total_adpcm_frames_decoded_ = 0ull;
    total_non_finite_sanitized_ = 0ull;
    total_clipped_samples_      = 0ull;
    max_peak_observed_          = 0.0f;
    underrun_since_last_pump_   = false;
}

void VjProdAudioVfxWasapiBridge::set_master_volume(float volume) noexcept {
    if (!std::isfinite(volume)) {
        return;
    }
    master_volume_ = clamp_f32(volume, 0.0f, 2.0f);
}

void VjProdAudioVfxWasapiBridge::configure_aux_reverb(const ProdAudioAuxReverbConfig& cfg) noexcept {
    cfg_.aux_reverb.enabled        = cfg.enabled;
    cfg_.aux_reverb.delay_ms_left  = (std::max)(1u, (std::min)(390u, cfg.delay_ms_left));
    cfg_.aux_reverb.delay_ms_right = (std::max)(1u, (std::min)(390u, cfg.delay_ms_right));
    cfg_.aux_reverb.feedback_left  = clamp_f32(cfg.feedback_left, 0.0f, 0.90f);
    cfg_.aux_reverb.feedback_right = clamp_f32(cfg.feedback_right, 0.0f, 0.90f);
    cfg_.aux_reverb.wet_mix        = clamp_f32(cfg.wet_mix, 0.0f, 1.0f);
    cfg_.aux_reverb.damping        = clamp_f32(cfg.damping, 0.0f, 0.95f);
}

size_t VjProdAudioVfxWasapiBridge::decode_gc_dsp_adpcm(
    std::span<const uint8_t> adpcm_bytes,
    const std::array<int16_t, 16>& coefs,
    int16_t init_yn1,
    int16_t init_yn2,
    std::vector<float>& out_pcm
) {
    out_pcm.clear();
    const size_t num_frames = adpcm_bytes.size() / 8u;
    if (num_frames == 0u) {
        return 0u;
    }
    out_pcm.reserve(num_frames * 14u);

    int32_t yn1 = static_cast<int32_t>(init_yn1);
    int32_t yn2 = static_cast<int32_t>(init_yn2);

    for (size_t f = 0u; f < num_frames; ++f) {
        const size_t base   = f * 8u;
        const uint8_t hdr   = adpcm_bytes[base];
        const uint32_t pred = static_cast<uint32_t>((hdr >> 4u) & 0x07u);
        const uint32_t exp  = static_cast<uint32_t>(hdr & 0x0Fu);
        const int32_t scale = 1 << ((std::min)(exp, 12u));
        const int32_t c1    = static_cast<int32_t>(coefs[pred * 2u]);
        const int32_t c2    = static_cast<int32_t>(coefs[pred * 2u + 1u]);

        for (size_t b = 1u; b < 8u; ++b) {
            const uint8_t byte_val = adpcm_bytes[base + b];
            for (int shift = 4; shift >= 0; shift -= 4) {
                int32_t nibble = static_cast<int32_t>((byte_val >> shift) & 0x0Fu);
                if (nibble >= 8) {
                    nibble -= 16;
                }
                const int32_t raw = ((nibble * scale) << 11) + 1024 + (c1 * yn1 + c2 * yn2);
                const int32_t clamped = (std::max)(-32768, (std::min)(32767, raw >> 11));
                yn2 = yn1;
                yn1 = clamped;
                out_pcm.push_back(static_cast<float>(clamped) / 32768.0f);
            }
        }
    }
    return num_frames;
}

uint64_t VjProdAudioVfxWasapiBridge::allocate_voice_slot(
    const ProdAudioVoiceDesc& desc,
    std::vector<float>&& decoded_pcm,
    bool* out_stole
) {
    if (out_stole != nullptr) {
        *out_stole = false;
    }
    if (decoded_pcm.empty()) {
        return 0ull;
    }

    size_t target_idx = kProdAudioMaxVoices;
    for (size_t i = 0u; i < kProdAudioMaxVoices; ++i) {
        if (!voices_[i].active) {
            target_idx = i;
            break;
        }
    }

    if (target_idx == kProdAudioMaxVoices) {
        // Steal lowest-priority (and oldest on tie) voice.
        size_t victim = 0u;
        for (size_t i = 1u; i < kProdAudioMaxVoices; ++i) {
            const bool lower_prio = voices_[i].priority < voices_[victim].priority;
            const bool same_prio_older = (voices_[i].priority == voices_[victim].priority) &&
                                         (voices_[i].age_order < voices_[victim].age_order);
            if (lower_prio || same_prio_older) {
                victim = i;
            }
        }
        target_idx = victim;
        ++total_voice_steals_;
        if (out_stole != nullptr) {
            *out_stole = true;
        }
    }

    VoiceSlot& slot = voices_[target_idx];
    slot.active          = true;
    slot.releasing       = false;
    slot.loop_enabled    = desc.loop_enabled;
    slot.handle          = next_handle_++;
    slot.priority        = desc.priority;
    slot.age_order       = next_age_order_++;
    slot.gain_left       = clamp_f32(desc.gain_left, 0.0f, 2.0f);
    slot.gain_right      = clamp_f32(desc.gain_right, 0.0f, 2.0f);
    slot.center_send     = clamp_f32(desc.center_send, 0.0f, 1.0f);
    slot.surround_send   = clamp_f32(desc.surround_send, -1.0f, 1.0f);
    slot.aux_reverb_send = clamp_f32(desc.aux_reverb_send, 0.0f, 1.0f);
    slot.base_pitch      = clamp_f32(desc.base_pitch, 0.125f, 4.0f);
    slot.env_gain        = 0.05f;
    slot.cursor          = 0.0;
    slot.pcm             = std::move(decoded_pcm);
    return slot.handle;
}

uint64_t VjProdAudioVfxWasapiBridge::trigger_pcm16_voice(
    const ProdAudioVoiceDesc& desc,
    std::span<const int16_t> pcm_samples,
    bool* out_stole
) {
    std::vector<float> pcm;
    pcm.reserve(pcm_samples.size());
    for (int16_t s : pcm_samples) {
        pcm.push_back(static_cast<float>(s) / 32768.0f);
    }
    return allocate_voice_slot(desc, std::move(pcm), out_stole);
}

uint64_t VjProdAudioVfxWasapiBridge::trigger_adpcm_voice(
    const ProdAudioVoiceDesc& desc,
    std::span<const uint8_t> adpcm_bytes,
    bool* out_stole
) {
    std::vector<float> pcm;
    const size_t frames_decoded = decode_gc_dsp_adpcm(
        adpcm_bytes,
        desc.adpcm_coefs,
        desc.adpcm_init_yn1,
        desc.adpcm_init_yn2,
        pcm
    );
    total_adpcm_frames_decoded_ += static_cast<uint64_t>(frames_decoded);
    return allocate_voice_slot(desc, std::move(pcm), out_stole);
}

bool VjProdAudioVfxWasapiBridge::release_voice(uint64_t handle) noexcept {
    for (auto& v : voices_) {
        if (v.active && v.handle == handle) {
            v.releasing = true;
            return true;
        }
    }
    return false;
}

bool VjProdAudioVfxWasapiBridge::stop_voice(uint64_t handle) noexcept {
    for (auto& v : voices_) {
        if (v.active && v.handle == handle) {
            v.active = false;
            v.pcm.clear();
            return true;
        }
    }
    return false;
}

uint32_t VjProdAudioVfxWasapiBridge::active_voice_count() const noexcept {
    uint32_t count = 0u;
    for (const auto& v : voices_) {
        if (v.active) {
            ++count;
        }
    }
    return count;
}

float VjProdAudioVfxWasapiBridge::target_pitch_for_vfx(uint32_t vfx_bitmask) const noexcept {
    const bool has_slow = (vfx_bitmask & kProdAudioVfxSlow) != 0u;
    const bool has_mach = (vfx_bitmask & kProdAudioVfxMach) != 0u;
    const bool has_zoom = (vfx_bitmask & kProdAudioVfxZoom) != 0u;

    float ratio = 1.0f;
    if (has_slow && !has_mach) {
        ratio = cfg_.slow_pitch_ratio;
    } else if (has_mach && !has_slow) {
        ratio = cfg_.mach_pitch_ratio;
    } else if (has_slow && has_mach) {
        ratio = 0.5f * (cfg_.slow_pitch_ratio + cfg_.mach_pitch_ratio);
    }

    if (has_zoom) {
        ratio *= cfg_.zoom_pitch_ratio;
    }
    return clamp_f32(ratio, 0.25f, 2.5f);
}

void VjProdAudioVfxWasapiBridge::apply_aux_reverb_in_place(
    std::span<StereoFrame> dry_frames,
    std::span<const StereoFrame> send_frames
) noexcept {
    if (!cfg_.aux_reverb.enabled || aux_delay_ring_.empty()) {
        return;
    }
    const uint32_t ring_sz = static_cast<uint32_t>(aux_delay_ring_.size());
    const uint32_t delay_l = (std::max)(
        1u,
        (std::min)(ring_sz - 1u, (cfg_.aux_reverb.delay_ms_left * cfg_.dsp_rate_hz) / 1000u)
    );
    const uint32_t delay_r = (std::max)(
        1u,
        (std::min)(ring_sz - 1u, (cfg_.aux_reverb.delay_ms_right * cfg_.dsp_rate_hz) / 1000u)
    );
    const float fb_l = cfg_.aux_reverb.feedback_left;
    const float fb_r = cfg_.aux_reverb.feedback_right;
    const float wet  = cfg_.aux_reverb.wet_mix;
    const float damp = cfg_.aux_reverb.damping;
    const float keep = 1.0f - damp;

    const size_t count = (std::min)(dry_frames.size(), send_frames.size());
    for (size_t i = 0u; i < count; ++i) {
        const uint32_t rpos_l = (aux_write_pos_ + ring_sz - delay_l) % ring_sz;
        const uint32_t rpos_r = (aux_write_pos_ + ring_sz - delay_r) % ring_sz;

        const float tap_l = aux_delay_ring_[rpos_l].left;
        const float tap_r = aux_delay_ring_[rpos_r].right;

        aux_lp_l_ = keep * tap_l + damp * aux_lp_l_;
        aux_lp_r_ = keep * tap_r + damp * aux_lp_r_;

        aux_delay_ring_[aux_write_pos_].left  = send_frames[i].left  + aux_lp_l_ * fb_l;
        aux_delay_ring_[aux_write_pos_].right = send_frames[i].right + aux_lp_r_ * fb_r;
        aux_write_pos_ = (aux_write_pos_ + 1u) % ring_sz;

        dry_frames[i].left  += aux_lp_l_ * wet;
        dry_frames[i].right += aux_lp_r_ * wet;
    }
}

void VjProdAudioVfxWasapiBridge::resample_continuous(
    std::span<const StereoFrame> in_32k,
    double step_ratio,
    std::vector<StereoFrame>& out_48k
) {
    out_48k.clear();
    if (in_32k.empty()) {
        return;
    }

    const double clamped_step = (std::max)(0.1, (std::min)(4.0, step_ratio));
    if (!resampler_.primed) {
        const StereoFrame first = in_32k[0];
        resampler_.history = { first, first, first, first };
        resampler_.phase   = 0.0;
        resampler_.primed  = true;
    }

    for (const StereoFrame& sample : in_32k) {
        resampler_.history[0] = resampler_.history[1];
        resampler_.history[1] = resampler_.history[2];
        resampler_.history[2] = resampler_.history[3];
        resampler_.history[3] = sample;

        while (resampler_.phase < 1.0) {
            const float t = static_cast<float>(resampler_.phase);
            StereoFrame f{};
            f.left = catmull_rom_4tap(
                resampler_.history[0].left,
                resampler_.history[1].left,
                resampler_.history[2].left,
                resampler_.history[3].left,
                t
            );
            f.right = catmull_rom_4tap(
                resampler_.history[0].right,
                resampler_.history[1].right,
                resampler_.history[2].right,
                resampler_.history[3].right,
                t
            );
            out_48k.push_back(f);
            resampler_.phase += clamped_step;
        }
        resampler_.phase -= 1.0;
    }
}

void VjProdAudioVfxWasapiBridge::apply_soft_limiter_in_place(
    std::span<StereoFrame> frames,
    uint32_t& sanitized_counter,
    uint32_t& clipped_counter,
    float& peak_abs
) noexcept {
    const float thresh  = cfg_.limiter_threshold;
    const float ceil    = cfg_.limiter_ceiling;
    const float knee    = (std::max)(0.01f, ceil - thresh);

    auto soft_limit = [&](float x) noexcept -> float {
        x = sanitize_finite(x, sanitized_counter);
        const float ax = std::fabs(x);
        if (ax <= thresh) {
            return x;
        }
        ++clipped_counter;
        const float excess = (ax - thresh) / knee;
        const float shaped = thresh + knee * std::tanh(excess);
        const float bounded = (std::min)(ceil, shaped);
        return (x >= 0.0f) ? bounded : -bounded;
    };

    for (auto& f : frames) {
        const float in_peak = (std::max)(std::fabs(sanitize_finite(f.left, sanitized_counter)),
                                         std::fabs(sanitize_finite(f.right, sanitized_counter)));
        const float alpha = (in_peak > limiter_env_) ? 0.35f : 0.02f;
        limiter_env_ += alpha * (in_peak - limiter_env_);
        const float gain = (limiter_env_ > thresh) ? (thresh / (std::max)(limiter_env_, 1e-6f)) : 1.0f;

        f.left  = soft_limit(f.left * gain);
        f.right = soft_limit(f.right * gain);

        const float out_peak = (std::max)(std::fabs(f.left), std::fabs(f.right));
        if (out_peak > peak_abs) {
            peak_abs = out_peak;
        }
    }
}

AudLatDecision VjProdAudioVfxWasapiBridge::update_latency_controller(
    float buffered_ms,
    float host_frame_ms,
    bool had_underrun,
    bool had_overrun
) noexcept {
    ++latency_.total_updates;
    const float min_ms = (std::max)(1.0f, cfg_.latency_cfg.min_target_ms);
    const float max_ms = (std::max)(min_ms, cfg_.latency_cfg.max_target_ms);
    const float pref_ms = clamp_f32(cfg_.latency_cfg.preferred_target_ms, min_ms, max_ms);

    if (latency_.has_prev_frame) {
        const float delta = std::fabs(host_frame_ms - latency_.prev_frame_ms);
        latency_.jitter_ema_ms = 0.85f * latency_.jitter_ema_ms + 0.15f * delta;
    }
    latency_.prev_frame_ms  = host_frame_ms;
    latency_.has_prev_frame = true;

    if (had_underrun) {
        ++latency_.total_underruns;
        latency_.stable_streak = 0u;
        latency_.target_ms = clamp_f32(
            latency_.target_ms + cfg_.latency_cfg.underrun_boost_ms,
            min_ms,
            max_ms
        );
    } else if (had_overrun) {
        ++latency_.total_overruns;
        latency_.stable_streak = 0u;
        latency_.target_ms = clamp_f32(
            latency_.target_ms - cfg_.latency_cfg.relax_step_ms,
            min_ms,
            max_ms
        );
    } else {
        ++latency_.stable_streak;
        if (latency_.stable_streak >= cfg_.latency_cfg.stable_frames_before_relax &&
            latency_.target_ms > pref_ms) {
            latency_.target_ms = (std::max)(pref_ms, latency_.target_ms - cfg_.latency_cfg.relax_step_ms);
        }
    }

    const bool vfx_guard = latency_.vfx_guard_remaining > 0u;
    if (latency_.vfx_guard_remaining > 0u) {
        --latency_.vfx_guard_remaining;
    }

    const float effective_target_ms = clamp_f32(
        latency_.target_ms + (vfx_guard ? cfg_.latency_cfg.vfx_transition_guard_ms : 0.0f),
        min_ms,
        max_ms
    );

    const float err_ms   = buffered_ms - effective_target_ms;
    const float max_skew = clamp_f32(cfg_.latency_cfg.max_rate_skew, 0.0f, 0.05f);
    // If buffer is above target, slightly increase step_ratio (produce slightly fewer 48k frames);
    // if below target, slightly decrease step_ratio (produce slightly more 48k frames).
    const float skew     = clamp_f32(err_ms * 0.0015f, -max_skew, max_skew);

    AudLatDecision dec{};
    dec.target_watermark_ms     = effective_target_ms;
    dec.target_watermark_frames = static_cast<uint32_t>(
        std::lround((static_cast<double>(effective_target_ms) * static_cast<double>(cfg_.output_rate_hz)) / 1000.0)
    );
    dec.rate_adjust_ratio       = 1.0f + skew;
    dec.jitter_ema_ms           = latency_.jitter_ema_ms;
    dec.vfx_guard_active        = vfx_guard;
    return dec;
}

size_t VjProdAudioVfxWasapiBridge::ring_buffered_frames() const noexcept {
    const uint64_t w = ring_write_pos_.load(std::memory_order_acquire);
    const uint64_t r = ring_read_pos_.load(std::memory_order_acquire);
    return static_cast<size_t>(w - r);
}

size_t VjProdAudioVfxWasapiBridge::ring_push_frames(std::span<const StereoFrame> frames) noexcept {
    const uint64_t w    = ring_write_pos_.load(std::memory_order_relaxed);
    const uint64_t r    = ring_read_pos_.load(std::memory_order_acquire);
    const size_t used   = static_cast<size_t>(w - r);
    const size_t avail  = (used < ring_capacity_) ? (ring_capacity_ - used) : 0u;
    const size_t to_put = (std::min)(frames.size(), avail);

    for (size_t i = 0u; i < to_put; ++i) {
        const size_t idx = static_cast<size_t>((w + static_cast<uint64_t>(i)) & ring_mask_) * 2u;
        ring_storage_[idx]      = frames[i].left;
        ring_storage_[idx + 1u] = frames[i].right;
    }

    ring_write_pos_.store(w + static_cast<uint64_t>(to_put), std::memory_order_release);
    total_ring_pushed_ += static_cast<uint64_t>(to_put);
    if (to_put < frames.size()) {
        total_overrun_frames_ += static_cast<uint64_t>(frames.size() - to_put);
    }
    return to_put;
}

size_t VjProdAudioVfxWasapiBridge::ring_pop_frames(std::span<float> dst_interleaved_lr) noexcept {
    const size_t req_frames = dst_interleaved_lr.size() / 2u;
    if (req_frames == 0u) {
        return 0u;
    }

    const uint64_t r     = ring_read_pos_.load(std::memory_order_relaxed);
    const uint64_t w     = ring_write_pos_.load(std::memory_order_acquire);
    const size_t avail   = static_cast<size_t>(w - r);
    const size_t to_read = (std::min)(req_frames, avail);

    const float gain = muted_ ? 0.0f : master_volume_;
    for (size_t i = 0u; i < to_read; ++i) {
        const size_t idx = static_cast<size_t>((r + static_cast<uint64_t>(i)) & ring_mask_) * 2u;
        dst_interleaved_lr[i * 2u]      = ring_storage_[idx] * gain;
        dst_interleaved_lr[i * 2u + 1u] = ring_storage_[idx + 1u] * gain;
    }

    ring_read_pos_.store(r + static_cast<uint64_t>(to_read), std::memory_order_release);
    total_ring_popped_ += static_cast<uint64_t>(to_read);

    if (to_read < req_frames) {
        for (size_t i = to_read; i < req_frames; ++i) {
            dst_interleaved_lr[i * 2u]      = 0.0f;
            dst_interleaved_lr[i * 2u + 1u] = 0.0f;
        }
        ++total_underrun_events_;
        total_underrun_frames_ += static_cast<uint64_t>(req_frames - to_read);
        underrun_since_last_pump_ = true;
    }
    return to_read;
}

ProdAudioSubframeReport VjProdAudioVfxWasapiBridge::pump_subframe(
    uint32_t vfx_bitmask,
    float host_frame_ms
) {
    ProdAudioSubframeReport report{};
    report.subframe_index = total_subframes_;
    report.vfx_bitmask    = vfx_bitmask;

    if (vfx_bitmask != last_vfx_mask_) {
        latency_.vfx_guard_remaining = 20u;
        last_vfx_mask_ = vfx_bitmask;
    }

    const float target_pitch = target_pitch_for_vfx(vfx_bitmask);
    report.target_pitch_ratio = target_pitch;

    const size_t n32 = cfg_.subframe_frames_32k;
    mix_32k_scratch_.assign(n32, StereoFrame{});
    aux_send_scratch_.assign(n32, StereoFrame{});

    // Per-sample smooth pitch ramp across the 5 ms subframe prevents clicks on Slow/Mach switches.
    const float pitch_start = smoothed_pitch_ratio_;
    const float pitch_end   = smoothed_pitch_ratio_ + cfg_.pitch_ramp_alpha * (target_pitch - smoothed_pitch_ratio_);
    const float inv_n32     = (n32 > 1u) ? (1.0f / static_cast<float>(n32 - 1u)) : 1.0f;

    const bool slow_active = (vfx_bitmask & kProdAudioVfxSlow) != 0u;
    const float lpf_omega  = 2.0f * kPiF * clamp_f32(cfg_.slow_lpf_cutoff_hz, 400.0f, 14000.0f) /
                             static_cast<float>(cfg_.dsp_rate_hz);
    const float lpf_alpha  = clamp_f32(lpf_omega / (1.0f + lpf_omega), 0.02f, 1.0f);

    uint32_t active_count = 0u;
    for (auto& v : voices_) {
        if (!v.active || v.pcm.empty()) {
            continue;
        }
        ++active_count;

        const size_t pcm_len = v.pcm.size();
        for (size_t i = 0u; i < n32; ++i) {
            if (!v.active) {
                break;
            }
            const float frac_sub = static_cast<float>(i) * inv_n32;
            const float cur_pitch = pitch_start + (pitch_end - pitch_start) * frac_sub;

            // Smooth attack / release envelope.
            if (v.releasing) {
                v.env_gain = (std::max)(0.0f, v.env_gain - 0.015f);
                if (v.env_gain <= 1e-5f) {
                    v.active = false;
                    break;
                }
            } else if (v.env_gain < 1.0f) {
                v.env_gain = (std::min)(1.0f, v.env_gain + 0.05f);
            }

            const size_t idx0 = static_cast<size_t>(v.cursor);
            size_t idx1 = idx0 + 1u;
            if (idx1 >= pcm_len) {
                idx1 = v.loop_enabled ? 0u : (pcm_len - 1u);
            }
            const float frac = static_cast<float>(v.cursor - static_cast<double>(idx0));
            const float sample = (v.pcm[idx0] + (v.pcm[idx1] - v.pcm[idx0]) * frac) * v.env_gain;

            const float ch_l = sample * v.gain_left;
            const float ch_r = sample * v.gain_right;
            const float ch_c = sample * v.center_send;
            const float ch_s = sample * v.surround_send;

            float out_l = ch_l;
            float out_r = ch_r;
            if (mix_matrix_ == ProdAudioMixMatrix::Mono) {
                const float mono = 0.5f * (ch_l + ch_r) + kDpliiCenterCoeff * ch_c;
                out_l = mono;
                out_r = mono;
            } else if (mix_matrix_ == ProdAudioMixMatrix::Stereo) {
                out_l = ch_l + kDpliiCenterCoeff * ch_c;
                out_r = ch_r + kDpliiCenterCoeff * ch_c;
            } else {
                // Dolby Pro Logic II matrix encode (Lt/Rt with 1st-order all-pass phase shift on surround).
                const float ap_out = -0.5f * ch_s + dplii_ap_state_;
                dplii_ap_state_    = ch_s + 0.5f * ap_out;
                out_l = ch_l + kDpliiCenterCoeff * ch_c - kDpliiSurroundLeftCoeff * ap_out;
                out_r = ch_r + kDpliiCenterCoeff * ch_c + kDpliiSurroundRightCoeff * ap_out;
            }

            mix_32k_scratch_[i].left  += out_l;
            mix_32k_scratch_[i].right += out_r;
            aux_send_scratch_[i].left  += out_l * v.aux_reverb_send;
            aux_send_scratch_[i].right += out_r * v.aux_reverb_send;

            v.cursor += static_cast<double>(v.base_pitch * cur_pitch);
            if (v.cursor >= static_cast<double>(pcm_len)) {
                if (v.loop_enabled) {
                    while (v.cursor >= static_cast<double>(pcm_len)) {
                        v.cursor -= static_cast<double>(pcm_len);
                    }
                } else {
                    v.active = false;
                }
            }
        }
    }

    smoothed_pitch_ratio_ = pitch_end;
    report.smoothed_pitch_ratio = smoothed_pitch_ratio_;
    report.active_voices = active_count;

    // Apply Slow-VFX warm low-pass filter to 32 kHz mix bus.
    if (slow_active) {
        for (auto& f : mix_32k_scratch_) {
            slow_lpf_l_ += lpf_alpha * (f.left  - slow_lpf_l_);
            slow_lpf_r_ += lpf_alpha * (f.right - slow_lpf_r_);
            f.left  = slow_lpf_l_;
            f.right = slow_lpf_r_;
        }
    } else if (!mix_32k_scratch_.empty()) {
        slow_lpf_l_ = mix_32k_scratch_.back().left;
        slow_lpf_r_ = mix_32k_scratch_.back().right;
    }

    apply_aux_reverb_in_place(mix_32k_scratch_, aux_send_scratch_);

    // Compute dynamic latency decision before resampling so rate skew gently steers ring fill.
    const size_t pre_buffered = ring_buffered_frames();
    const float pre_buffered_ms =
        (static_cast<float>(pre_buffered) * 1000.0f) / static_cast<float>(cfg_.output_rate_hz);
    const bool had_underrun = underrun_since_last_pump_;
    underrun_since_last_pump_ = false;

    const double base_step = static_cast<double>(cfg_.dsp_rate_hz) / static_cast<double>(cfg_.output_rate_hz);
    const AudLatDecision pre_dec = update_latency_controller(
        pre_buffered_ms,
        host_frame_ms,
        had_underrun,
        false
    );
    const double adjusted_step = base_step * static_cast<double>(pre_dec.rate_adjust_ratio);

    resample_continuous(mix_32k_scratch_, adjusted_step, resampled_48k_scratch_);

    uint32_t sanitized = 0u;
    uint32_t clipped   = 0u;
    float peak_abs     = 0.0f;
    apply_soft_limiter_in_place(resampled_48k_scratch_, sanitized, clipped, peak_abs);

    // Measure maximum sample-to-sample jump across subframe boundary for continuity diagnostics.
    float max_delta = 0.0f;
    for (const auto& f : resampled_48k_scratch_) {
        if (has_prev_out_) {
            const float dl = std::fabs(f.left  - prev_out_l_);
            const float dr = std::fabs(f.right - prev_out_r_);
            max_delta = (std::max)(max_delta, (std::max)(dl, dr));
        }
        prev_out_l_  = f.left;
        prev_out_r_  = f.right;
        has_prev_out_ = true;
    }

    const size_t pushed = ring_push_frames(resampled_48k_scratch_);
    const bool overrun  = pushed < resampled_48k_scratch_.size();
    if (overrun) {
        ++latency_.total_overruns;
    }

    const size_t post_buffered = ring_buffered_frames();
    const float post_buffered_ms =
        (static_cast<float>(post_buffered) * 1000.0f) / static_cast<float>(cfg_.output_rate_hz);

    ++total_subframes_;
    total_frames_32k_           += static_cast<uint64_t>(n32);
    total_frames_48k_           += static_cast<uint64_t>(resampled_48k_scratch_.size());
    total_non_finite_sanitized_ += static_cast<uint64_t>(sanitized);
    total_clipped_samples_      += static_cast<uint64_t>(clipped);
    if (peak_abs > max_peak_observed_) {
        max_peak_observed_ = peak_abs;
    }

    report.frames_32k_mixed     = n32;
    report.frames_48k_produced  = resampled_48k_scratch_.size();
    report.frames_pushed        = pushed;
    report.ring_buffered_frames = post_buffered;
    report.ring_buffered_ms     = post_buffered_ms;
    report.peak_abs_sample      = peak_abs;
    report.max_step_delta       = max_delta;
    report.sanitized_non_finite = sanitized;
    report.clipped_samples      = clipped;
    report.underrun_occurred    = had_underrun;
    report.overrun_occurred     = overrun;
    report.latency_decision     = pre_dec;
    return report;
}

size_t VjProdAudioVfxWasapiBridge::consume_wasapi_block(std::span<float> dst_interleaved_lr) noexcept {
    return ring_pop_frames(dst_interleaved_lr);
}

size_t VjProdAudioVfxWasapiBridge::consume_wasapi_pcm16(
    std::span<int16_t> dst_interleaved_lr,
    uint32_t* out_sanitized,
    uint32_t* out_clipped
) noexcept {
    const size_t sample_count = (dst_interleaved_lr.size() / 2u) * 2u;
    if (sample_count == 0u) {
        if (out_sanitized != nullptr) { *out_sanitized = 0u; }
        if (out_clipped != nullptr)   { *out_clipped   = 0u; }
        return 0u;
    }
    if (pcm16_float_scratch_.size() < sample_count) {
        pcm16_float_scratch_.resize(sample_count, 0.0f);
    }
    std::span<float> float_view(pcm16_float_scratch_.data(), sample_count);
    const size_t popped = ring_pop_frames(float_view);
    float_to_pcm16(float_view, dst_interleaved_lr.subspan(0u, sample_count), out_sanitized, out_clipped);
    return popped;
}

void VjProdAudioVfxWasapiBridge::float_to_pcm16(
    std::span<const float> src_lr,
    std::span<int16_t> dst_i16,
    uint32_t* out_sanitized,
    uint32_t* out_clipped
) noexcept {
    uint32_t sanitized = 0u;
    uint32_t clipped   = 0u;
    const size_t n = (std::min)(src_lr.size(), dst_i16.size());
    for (size_t i = 0u; i < n; ++i) {
        float v = src_lr[i];
        if (!std::isfinite(v)) {
            ++sanitized;
            v = 0.0f;
        }
        if (v > 1.0f) {
            ++clipped;
            v = 1.0f;
        } else if (v < -1.0f) {
            ++clipped;
            v = -1.0f;
        }
        const int32_t scaled = static_cast<int32_t>(std::lround(static_cast<double>(v) * 32767.0));
        dst_i16[i] = static_cast<int16_t>((std::max)(-32768, (std::min)(32767, scaled)));
    }
    if (out_sanitized != nullptr) {
        *out_sanitized = sanitized;
    }
    if (out_clipped != nullptr) {
        *out_clipped = clipped;
    }
}

ProdAudioBridgeStats VjProdAudioVfxWasapiBridge::stats() const noexcept {
    ProdAudioBridgeStats s{};
    s.running                    = running_.load(std::memory_order_acquire);
    s.sink_mode                  = cfg_.sink_mode;
    s.mix_matrix                 = mix_matrix_;
    s.total_subframes            = total_subframes_;
    s.total_frames_32k           = total_frames_32k_;
    s.total_frames_48k           = total_frames_48k_;
    s.total_ring_pushed          = total_ring_pushed_;
    s.total_ring_popped          = total_ring_popped_;
    s.total_underrun_events      = total_underrun_events_;
    s.total_underrun_frames      = total_underrun_frames_;
    s.total_overrun_frames       = total_overrun_frames_;
    s.total_voice_steals         = total_voice_steals_;
    s.total_adpcm_frames_decoded = total_adpcm_frames_decoded_;
    s.total_non_finite_sanitized = total_non_finite_sanitized_;
    s.total_clipped_samples      = total_clipped_samples_;
    s.max_peak_observed          = max_peak_observed_;
    s.current_buffered_frames    = ring_buffered_frames();
    s.active_voices              = active_voice_count();

    s.latency_stats.total_updates             = latency_.total_updates;
    s.latency_stats.total_underruns           = latency_.total_underruns;
    s.latency_stats.total_overruns            = latency_.total_overruns;
    s.latency_stats.consecutive_stable_frames = latency_.stable_streak;
    s.latency_stats.current_target_ms         = latency_.target_ms;
    s.latency_stats.jitter_ema_ms             = latency_.jitter_ema_ms;
    return s;
}

} // namespace vj::runtime
