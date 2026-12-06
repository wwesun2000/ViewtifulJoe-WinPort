#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Production AX/ADPCM/Reverb + Slow/Mach VFX Dilated
// WASAPI Audio Bridge
// Standalone C++20, zero <windows.h> dependency, MSVC /W4 clean.
// ============================================================================

#include "runtime/vj_audio_latency_tuner.hpp"
#include "runtime/vj_audio_resampler.hpp"
#include "runtime/vj_wasapi_output.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

constexpr uint32_t kProdAudioMaxVoices         = 64u;
constexpr uint32_t kProdAudioDspRateHz         = 32000u;
constexpr uint32_t kProdAudioOutputRateHz      = 48000u;
constexpr uint32_t kProdAudioSubframe32k       = 160u; // 5 ms @ 32 kHz
constexpr uint32_t kProdAudioSubframe48k       = 240u; // 5 ms @ 48 kHz
constexpr uint32_t kProdAudioAuxDelayMaxFrames = 12480u; // 49,920 bytes stereo int16 @ 32 kHz (390 ms)

constexpr uint32_t kProdAudioVfxNone = 0u;
constexpr uint32_t kProdAudioVfxSlow = 1u << 0u;
constexpr uint32_t kProdAudioVfxMach = 1u << 1u;
constexpr uint32_t kProdAudioVfxZoom = 1u << 2u;

enum class ProdAudioMixMatrix : uint8_t {
    Mono            = 0u,
    Stereo          = 1u,
    DolbyProLogicII = 2u
};

enum class ProdAudioVoiceFormat : uint8_t {
    Pcm16      = 0u,
    GcDspAdpcm = 1u
};

struct ProdAudioAuxReverbConfig {
    bool     enabled        = true;
    uint32_t delay_ms_left  = 110u;
    uint32_t delay_ms_right = 145u;
    float    feedback_left  = 0.32f;
    float    feedback_right = 0.32f;
    float    wet_mix        = 0.22f;
    float    damping        = 0.25f;
};

struct ProdAudioBridgeConfig {
    AudioSinkMode            sink_mode           = AudioSinkMode::HeadlessNullSink;
    uint32_t                 dsp_rate_hz         = kProdAudioDspRateHz;
    uint32_t                 output_rate_hz      = kProdAudioOutputRateHz;
    uint32_t                 subframe_frames_32k = kProdAudioSubframe32k;
    uint32_t                 ring_capacity_frames = 4096u;
    uint32_t                 period_frames_48k   = kProdAudioSubframe48k;
    ProdAudioMixMatrix       mix_matrix          = ProdAudioMixMatrix::DolbyProLogicII;
    ProdAudioAuxReverbConfig aux_reverb{};
    AudLatConfig             latency_cfg{};
    float                    master_volume       = 1.0f;
    float                    slow_pitch_ratio    = 0.55f;
    float                    mach_pitch_ratio    = 1.45f;
    float                    zoom_pitch_ratio    = 0.88f;
    float                    pitch_ramp_alpha    = 0.25f;
    float                    slow_lpf_cutoff_hz  = 3200.0f;
    float                    limiter_threshold   = 0.85f;
    float                    limiter_ceiling     = 0.98f;
    bool                     muted               = false;
};

struct ProdAudioVoiceDesc {
    uint32_t                  priority              = 16u;
    ProdAudioVoiceFormat      format                = ProdAudioVoiceFormat::Pcm16;
    bool                      loop_enabled          = false;
    float                     gain_left             = 0.70f;
    float                     gain_right            = 0.70f;
    float                     center_send           = 0.0f;
    float                     surround_send         = 0.15f;
    float                     aux_reverb_send       = 0.35f;
    float                     base_pitch            = 1.0f;
    std::array<int16_t, 16>   adpcm_coefs{};
    uint16_t                  adpcm_init_pred_scale = 0u;
    int16_t                   adpcm_init_yn1        = 0;
    int16_t                   adpcm_init_yn2        = 0;
};

struct ProdAudioSubframeReport {
    uint64_t       subframe_index       = 0ull;
    uint32_t       vfx_bitmask          = kProdAudioVfxNone;
    uint32_t       active_voices        = 0u;
    float          target_pitch_ratio   = 1.0f;
    float          smoothed_pitch_ratio = 1.0f;
    size_t         frames_32k_mixed     = 0u;
    size_t         frames_48k_produced  = 0u;
    size_t         frames_pushed        = 0u;
    size_t         ring_buffered_frames = 0u;
    float          ring_buffered_ms     = 0.0f;
    float          peak_abs_sample      = 0.0f;
    float          max_step_delta       = 0.0f;
    uint32_t       sanitized_non_finite = 0u;
    uint32_t       clipped_samples      = 0u;
    bool           underrun_occurred    = false;
    bool           overrun_occurred     = false;
    AudLatDecision latency_decision{};
};

