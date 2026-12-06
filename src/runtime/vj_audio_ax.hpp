#pragma once

#include "vj_ppc_runtime.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <span>
#include <optional>
#include <functional>
#include <chrono>
#include <vector>

namespace vj::runtime {

constexpr uint32_t kAxMaxVoices             = 64u;
constexpr uint32_t kAxSubframeSamples       = 160u; // 5 ms @ 32 kHz
constexpr uint32_t kAxSampleRateHz          = 32000u;
constexpr uint32_t kAxOutputSampleRate48kHz = 48000u;
constexpr uint32_t kAxSubframeSamples48k    = 240u; // 5 ms @ 48 kHz (exact 3:2 ratio)

// Observed GVFJ08 hardware log: "AUX A -> DELAY : 49920(0x0000C300H)"
// 49,920 bytes = 12,480 stereo int16 frames = 78 subframes (390 ms @ 32 kHz).
constexpr uint32_t kAxAuxADelayBufferBytes  = 49920u;
constexpr uint32_t kAxAuxADelayStereoFrames = kAxAuxADelayBufferBytes / 4u; // 12480 frames

enum class AxVoiceFormat : uint16_t {
    Adpcm = 0x0000u,
    Pcm16 = 0x000Au,
    Pcm8  = 0x0019u
};

struct AxAuxDelayConfig {
    bool     enabled        = false; // Safe bypass by default
    uint32_t delay_ms_left  = 180u;  // Clamped to [1, 390] ms within 49920B stereo ring
    uint32_t delay_ms_right = 210u;  // Clamped to [1, 390] ms within 49920B stereo ring
    float    feedback_left  = 0.35f; // Clamped to [0.0, 0.90] (guaranteed stable)
    float    feedback_right = 0.35f; // Clamped to [0.0, 0.90] (guaranteed stable)
    float    wet_mix        = 0.25f; // Clamped to [0.0, 1.0]
    float    send_gain      = 0.50f; // Clamped to [0.0, 1.0]
    float    damping        = 0.20f; // Clamped to [0.0, 0.95] one-pole LP damping
};

struct AxVoiceState {
    bool          allocated               = false;
    bool          running                 = false;
    bool          loop_flag               = false;
    uint32_t      vpb_vaddr               = 0u;
    uint32_t      priority                = 16u;
    AxVoiceFormat format                  = AxVoiceFormat::Adpcm;
    uint32_t      aram_start_addr         = 0u; // in sample/nibble units matching AXPBADDR
    uint32_t      aram_loop_addr          = 0u;
    uint32_t      aram_end_addr           = 0u;
    uint32_t      cursor_units            = 0u;
    uint32_t      frac_pos                = 0u; // 16.16 fixed-point phase
    uint32_t      src_ratio               = 0x00010000u; // 1.0 in 16.16
    float         gain_left               = 0.75f;
    float         gain_right              = 0.75f;
    float         aux_a_send              = 1.0f;
    int16_t       adpcm_coef[16]{};
    int16_t       adpcm_yn1               = 0;
    int16_t       adpcm_yn2               = 0;
    uint16_t      adpcm_pred_scale        = 0;
    int16_t       loop_yn1                = 0;
    int16_t       loop_yn2                = 0;
    uint16_t      loop_pred_scale         = 0;
    bool          adpcm_loop_configured   = false;
    bool          adpcm_loop_just_wrapped = false;
    int16_t       resample_cur            = 0;
    int16_t       resample_next           = 0;
    bool          resample_primed         = false;
};

struct AudioDiagStats {
    bool     ax_initialized        = false;
    bool     ai_dma_started        = false;
    bool     ar_initialized        = false;
    bool     headless_mode         = true;
    uint32_t active_voices         = 0u;
    uint32_t allocated_voices      = 0u;
    uint32_t ai_dma_addr           = 0u;
    uint32_t ai_dma_len            = 0u;
    uint64_t dma_writes = 0, dma_latches = 0, dma_stereo_frames = 0;
    uint64_t subframes_mixed       = 0ull;
    uint64_t nonzero_samples       = 0ull;
    uint64_t aram_dma_bytes        = 0ull;
    uint64_t clipped_samples       = 0ull;
    uint64_t soft_limited_samples  = 0ull;
    uint64_t non_finite_samples    = 0ull;
    float    peak_abs              = 0.0f;
    bool     soft_limiter_active   = false;
    // Extended diagnostics (default-initialized for backwards compatibility)
    uint32_t output_sample_rate_hz  = kAxSampleRateHz;
    uint32_t ring_queued_buffers    = 0u;
    uint32_t output_starts = 0;
    uint64_t host_frames_submitted  = 0;
    uint64_t ring_full_drops        = 0;
    uint64_t ring_underrun_count    = 0ull;
    uint32_t ring_low_watermark     = 0u;
    uint32_t ring_high_watermark    = 0u;
    uint64_t adpcm_loop_wraps       = 0ull;
    bool     aux_a_delay_enabled    = false;
    uint32_t aux_a_buffer_bytes     = kAxAuxADelayBufferBytes;
    uint64_t aux_a_processed_frames = 0ull;
};

class VjAudioAx {
public:
    VjAudioAx() = default;
    ~VjAudioAx();

