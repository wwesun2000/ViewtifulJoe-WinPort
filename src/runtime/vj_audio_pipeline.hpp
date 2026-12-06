#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Unified 64-Voice AX DSP + Catmull-Rom Resampler
// + AUX-B Reverb/Chorus + Soft-Clip Limiter + WASAPI / Null-Sink Audio Pipeline
// Standalone C++20, zero <windows.h> dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "vj_audio_resampler.hpp"
#include "vj_dsp_voice_mixer.hpp"
#include "vj_wasapi_output.hpp"

namespace vj::runtime {

struct AudioPipelineConfig {
    uint32_t           dsp_rate_hz         = kDspNativeSampleRate; // 32000 Hz native GC AX rate
    uint32_t           output_rate_hz      = 48000u;               // 48000 Hz host WASAPI rate
    uint32_t           dsp_subframe_frames = 160u;                 // 5 ms @ 32 kHz
    AuxBConfig         aux_b{};
    SoftLimiterConfig  limiter{};
    WasapiOutputConfig wasapi{};
    bool               enable_aux_b        = true;
    bool               enable_limiter      = true;
};

struct AudioPumpResult {
    size_t dsp_frames_mixed = 0u;
    size_t resampled_frames = 0u;
    size_t frames_submitted = 0u;
    size_t frames_dropped   = 0u;
    float  peak_abs_output  = 0.0f;
    float  vfx_pitch_scale  = 1.0f;
    size_t active_voices    = 0u;
};

struct AudioPipelineStats {
    DspMixerStats     mixer{};
    WasapiOutputStats output{};
    VfxTimeScaleMode  vfx_mode                      = VfxTimeScaleMode::Normal;
    uint64_t          total_pumps                   = 0ull;
    uint64_t          total_dsp_frames              = 0ull;
    uint64_t          total_output_frames_generated = 0ull;
    uint64_t          total_output_frames_submitted = 0ull;
    float             limiter_gain_reduction        = 1.0f;
    float             limiter_peak_observed         = 0.0f;
    bool              aux_b_enabled                 = true;
    bool              limiter_enabled               = true;
};

class VjAudioPipeline {
public:
    explicit VjAudioPipeline(const AudioPipelineConfig& cfg = AudioPipelineConfig{});
    ~VjAudioPipeline();

    VjAudioPipeline(const VjAudioPipeline&) = delete;
    VjAudioPipeline& operator=(const VjAudioPipeline&) = delete;

    // Starts / stops the underlying WASAPI or HeadlessNullSink output.
    bool start(std::string& err_msg);
    void stop() noexcept;

    // Resets mixer voices, resampler history, AUX-B delay lines, limiter state, and counters.
    void reset();

    // Dynamic VFX time-scale pitch modulation (Normal=1.0x, Slow=0.5x, MachSpeed=1.25x).
    void set_vfx_time_scale(VfxTimeScaleMode mode) noexcept;
    [[nodiscard]] VfxTimeScaleMode vfx_time_scale() const noexcept { return mixer_.vfx_time_scale(); }
    [[nodiscard]] float current_vfx_pitch_scale() const noexcept {
        return VjDspVoiceMixer::pitch_scale_for_vfx(mixer_.vfx_time_scale());
    }

    // 64-voice AX mixer controls.
    uint64_t trigger_voice(const DspVoiceDesc& desc);
    bool release_voice(uint64_t handle) noexcept;
    bool stop_voice_immediate(uint64_t handle) noexcept;

    // Effect chain and sink controls.
    void set_aux_b_enabled(bool enabled) noexcept { aux_b_enabled_ = enabled; }
    void set_limiter_enabled(bool enabled) noexcept { limiter_enabled_ = enabled; }
    void configure_aux_b(const AuxBConfig& cfg);
    void configure_limiter(const SoftLimiterConfig& cfg) noexcept;
    void set_master_volume(float volume) noexcept;
    void set_muted(bool muted) noexcept;

    // End-to-end audio pump:
    // 64-voice 32kHz mix -> Catmull-Rom 32->48kHz -> AUX-B -> SoftPeakLimiter -> LockFreeAudioRing/WASAPI.
    AudioPumpResult pump_dsp_frames(size_t dsp_frame_count);
    AudioPumpResult pump_one_subframe();

    // Pulls rendered interleaved stereo frames (for HeadlessNullSink CI verification).
    size_t pull_rendered_block(std::span<float> dst_interleaved_lr) noexcept;

    [[nodiscard]] AudioPipelineStats stats() const noexcept;
    [[nodiscard]] uint32_t dsp_rate_hz() const noexcept { return dsp_rate_hz_; }
    [[nodiscard]] uint32_t output_rate_hz() const noexcept { return output_rate_hz_; }
    [[nodiscard]] uint32_t dsp_subframe_frames() const noexcept { return dsp_subframe_frames_; }

    [[nodiscard]] const VjDspVoiceMixer& mixer() const noexcept { return mixer_; }
    [[nodiscard]] VjDspVoiceMixer& mixer() noexcept { return mixer_; }

    [[nodiscard]] const StereoCatmullRomResampler& resampler() const noexcept { return resampler_; }
    [[nodiscard]] StereoCatmullRomResampler& resampler() noexcept { return resampler_; }

    [[nodiscard]] const AuxBEffectChain& aux_b() const noexcept { return aux_b_; }
    [[nodiscard]] AuxBEffectChain& aux_b() noexcept { return aux_b_; }

    [[nodiscard]] const SoftPeakLimiter& limiter() const noexcept { return limiter_; }
    [[nodiscard]] SoftPeakLimiter& limiter() noexcept { return limiter_; }

    [[nodiscard]] const VjWasapiOutput& output() const noexcept { return output_; }
    [[nodiscard]] VjWasapiOutput& output() noexcept { return output_; }

private:
    static WasapiOutputConfig normalize_wasapi_config(const AudioPipelineConfig& cfg) noexcept;
    static AuxBConfig normalize_aux_b_config(const AudioPipelineConfig& cfg) noexcept;
    static SoftLimiterConfig normalize_limiter_config(const AudioPipelineConfig& cfg) noexcept;

    uint32_t dsp_rate_hz_         = kDspNativeSampleRate;
    uint32_t output_rate_hz_      = 48000u;
    uint32_t dsp_subframe_frames_ = 160u;

    VjDspVoiceMixer           mixer_;
    StereoCatmullRomResampler resampler_;
    AuxBEffectChain           aux_b_;
    SoftPeakLimiter           limiter_;
    VjWasapiOutput            output_;

    bool aux_b_enabled_   = true;
    bool limiter_enabled_ = true;

    std::vector<DspMixerFrame> dsp_scratch_{};
    std::vector<StereoFrame>   stereo_in_scratch_{};
    std::vector<float>         interleaved_scratch_{};

    uint64_t total_pumps_                   = 0ull;
    uint64_t total_dsp_frames_              = 0ull;
    uint64_t total_output_frames_generated_ = 0ull;
    uint64_t total_output_frames_submitted_ = 0ull;
};

} // namespace vj::runtime
