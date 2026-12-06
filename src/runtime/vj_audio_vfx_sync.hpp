#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Audio-VFX Sync Engine
// Maps g_sys+0xAB8 VFX bitmask (SLOW / MACH / ZOOM / BURN_OUT) to smooth
// exponential pitch-ratio ramping, click-free mute/unmute gain envelopes,
// int16 saturation safety, and peak/underrun/clipping diagnostics.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "vj_audio_pipeline.hpp"

namespace vj::runtime {

// g_sys+0xAB8 VFX bitmask flags for audio synchronization
inline constexpr uint32_t kAudioVfxBitNone    = 0x00u;
inline constexpr uint32_t kAudioVfxBitSlow    = 0x01u;
inline constexpr uint32_t kAudioVfxBitMach    = 0x02u;
inline constexpr uint32_t kAudioVfxBitZoom    = 0x04u;
inline constexpr uint32_t kAudioVfxBitBurnOut = 0x10u;

struct AudioVfxSyncConfig {
    float    normal_pitch_ratio   = 1.00f;
    float    slow_pitch_ratio     = 0.65f;
    float    mach_pitch_ratio     = 1.38f;
    float    zoom_pitch_ratio     = 0.90f;
    float    burnout_pitch_ratio  = 0.78f;
    uint32_t pitch_ramp_subframes = 6u;   // Smooth exponential convergence window
    uint32_t mute_ramp_subframes  = 2u;   // Click-free mute/unmute ramp
    float    clip_threshold       = 0.99f;
};

struct AudioVfxStepReport {
    uint32_t        vfx_bitmask        = kAudioVfxBitNone;
    float           target_pitch_ratio = 1.0f;
    float           current_pitch_ratio = 1.0f;
    float           current_gain       = 1.0f;
    VfxTimeScaleMode applied_vfx_mode  = VfxTimeScaleMode::Normal;
    AudioPumpResult pump{};
    size_t          rendered_frames    = 0u;
    float           peak_abs_sample    = 0.0f;
    uint32_t        clipped_samples    = 0u;
    uint32_t        sanitized_nan_inf  = 0u;
};

struct AudioVfxSyncDiagnostics {
    uint64_t total_subframes_stepped = 0ull;
    uint64_t total_clipped_samples   = 0ull;
    uint64_t total_sanitized_nan_inf = 0ull;
    uint64_t underrun_events         = 0ull;
    float    max_peak_observed       = 0.0f;
    float    current_pitch_ratio     = 1.0f;
    float    target_pitch_ratio      = 1.0f;
    float    current_gain            = 1.0f;
    bool     muted                   = false;
};

class VjAudioVfxSync {
public:
    explicit VjAudioVfxSync(
        VjAudioPipeline& pipeline,
        const AudioVfxSyncConfig& cfg = AudioVfxSyncConfig{}
    ) noexcept;

    void reset() noexcept;

    // Computes target pitch ratio from g_sys+0xAB8 VFX bitmask.
    [[nodiscard]] float target_pitch_for_vfx_mask(uint32_t vfx_bitmask) const noexcept;
    [[nodiscard]] static VfxTimeScaleMode vfx_mode_for_mask(uint32_t vfx_bitmask) noexcept;

    // Controls click-free mute/unmute gain ramp.
    void set_muted(bool muted) noexcept;
    [[nodiscard]] bool is_muted() const noexcept { return muted_; }

    // Steps one audio subframe: updates smooth exponential pitch & gain ramps,
    // pumps VjAudioPipeline, pulls rendered stereo float block, sanitizes NaN/Inf,
    // and applies smooth gain envelope.
    AudioVfxStepReport step_subframe(
        uint32_t vfx_bitmask,
        std::span<float> out_interleaved_lr = {}
    );

    // Safe float [-1, 1] -> int16_t conversion with NaN/Inf & saturation protection.
    [[nodiscard]] static int16_t float_to_i16_clamped(float sample) noexcept;
    static void convert_to_i16_interleaved(
        std::span<const float> src_float,
        std::span<int16_t> dst_i16
    ) noexcept;

    [[nodiscard]] float current_pitch_ratio() const noexcept { return current_pitch_ratio_; }
    [[nodiscard]] float target_pitch_ratio() const noexcept { return target_pitch_ratio_; }
    [[nodiscard]] float current_gain() const noexcept { return current_gain_; }
    [[nodiscard]] AudioVfxSyncDiagnostics diagnostics() const noexcept;

private:
    static float compute_exp_alpha(uint32_t ramp_subframes) noexcept;

    VjAudioPipeline&   pipeline_;
    AudioVfxSyncConfig cfg_{};

    float    current_pitch_ratio_     = 1.0f;
    float    target_pitch_ratio_      = 1.0f;
    float    current_gain_            = 1.0f;
    float    target_gain_             = 1.0f;
    bool     muted_                   = false;

    uint64_t total_subframes_stepped_ = 0ull;
    uint64_t total_clipped_samples_   = 0ull;
    uint64_t total_sanitized_nan_inf_ = 0ull;
    float    max_peak_observed_       = 0.0f;
};

} // namespace vj::runtime