struct ProdAudioBridgeStats {
    bool               running                    = false;
    AudioSinkMode      sink_mode                  = AudioSinkMode::HeadlessNullSink;
    ProdAudioMixMatrix mix_matrix                 = ProdAudioMixMatrix::DolbyProLogicII;
    uint64_t           total_subframes            = 0ull;
    uint64_t           total_frames_32k           = 0ull;
    uint64_t           total_frames_48k           = 0ull;
    uint64_t           total_ring_pushed          = 0ull;
    uint64_t           total_ring_popped          = 0ull;
    uint64_t           total_underrun_events      = 0ull;
    uint64_t           total_underrun_frames      = 0ull;
    uint64_t           total_overrun_frames       = 0ull;
    uint64_t           total_voice_steals         = 0ull;
    uint64_t           total_adpcm_frames_decoded = 0ull;
    uint64_t           total_non_finite_sanitized = 0ull;
    uint64_t           total_clipped_samples      = 0ull;
    float              max_peak_observed          = 0.0f;
    size_t             current_buffered_frames    = 0u;
    uint32_t           active_voices              = 0u;
    AudLatStats        latency_stats{};
};

class VjProdAudioVfxWasapiBridge {
public:
    explicit VjProdAudioVfxWasapiBridge(const ProdAudioBridgeConfig& cfg = ProdAudioBridgeConfig{});
    ~VjProdAudioVfxWasapiBridge() = default;

    VjProdAudioVfxWasapiBridge(const VjProdAudioVfxWasapiBridge&)            = delete;
    VjProdAudioVfxWasapiBridge& operator=(const VjProdAudioVfxWasapiBridge&) = delete;

    bool start(std::string& err_msg);
    void stop() noexcept;
    void reset();

    [[nodiscard]] bool is_running() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] const ProdAudioBridgeConfig& config() const noexcept { return cfg_; }

    void set_mix_matrix(ProdAudioMixMatrix mode) noexcept { mix_matrix_ = mode; }
    [[nodiscard]] ProdAudioMixMatrix mix_matrix() const noexcept { return mix_matrix_; }

    void set_master_volume(float volume) noexcept;
    [[nodiscard]] float master_volume() const noexcept { return master_volume_; }

    void set_muted(bool muted) noexcept { muted_ = muted; }
    [[nodiscard]] bool is_muted() const noexcept { return muted_; }

    void configure_aux_reverb(const ProdAudioAuxReverbConfig& cfg) noexcept;

    [[nodiscard]] uint64_t trigger_pcm16_voice(
        const ProdAudioVoiceDesc& desc,
        std::span<const int16_t> pcm_samples,
        bool* out_stole = nullptr
    );

    [[nodiscard]] uint64_t trigger_adpcm_voice(
        const ProdAudioVoiceDesc& desc,
        std::span<const uint8_t> adpcm_bytes,
        bool* out_stole = nullptr
    );

    bool release_voice(uint64_t handle) noexcept;
    bool stop_voice(uint64_t handle) noexcept;
    [[nodiscard]] uint32_t active_voice_count() const noexcept;

    // Pumps one 32 kHz AX subframe through VFX time dilation, DPLII matrix,
    // continuous-phase 32 kHz -> 48 kHz Catmull-Rom resampling, soft limiting,
    // and into the internal lock-free WASAPI jitter ring buffer.
    ProdAudioSubframeReport pump_subframe(
        uint32_t vfx_bitmask,
        float host_frame_ms = 16.667f
    );

    // Drains interleaved stereo float frames from the WASAPI jitter ring.
    // Underrun tail frames are strictly zero-filled.
    size_t consume_wasapi_block(std::span<float> dst_interleaved_lr) noexcept;

    // Drains interleaved stereo frames and quantizes to finite PCM16.
    size_t consume_wasapi_pcm16(
        std::span<int16_t> dst_interleaved_lr,
        uint32_t* out_sanitized = nullptr,
        uint32_t* out_clipped   = nullptr
    ) noexcept;

    static void float_to_pcm16(
        std::span<const float> src_lr,
        std::span<int16_t> dst_i16,
        uint32_t* out_sanitized = nullptr,
        uint32_t* out_clipped   = nullptr
    ) noexcept;

    static size_t decode_gc_dsp_adpcm(
        std::span<const uint8_t> adpcm_bytes,
        const std::array<int16_t, 16>& coefs,
        int16_t init_yn1,
        int16_t init_yn2,
        std::vector<float>& out_pcm
    );

    [[nodiscard]] size_t ring_buffered_frames() const noexcept;
    [[nodiscard]] size_t ring_capacity_frames() const noexcept { return ring_capacity_; }
    [[nodiscard]] ProdAudioBridgeStats stats() const noexcept;

