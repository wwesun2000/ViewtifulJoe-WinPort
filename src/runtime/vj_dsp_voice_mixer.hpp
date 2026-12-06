#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr size_t   kMaxDspVoices        = 64u;
inline constexpr uint32_t kDspNativeSampleRate = 32000u;
inline constexpr size_t   kMaxItdDelaySamples  = 32u;

enum class VfxTimeScaleMode : uint8_t {
    Normal    = 0u, // 1.00x pitch
    Slow      = 1u, // 0.50x pitch drop (VFX Slow)
    MachSpeed = 2u  // 1.25x pitch up   (VFX Mach Speed)
};

enum class AdsrPhase : uint8_t {
    Idle    = 0u,
    Attack  = 1u,
    Decay   = 2u,
    Sustain = 3u,
    Release = 4u
};

struct AdsrEnvelopeParams {
    float attack_ms     = 5.0f;
    float decay_ms      = 40.0f;
    float sustain_level = 0.75f; // [0.0, 1.0]
    float release_ms    = 80.0f;
};

struct PitchLfoParams {
    float rate_hz         = 0.0f;
    float depth_semitones = 0.0f;
};

struct DspVoiceDesc {
    std::vector<float> pcm_mono{};           // Normalized mono sample buffer [-1, 1]
    uint32_t           sample_rate_hz     = kDspNativeSampleRate;
    uint8_t            priority           = 16u; // Higher number = higher priority (0..31)
    float              gain               = 1.0f;
    float              base_pitch_ratio   = 1.0f;
    float              pan                = 0.0f; // -1.0 (left) .. 0.0 (center) .. +1.0 (right)
    bool               looped             = false;
    uint32_t           loop_start         = 0u;
    uint32_t           loop_end           = 0u;
    bool               exempt_from_vfx    = false;
    AdsrEnvelopeParams adsr{};
    PitchLfoParams     lfo{};
};

struct DspMixerFrame {
    float left  = 0.0f;
    float right = 0.0f;
};

struct DspVoiceSnapshot {
    uint64_t  handle            = 0u;
    bool      active            = false;
    uint8_t   priority          = 0u;
    AdsrPhase phase             = AdsrPhase::Idle;
    float     envelope_level    = 0.0f;
    float     effective_pitch   = 1.0f;
    double    sample_cursor     = 0.0;
};

struct DspMixerStats {
    size_t   active_voices       = 0u;
    uint64_t total_allocated     = 0u;
    uint64_t stolen_voices       = 0u;
    uint64_t rejected_voices     = 0u;
    uint64_t frames_mixed        = 0u;
    float    vfx_pitch_scale     = 1.0f;
};

class VjDspVoiceMixer {
public:
    explicit VjDspVoiceMixer(uint32_t output_sample_rate_hz = kDspNativeSampleRate) noexcept;

    void reset() noexcept;
    void set_vfx_time_scale(VfxTimeScaleMode mode) noexcept;
    [[nodiscard]] VfxTimeScaleMode vfx_time_scale() const noexcept { return vfx_mode_; }
    [[nodiscard]] static float pitch_scale_for_vfx(VfxTimeScaleMode mode) noexcept;

    // Allocates one of the 64 __AXVPB voice slots (stealing lowest-priority voice if full).
    // Returns non-zero voice handle on success, or 0 if all 64 voices have strictly higher priority.
    uint64_t trigger_voice(const DspVoiceDesc& desc);
    bool release_voice(uint64_t handle) noexcept;
    bool stop_voice_immediate(uint64_t handle) noexcept;

    // Mixes num_frames stereo samples at output_sample_rate_hz_.
    void mix_frames(std::span<DspMixerFrame> out_frames) noexcept;

    [[nodiscard]] DspVoiceSnapshot voice_snapshot(uint64_t handle) const noexcept;
    [[nodiscard]] DspMixerStats stats() const noexcept;

private:
    struct VoiceSlot {
        uint64_t                              handle           = 0u;
        uint64_t                              age_seq          = 0u;
        bool                                  active           = false;
        DspVoiceDesc                          desc{};
        AdsrPhase                             phase            = AdsrPhase::Idle;
        float                                 env              = 0.0f;
        float                                 attack_step      = 1.0f;
        float                                 decay_step       = 0.0f;
        float                                 release_step     = 1.0f;
        double                                cursor           = 0.0;
        double                                lfo_phase        = 0.0;
        float                                 last_eff_pitch   = 1.0f;
        std::array<float, kMaxItdDelaySamples> itd_ring{};
        size_t                                itd_write_idx    = 0u;
    };

    int find_slot_for_allocation(uint8_t new_priority, bool& out_was_stolen) const noexcept;
    float step_envelope(VoiceSlot& v) noexcept;
    float sample_pcm_linear(const VoiceSlot& v) const noexcept;

    uint32_t                           output_rate_hz_  = kDspNativeSampleRate;
    VfxTimeScaleMode                   vfx_mode_        = VfxTimeScaleMode::Normal;
    std::array<VoiceSlot, kMaxDspVoices> voices_{};
    uint64_t                           next_handle_     = 1u;
    uint64_t                           age_counter_     = 1u;
    uint64_t                           total_allocated_ = 0u;
    uint64_t                           stolen_voices_   = 0u;
    uint64_t                           rejected_voices_ = 0u;
    uint64_t                           frames_mixed_    = 0u;
};

} // namespace vj::runtime
