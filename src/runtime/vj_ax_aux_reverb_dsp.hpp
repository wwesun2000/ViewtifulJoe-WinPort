#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin AXAux Stereo Reverb, Delay &
// Chorus Effect Filter Bank (Aux-A / Aux-B with Soft-Clipping)
// Standalone C++20; uses distinct AxAux* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr uint32_t kAxAuxDefaultSampleRate = 32000u;

enum class AxAuxBusId : uint8_t {
    AuxA = 0u,
    AuxB = 1u
};

enum class AxAuxEffectMode : uint8_t {
    Bypass = 0u,
    StereoDelay,
    ReverbStd,
    Chorus
};

struct AxAuxReverbParams {
    AxAuxEffectMode mode = AxAuxEffectMode::ReverbStd;
    float delay_ms_left = 29.0f;
    float delay_ms_right = 37.0f;
    float feedback = 0.55f;       // clamped to [0.0, 0.95] for unconditional stability
    float damping = 0.25f;        // one-pole low-pass damping [0.0, 0.95]
    float wet_mix = 0.40f;        // [0.0, 1.0]
    float dry_mix = 1.00f;        // [0.0, 1.0]
    float chorus_rate_hz = 1.5f;  // LFO rate for Chorus mode
    float chorus_depth_ms = 2.5f; // LFO modulation depth in ms
};

using AxAuxBusCallback = std::function<void(std::span<float> left, std::span<float> right)>;

struct AxAuxBusStats {
    uint64_t frames_processed = 0ull;
    float peak_output_abs = 0.0f;
    uint64_t soft_clips_engaged = 0ull;
    uint64_t callback_invocations = 0ull;
};

class VjAxAuxReverbDsp {
public:
    explicit VjAxAuxReverbDsp(uint32_t sample_rate = kAxAuxDefaultSampleRate);

    void reset() noexcept;
    void set_sample_rate(uint32_t sample_rate);
    [[nodiscard]] uint32_t sample_rate() const noexcept { return sample_rate_; }

    void configure_bus(AxAuxBusId bus, const AxAuxReverbParams& params);
    [[nodiscard]] const AxAuxReverbParams& bus_params(AxAuxBusId bus) const noexcept;

    void register_aux_callback(AxAuxBusId bus, AxAuxBusCallback cb);
    void clear_aux_callback(AxAuxBusId bus);

    // Processes in-place stereo float buffers for the selected Aux bus.
    void process_bus(AxAuxBusId bus, std::span<float> left, std::span<float> right);

    [[nodiscard]] static float soft_clip(float x) noexcept;
    [[nodiscard]] AxAuxBusStats bus_stats(AxAuxBusId bus) const noexcept;

private:
    struct BusChannelState {
        AxAuxReverbParams params{};
        AxAuxBusCallback callback{};
        std::vector<float> delay_l;
        std::vector<float> delay_r;
        size_t write_idx_l = 0u;
        size_t write_idx_r = 0u;
        float lp_state_l = 0.0f;
        float lp_state_r = 0.0f;
        float lfo_phase = 0.0f;
        AxAuxBusStats stats{};
    };

    void resize_bus_lines(BusChannelState& st);
    [[nodiscard]] static float read_fractional_delay(
        const std::vector<float>& buf,
        size_t write_idx,
        float delay_samples
    ) noexcept;

    uint32_t sample_rate_ = kAxAuxDefaultSampleRate;
    BusChannelState buses_[2]{};
};

} // namespace vj::runtime
