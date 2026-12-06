#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room Dolphin AXVPB Voice ADSR Envelope,
// Slow-Motion 1-Pole IIR Low-Pass Filter, Pitch Resampler & Voice Stealer
// Standalone C++20; uses distinct AxEnv* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr size_t kAxEnvDefaultMaxVoices = 64u;
inline constexpr uint32_t kAxEnvDefaultSampleRate = 32000u;

enum class AxEnvStage : uint8_t {
    Idle = 0u,
    Attack,
    Decay,
    Sustain,
    Release
};

struct AxEnvAdsrParams {
    float attack_ms = 5.0f;
    float decay_ms = 20.0f;
    float sustain_level = 0.8f; // [0.0, 1.0]
    float release_ms = 30.0f;
};

struct AxEnvVoiceConfig {
    uint8_t priority = 16u;       // higher value = higher priority
    float pitch_ratio = 1.0f;     // e.g. 0.5 for Slow VFX, 2.0 for Mach Speed
    float lpf_cutoff_hz = 16000.0f;
    bool lpf_enabled = false;
    bool loop = false;
    AxEnvAdsrParams adsr{};
};

struct AxEnvVoiceSlot {
    bool active = false;
    uint64_t voice_handle = 0ull;
    uint64_t birth_seq = 0ull;
    AxEnvVoiceConfig cfg{};
    AxEnvStage stage = AxEnvStage::Idle;
    float env_level = 0.0f;
    float lpf_z1 = 0.0f;
    double read_pos = 0.0;
    std::vector<float> pcm;
};

struct AxEnvStealStats {
    uint64_t voices_acquired = 0ull;
    uint64_t voices_stolen = 0ull;
    uint64_t acquire_rejected = 0ull;
    size_t active_voices = 0u;
    size_t capacity = 0u;
};

class VjAxVoiceEnvelopeLpf {
public:
    explicit VjAxVoiceEnvelopeLpf(
        size_t max_voices = kAxEnvDefaultMaxVoices,
        uint32_t sample_rate = kAxEnvDefaultSampleRate
    );

    void reset() noexcept;
    [[nodiscard]] uint32_t sample_rate() const noexcept { return sample_rate_; }

    // Acquires a voice slot; steals lowest-priority voice if full and requester outranks victim.
    // Returns 0 if rejected.
    [[nodiscard]] uint64_t acquire_voice(
        const AxEnvVoiceConfig& cfg,
        std::span<const float> pcm_samples,
        bool* out_stole_voice = nullptr
    );

    bool trigger_release(uint64_t voice_handle) noexcept;
    bool set_voice_lpf(uint64_t voice_handle, bool enabled, float cutoff_hz) noexcept;
    bool set_voice_pitch(uint64_t voice_handle, float pitch_ratio) noexcept;
    bool stop_voice(uint64_t voice_handle) noexcept;

    [[nodiscard]] const AxEnvVoiceSlot* find_voice(uint64_t voice_handle) const noexcept;

    // Renders mono mix of all active voices into out_mono (overwrites buffer).
    void render_mix(std::span<float> out_mono) noexcept;

    [[nodiscard]] static float compute_lpf_alpha(float cutoff_hz, uint32_t sample_rate) noexcept;
    [[nodiscard]] AxEnvStealStats stats() const noexcept;

private:
    float step_envelope(AxEnvVoiceSlot& v) noexcept;
    float sample_pcm_linear(const AxEnvVoiceSlot& v) const noexcept;

    uint32_t sample_rate_ = kAxEnvDefaultSampleRate;
    std::vector<AxEnvVoiceSlot> slots_;
    uint64_t next_handle_ = 1ull;
    uint64_t birth_counter_ = 1ull;
    uint64_t voices_acquired_ = 0ull;
    uint64_t voices_stolen_ = 0ull;
    uint64_t acquire_rejected_ = 0ull;
};

} // namespace vj::runtime