    VjAudioAx(const VjAudioAx&) = delete;
    VjAudioAx& operator=(const VjAudioAx&) = delete;

    void set_headless(bool headless) noexcept { headless_ = headless; }
    bool is_headless() const noexcept { return headless_; }
    void set_volume(float vol) noexcept;
    void set_soft_limiter_enabled(bool enabled) noexcept;
    void set_muted(bool muted) noexcept { muted_ = muted; }
    void set_output_sample_rate(uint32_t sample_rate_hz) noexcept;
    uint32_t output_sample_rate() const noexcept { return output_sample_rate_hz_; }

    // AUX A 49920-byte stereo delay line (cinema reverb / Slow / Zoom FX)
    void configure_aux_a_delay(const AxAuxDelayConfig& cfg) noexcept;
    void set_aux_a_bypass(bool bypass) noexcept;
    void clear_aux_a_delay() noexcept;
    AxAuxDelayConfig aux_a_delay_config() const;

    void reset();
    void shutdown_output();

    // Dolphin AI / AR / AX HLE entry points
    void on_ax_init();
    void set_movie_dma_rate(uint32_t rate);
    void on_ai_init();
    void on_ai_init_dma(uint32_t mem1_addr, uint32_t len_bytes);
    void on_ai_start_dma();
    void on_ai_stop_dma();
    void discard_dma_buffers();
    uint32_t ai_dma_bytes_left() const;
    using DmaCompletion = std::function<void()>;
    void on_ar_init();
    void on_aram_transfer(Memory& mem, uint32_t type, uint32_t main_addr, uint32_t aram_addr, uint32_t length);

    uint32_t acquire_voice(uint32_t priority, uint32_t vpb_vaddr);
    void free_voice(uint32_t vpb_vaddr);
    void set_voice_state(uint32_t vpb_vaddr, uint16_t state);
    void set_voice_addr(uint32_t vpb_vaddr, const Memory& mem, uint32_t addr_struct_vaddr);
    void set_voice_loop(uint32_t vpb_vaddr, uint16_t loop_flag);
    void set_voice_loop_addr(uint32_t vpb_vaddr, uint32_t loop_addr);
    void set_voice_end_addr(uint32_t vpb_vaddr, uint32_t end_addr);
    void set_voice_adpcm(uint32_t vpb_vaddr, const Memory& mem, uint32_t adpcm_vaddr);
    void set_voice_adpcm_loop(uint32_t vpb_vaddr, const Memory& mem, uint32_t loop_vaddr);
    void set_voice_src_ratio(uint32_t vpb_vaddr, float ratio);
    void set_voice_gain(uint32_t vpb_vaddr, float gain_left, float gain_right);
    void set_voice_aux_a_send(uint32_t vpb_vaddr, float send);
    void sync_voices_to_guest_ram(Memory& mem) const;

    // Mixes one 5ms (160 stereo samples @ 32kHz) DSP subframe with immediate >= end_addr loop wrap.
    void mix_subframe(const Memory& mem, std::array<int16_t, kAxSubframeSamples * 2u>& out_stereo, const DmaCompletion& complete = {});

    // Mixes one 5ms DSP subframe and phase-continuously resamples 32kHz -> 48kHz (240 stereo frames).
    void mix_subframe_48khz(const Memory& mem, std::array<int16_t, kAxSubframeSamples48k * 2u>& out_stereo_48k, const DmaCompletion& complete = {});