private:
    struct VoiceSlot {
        bool               active          = false;
        bool               releasing       = false;
        bool               loop_enabled    = false;
        uint64_t           handle          = 0ull;
        uint32_t           priority        = 16u;
        uint64_t           age_order       = 0ull;
        float              gain_left       = 0.70f;
        float              gain_right      = 0.70f;
        float              center_send     = 0.0f;
        float              surround_send   = 0.15f;
        float              aux_reverb_send = 0.35f;
        float              base_pitch      = 1.0f;
        float              env_gain        = 0.0f;
        double             cursor          = 0.0;
        std::vector<float> pcm{};
    };

    struct PhaseResamplerState {
        double                     phase   = 0.0;
        bool                       primed  = false;
        std::array<StereoFrame, 4> history{};
    };

    struct LatencyControllerState {
        float    target_ms           = 12.0f;
        float    jitter_ema_ms       = 0.0f;
        float    prev_frame_ms       = 16.667f;
        bool     has_prev_frame      = false;
        uint32_t vfx_guard_remaining = 0u;
        uint64_t total_updates       = 0ull;
        uint64_t total_underruns     = 0ull;
        uint64_t total_overruns      = 0ull;
        uint32_t stable_streak       = 0u;
    };

    static size_t next_power_of_two(size_t n) noexcept;
    static float catmull_rom_4tap(float y0, float y1, float y2, float y3, float t) noexcept;
    static float sanitize_finite(float x, uint32_t& sanitized_counter) noexcept;

    uint64_t allocate_voice_slot(
        const ProdAudioVoiceDesc& desc,
        std::vector<float>&& decoded_pcm,
        bool* out_stole
    );

    float target_pitch_for_vfx(uint32_t vfx_bitmask) const noexcept;
    void apply_aux_reverb_in_place(
        std::span<StereoFrame> dry_frames,
        std::span<const StereoFrame> send_frames
    ) noexcept;
    void resample_continuous(
        std::span<const StereoFrame> in_32k,
        double step_ratio,
        std::vector<StereoFrame>& out_48k
    );
    void apply_soft_limiter_in_place(
        std::span<StereoFrame> frames,
        uint32_t& sanitized_counter,
        uint32_t& clipped_counter,
        float& peak_abs
    ) noexcept;
    AudLatDecision update_latency_controller(
        float buffered_ms,
        float host_frame_ms,
        bool had_underrun,
        bool had_overrun
    ) noexcept;
    size_t ring_push_frames(std::span<const StereoFrame> frames) noexcept;
    size_t ring_pop_frames(std::span<float> dst_interleaved_lr) noexcept;

    ProdAudioBridgeConfig                      cfg_{};
    ProdAudioMixMatrix                         mix_matrix_     = ProdAudioMixMatrix::DolbyProLogicII;
    float                                      master_volume_  = 1.0f;
    bool                                       muted_          = false;
    std::atomic<bool>                          running_{ false };

    std::array<VoiceSlot, kProdAudioMaxVoices> voices_{};
    uint64_t                                   next_handle_    = 1ull;
    uint64_t                                   next_age_order_ = 1ull;

    uint32_t                                   last_vfx_mask_         = kProdAudioVfxNone;
    float                                      smoothed_pitch_ratio_  = 1.0f;
    float                                      slow_lpf_l_            = 0.0f;
    float                                      slow_lpf_r_            = 0.0f;
    float                                      dplii_ap_state_        = 0.0f;
    float                                      prev_out_l_            = 0.0f;
    float                                      prev_out_r_            = 0.0f;
    bool                                       has_prev_out_          = false;

    std::vector<StereoFrame>                   aux_delay_ring_{};
    uint32_t                                   aux_write_pos_ = 0u;
    float                                      aux_lp_l_      = 0.0f;
    float                                      aux_lp_r_      = 0.0f;

    PhaseResamplerState                        resampler_{};
    LatencyControllerState                     latency_{};
    float                                      limiter_env_   = 0.0f;

    std::vector<StereoFrame>                   mix_32k_scratch_{};
    std::vector<StereoFrame>                   aux_send_scratch_{};
    std::vector<StereoFrame>                   resampled_48k_scratch_{};
    std::vector<float>                         pcm16_float_scratch_{};

    size_t                                     ring_capacity_ = 4096u;
    size_t                                     ring_mask_     = 4095u;
    std::vector<float>                         ring_storage_{};

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
    alignas(64) std::atomic<uint64_t>          ring_write_pos_{ 0ull };
    alignas(64) std::atomic<uint64_t>          ring_read_pos_{ 0ull };
#ifdef _MSC_VER
#pragma warning(pop)
#endif

    uint64_t total_subframes_            = 0ull;
    uint64_t total_frames_32k_           = 0ull;
    uint64_t total_frames_48k_           = 0ull;
    uint64_t total_ring_pushed_          = 0ull;
    uint64_t total_ring_popped_          = 0ull;
    uint64_t total_underrun_events_      = 0ull;
    uint64_t total_underrun_frames_      = 0ull;
    uint64_t total_overrun_frames_       = 0ull;
    uint64_t total_voice_steals_         = 0ull;
    uint64_t total_adpcm_frames_decoded_ = 0ull;
    uint64_t total_non_finite_sanitized_ = 0ull;
    uint64_t total_clipped_samples_      = 0ull;
    float    max_peak_observed_          = 0.0f;
    bool     underrun_since_last_pump_   = false;
};

} // namespace vj::runtime