    // Updates WinMM ring buffer watermark diagnostics (used internally and testable in headless mode).
    std::optional<int> desktop_pacing_adjustment_us() const;
    void set_desktop_clock_sync(bool enabled) noexcept {
        std::lock_guard<std::mutex> lock(mtx_);
        desktop_clock_sync_ = enabled;
    }
    void record_ring_watermark(uint32_t queued_buffers) noexcept;

    AudioDiagStats stats() const;

private:
    struct Resampler32kTo48kState {
        float prev_l  = 0.0f;
        float prev_r  = 0.0f;
        bool  primed  = false;
    };

    AxVoiceState* find_voice_locked(uint32_t vpb_vaddr);
    int16_t decode_next_sample_locked(AxVoiceState& v, const Memory& mem) noexcept;
    void apply_aux_a_delay_locked(
        std::array<float, kAxSubframeSamples * 2u>& accum,
        const std::array<float, kAxSubframeSamples * 2u>& aux_send
    ) noexcept;
    void close_output_locked();
    void mix_voices_locked(const Memory& mem, std::array<float, kAxSubframeSamples * 2u>& accum);
    void render_subframe(const Memory& mem, std::span<int16_t> out, const DmaCompletion& complete);
    void resample_32k_to_48k_locked(
        const std::array<float, kAxSubframeSamples * 2u>& in_32k,
        std::array<float, kAxSubframeSamples48k * 2u>& out_48k) noexcept;
    void update_ring_watermark_locked(uint32_t queued_buffers) noexcept;
    void submit_to_host_output_locked(const int16_t* stereo_pcm, uint32_t frame_count);

    mutable std::mutex                     mtx_;
    std::array<AxVoiceState, kAxMaxVoices> voices_{};
    bool     headless_              = true;
    bool     muted_                 = false;
    float    volume_                = 1.0f;
    uint32_t output_sample_rate_hz_ = kAxSampleRateHz;
    bool     ax_initialized_        = false;
    bool     ai_dma_started_        = false;
    bool     ai_dma_armed_ = false;
    uint64_t dma_writes_ = 0, dma_latches_ = 0, dma_stereo_frames_ = 0;
    bool     ar_initialized_        = false;
    uint32_t ai_dma_addr_           = 0u;
    uint32_t ai_dma_len_            = 0u;
    uint32_t movie_dma_rate_ = 0, open_movie_rate_ = 0, dma_phase_ = 0;
    std::array<float, 4> dma_history_{};
    uint32_t active_dma_addr_ = 0u;
    uint32_t active_dma_len_ = 0u;
    uint32_t ai_dma_cursor_         = 0u;
    uint64_t subframes_mixed_       = 0ull;
    uint64_t nonzero_samples_       = 0ull;
    uint64_t clipped_samples_       = 0ull;
    uint64_t soft_limited_samples_  = 0ull;
    uint64_t non_finite_samples_    = 0ull;
    float peak_abs_                 = 0.0f;
    bool soft_limiter_enabled_      = false;
    uint64_t aram_dma_bytes_        = 0ull;
    uint64_t adpcm_loop_wraps_      = 0ull;
    uint32_t output_starts_ = 0;
    uint64_t host_frames_submitted_ = 0;
    bool desktop_clock_sync_ = false;
    uint64_t ring_full_drops_ = 0;
    std::chrono::steady_clock::time_point retry_output_at_{};
    uint32_t ring_queued_buffers_   = 0u;
    uint64_t ring_underrun_count_   = 0ull;
    uint32_t ring_low_watermark_    = 0u;
    uint32_t ring_high_watermark_   = 0u;
    bool     ring_watermark_seen_   = false;

    AxAuxDelayConfig     aux_a_cfg_{};
    std::vector<int16_t> aux_a_ring_;
    uint32_t             aux_a_write_pos_        = 0u;
    float                aux_a_lp_left_          = 0.0f;
    float                aux_a_lp_right_         = 0.0f;
    uint64_t             aux_a_processed_frames_ = 0ull;

    Resampler32kTo48kState resampler_48k_{};
    void*    wave_out_handle_       = nullptr;
    void*    wave_ring_ctx_         = nullptr;
};

} // namespace vj::runtime
