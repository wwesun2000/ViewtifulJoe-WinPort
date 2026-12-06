#include "vj_audio_ax.hpp"
#include <filesystem>
#include <fstream>
#include "vj_v3_playability_input_audio_guard.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace vj::runtime {

namespace {

#ifdef _WIN32
struct WaveOutRing {
    std::ofstream submitted_pcm;
    WaveOutRing() {
        wchar_t path[32768]{};
        const auto length = GetEnvironmentVariableW(L"VJ_WINMM_PCM", path, 32768);
        if (length && length < 32768) submitted_pcm.open(std::filesystem::path(path), std::ios::binary);
    }
    static constexpr size_t kNumBufs = 16u;
    static constexpr uint32_t max_output_frames = kAxSubframeSamples48k + 5u;
    static constexpr uint32_t blocks_per_packet = 4u;
    uint32_t pending_blocks = 0, pending_frames = 0;
    WAVEHDR headers[kNumBufs]{};
    std::array<int16_t, max_output_frames * blocks_per_packet * 2u> pcms[kNumBufs]{};
    bool prepared[kNumBufs]{};
    size_t next_slot = 0u;
    bool priming = false;
    static constexpr uint32_t target_depth = 40u; // 5 ms blocks. Includes scene transitions and desktop scanout jitter.
    static constexpr uint32_t movie_target_depth = 48u; // 240 ms during long H4M picture decodes.
    double smoothed_depth = target_depth;
    double fractional_frame = 0.0;
    std::array<int16_t, 2> previous{};

    // FIFO scanout can limit guest throughput for seconds after a missed vblank.
    // Match only the physical output clock when its reserve is running low.
    // The guest mixer, DMA completion times and diagnostic PCM stay at 48 kHz.
    uint32_t write_pcm(size_t slot, const int16_t* input, uint32_t frames, uint32_t depth, bool correct_clock, bool movie) {
        smoothed_depth += (depth - smoothed_depth) * 0.025;
        const double extra = correct_clock && !priming
            ? std::clamp(((movie ? 36.0 : 28.0) - smoothed_depth) * 0.0015, 0.0, 0.02) : 0.0;
        auto* output = pcms[slot].data() + pending_frames * 2u;
        const double scale = 1.0 + extra;
        const double exact_frames = frames * scale + fractional_frame;
        const auto count = static_cast<uint32_t>(exact_frames);
        if (extra == 0.0 && fractional_frame == 0.0) {
            std::memcpy(output, input, frames * 2u * sizeof(int16_t));
        } else {
            for (uint32_t i = 0; i < count; ++i) {
                const double end = std::clamp((i + 1.0 - fractional_frame) / scale, 0.0, double(frames));
                const uint32_t right = static_cast<uint32_t>(end);
                const auto* left = right ? input + (right - 1u) * 2u : previous.data();
                const double weight = end - right;
                for (unsigned ch = 0; ch < 2; ++ch)
                    output[2u * i + ch] = static_cast<int16_t>(std::lround(std::lerp(double(left[ch]), double(input[2u * (std::min)(right, frames - 1u) + ch]), weight)));
            }
        }
        fractional_frame = exact_frames - count;
        previous = {input[2u * frames - 2u], input[2u * frames - 1u]};
        return count;
    }

    uint32_t queued() const noexcept {
        uint32_t count = 0;
        for (size_t i = 0; i < kNumBufs; ++i) {
            if (prepared[i] && (headers[i].dwFlags & WHDR_INQUEUE)) ++count;
        }
        return count;
    }
};
#endif

inline int16_t clamp_s16(int64_t v) noexcept {
    if (v < -32768) return -32768;
    if (v > 32767)  return 32767;
    return static_cast<int16_t>(v);
}

inline int16_t clamp_float_to_s16(float v) noexcept {
    if (v <= -32768.0f) return -32768;
    if (v >= 32767.0f)  return 32767;
    return static_cast<int16_t>(std::lround(v));
}

inline uint8_t read_aram_u8(const Memory& mem, uint32_t byte_off) noexcept {
    if (byte_off >= mem.aram_size()) return 0u;
    return mem.raw_aram()[byte_off];
}

inline int16_t read_aram_be_s16(const Memory& mem, uint32_t byte_off) noexcept {
    if (byte_off + 1u >= mem.aram_size()) return 0;
    const uint8_t* p = mem.raw_aram() + byte_off;
    return static_cast<int16_t>((static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]));
}

inline AxAuxDelayConfig sanitize_aux_a_config(const AxAuxDelayConfig& in) noexcept {
    AxAuxDelayConfig out = in;
    out.delay_ms_left  = std::clamp(in.delay_ms_left, 1u, 390u);
    out.delay_ms_right = std::clamp(in.delay_ms_right, 1u, 390u);
    out.feedback_left  = std::clamp(in.feedback_left, 0.0f, 0.90f);
    out.feedback_right = std::clamp(in.feedback_right, 0.0f, 0.90f);
    out.wet_mix        = std::clamp(in.wet_mix, 0.0f, 1.0f);
    out.send_gain      = std::clamp(in.send_gain, 0.0f, 1.0f);
    out.damping        = std::clamp(in.damping, 0.0f, 0.95f);
    return out;
}

} // namespace

VjAudioAx::~VjAudioAx() {
    shutdown_output();
}

void VjAudioAx::set_volume(float vol) noexcept {
    volume_ = std::clamp(vol, 0.0f, 2.0f);
}

void VjAudioAx::set_output_sample_rate(uint32_t sample_rate_hz) noexcept {
    std::lock_guard<std::mutex> lk(mtx_);
    const uint32_t rate = (sample_rate_hz == kAxOutputSampleRate48kHz)
        ? kAxOutputSampleRate48kHz
        : kAxSampleRateHz;
    if (rate == output_sample_rate_hz_) return;
    output_sample_rate_hz_ = rate;
    resampler_48k_ = Resampler32kTo48kState{};
}

void VjAudioAx::configure_aux_a_delay(const AxAuxDelayConfig& cfg) noexcept {
    std::lock_guard<std::mutex> lk(mtx_);
    aux_a_cfg_ = sanitize_aux_a_config(cfg);
    if (aux_a_cfg_.enabled && aux_a_ring_.size() != static_cast<size_t>(kAxAuxADelayStereoFrames) * 2u) {
        aux_a_ring_.assign(static_cast<size_t>(kAxAuxADelayStereoFrames) * 2u, 0);
        aux_a_write_pos_ = 0u;
        aux_a_lp_left_   = 0.0f;
        aux_a_lp_right_  = 0.0f;
    }
}

void VjAudioAx::set_aux_a_bypass(bool bypass) noexcept {
    std::lock_guard<std::mutex> lk(mtx_);
    aux_a_cfg_.enabled = !bypass;
}

void VjAudioAx::clear_aux_a_delay() noexcept {
    std::lock_guard<std::mutex> lk(mtx_);
    std::fill(aux_a_ring_.begin(), aux_a_ring_.end(), static_cast<int16_t>(0));
    aux_a_write_pos_ = 0u;
    aux_a_lp_left_   = 0.0f;
    aux_a_lp_right_  = 0.0f;
}

AxAuxDelayConfig VjAudioAx::aux_a_delay_config() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return aux_a_cfg_;
}

void VjAudioAx::set_soft_limiter_enabled(bool enabled) noexcept {
    std::lock_guard<std::mutex> lk(mtx_);
    soft_limiter_enabled_ = enabled;
}

void VjAudioAx::reset() {
    std::lock_guard<std::mutex> lk(mtx_);
    close_output_locked();
    open_movie_rate_ = movie_dma_rate_ = dma_phase_ = 0;
    dma_history_ = {};
    output_sample_rate_hz_ = kAxSampleRateHz;
    active_dma_len_ = 0u;
    ai_dma_armed_ = false;
    dma_writes_ = dma_latches_ = dma_stereo_frames_ = 0;
    for (auto& v : voices_) {
        v = AxVoiceState{};
    }
    ax_initialized_         = false;
    ai_dma_started_         = false;
    ar_initialized_         = false;
    ai_dma_addr_            = 0u;
    ai_dma_len_             = 0u;
    ai_dma_cursor_          = 0u;
    subframes_mixed_        = 0ull;
    nonzero_samples_        = 0ull;
    clipped_samples_        = 0ull;
    soft_limited_samples_   = 0ull;
    non_finite_samples_     = 0ull;
    peak_abs_               = 0.0f;
    aram_dma_bytes_         = 0ull;
    adpcm_loop_wraps_       = 0ull;
    output_starts_ = 0;
    host_frames_submitted_ = ring_full_drops_ = 0u;
    retry_output_at_ = {};
    ring_queued_buffers_    = 0u;
    ring_underrun_count_    = 0ull;
    ring_low_watermark_     = 0u;
    ring_high_watermark_    = 0u;
    ring_watermark_seen_    = false;
    aux_a_cfg_              = AxAuxDelayConfig{};
    aux_a_ring_.clear();
    aux_a_write_pos_        = 0u;
    aux_a_lp_left_          = 0.0f;
    aux_a_lp_right_         = 0.0f;
    aux_a_processed_frames_ = 0ull;
    resampler_48k_          = Resampler32kTo48kState{};
}

void VjAudioAx::shutdown_output() {
    std::lock_guard<std::mutex> lk(mtx_);
    close_output_locked();
}

void VjAudioAx::close_output_locked() {
#ifdef _WIN32
    if (wave_out_handle_) {
        HWAVEOUT hwo = reinterpret_cast<HWAVEOUT>(wave_out_handle_);
        waveOutReset(hwo);
        if (wave_ring_ctx_) {
            auto* ring = reinterpret_cast<WaveOutRing*>(wave_ring_ctx_);
            for (size_t i = 0u; i < WaveOutRing::kNumBufs; ++i) {
                if (ring->prepared[i]) {
                    waveOutUnprepareHeader(hwo, &ring->headers[i], sizeof(WAVEHDR));
                    ring->prepared[i] = false;
                }
            }
            delete ring;
            wave_ring_ctx_ = nullptr;
        }
        waveOutClose(hwo);
        wave_out_handle_ = nullptr;
    } else if (wave_ring_ctx_) {
        delete reinterpret_cast<WaveOutRing*>(wave_ring_ctx_);
        wave_ring_ctx_ = nullptr;
    }
#endif
}

void VjAudioAx::on_ax_init() {
    std::lock_guard<std::mutex> lk(mtx_);
    if (!ax_initialized_) {
        // AX normally starts AI in its output initialization. Movie playback replaces
        // that running channel's callback and buffer without calling AIStartDMA.
        ai_dma_started_ = true;
        ax_initialized_ = true;
    }
}

void VjAudioAx::set_movie_dma_rate(uint32_t rate) {
    std::lock_guard<std::mutex> lock(mtx_);
    // Only the nominal 32 kHz AI mode needs the GameCube movie clock correction.
    open_movie_rate_ = rate == 32028u ? rate : 0u;
    // DVD closes after its final read, while several seconds can still be
    // buffered by the movie player. Keep the clock until the DMA owner releases it.
    if (!rate && ai_dma_started_ && (ai_dma_armed_ || active_dma_len_)) return;
    movie_dma_rate_ = open_movie_rate_;
    dma_phase_ = 0;
    dma_history_ = {};
}

void VjAudioAx::on_ai_init() {
    std::lock_guard<std::mutex> lk(mtx_);
    movie_dma_rate_ = open_movie_rate_;
    dma_phase_ = 0;
    dma_history_ = {};
    ai_dma_started_ = false;
    ai_dma_armed_ = false;
    ai_dma_cursor_  = 0u;
    active_dma_len_ = ai_dma_len_ = ai_dma_addr_ = 0u;
}

void VjAudioAx::on_ai_init_dma(uint32_t mem1_addr, uint32_t len_bytes) {
    std::lock_guard<std::mutex> lk(mtx_);
    // AI DMA registers hold a physical MEM1 address and lengths in 32-byte bursts.
    ai_dma_addr_ = mem1_addr & 0x03FFFFE0u;
    ai_dma_len_ = len_bytes & 0x000FFFE0u;
    ai_dma_armed_ = ai_dma_len_ != 0;
    ++dma_writes_;
}

void VjAudioAx::on_ai_start_dma() {
    std::lock_guard<std::mutex> lk(mtx_);
    ai_dma_started_ = true;
}

void VjAudioAx::on_ai_stop_dma() {
    std::lock_guard<std::mutex> lk(mtx_);
    movie_dma_rate_ = open_movie_rate_;
    dma_phase_ = 0;
    dma_history_ = {};
    ai_dma_started_ = false;
    ai_dma_armed_ = false;
    active_dma_len_ = ai_dma_cursor_ = 0u;
}

void VjAudioAx::discard_dma_buffers() {
    std::lock_guard<std::mutex> lk(mtx_);
    movie_dma_rate_ = open_movie_rate_;
    dma_phase_ = 0;
    dma_history_ = {};
    active_dma_len_ = ai_dma_cursor_ = 0u;
    ai_dma_armed_ = false;
}

uint32_t VjAudioAx::ai_dma_bytes_left() const {
    std::lock_guard<std::mutex> lk(mtx_);
    if (!ai_dma_started_) return 0;
    if (active_dma_len_) return active_dma_len_ - ai_dma_cursor_;
    return ai_dma_armed_ ? ai_dma_len_ : 0;
}

void VjAudioAx::on_ar_init() {
    std::lock_guard<std::mutex> lk(mtx_);
    ar_initialized_ = true;
}

void VjAudioAx::on_aram_transfer(Memory& mem, uint32_t type, uint32_t main_addr, uint32_t aram_addr, uint32_t length) {
    if (length == 0u) return;
    const uint32_t main_va = (main_addr < kGcRamBase) ? (kGcRamBase | (main_addr & 0x01FFFFFFu)) : main_addr;
    const uint32_t aram_off = aram_addr & 0x00FFFFFFu;
    if (aram_off >= mem.aram_size()) return;
    const size_t safe_len = (std::min)(static_cast<size_t>(length), mem.aram_size() - static_cast<size_t>(aram_off));
    if (!mem.is_valid_range(main_va, safe_len)) return;

    if (type == 0u) {
        // MRAM -> ARAM
        mem.read_bytes(main_va, mem.raw_aram() + aram_off, safe_len);
    } else {
        // ARAM -> MRAM
        mem.write_bytes(main_va, mem.raw_aram() + aram_off, safe_len);
    }

    std::lock_guard<std::mutex> lk(mtx_);
    aram_dma_bytes_ += safe_len;
}

AxVoiceState* VjAudioAx::find_voice_locked(uint32_t vpb_vaddr) {
    for (auto& v : voices_) {
        if (v.allocated && v.vpb_vaddr == vpb_vaddr) return &v;
    }
    return nullptr;
}

uint32_t VjAudioAx::acquire_voice(uint32_t priority, uint32_t vpb_vaddr) {
    std::lock_guard<std::mutex> lk(mtx_);
    for (size_t i = 0; i < voices_.size(); ++i) {
        if (!voices_[i].allocated) {
            voices_[i] = AxVoiceState{};
            voices_[i].allocated = true;
            voices_[i].priority  = priority;
            voices_[i].vpb_vaddr = vpb_vaddr;
            return vpb_vaddr;
        }
    }
    return 0u;
}

void VjAudioAx::free_voice(uint32_t vpb_vaddr) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (auto* v = find_voice_locked(vpb_vaddr)) {
        *v = AxVoiceState{};
    }
}

void VjAudioAx::set_voice_state(uint32_t vpb_vaddr, uint16_t state) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (auto* v = find_voice_locked(vpb_vaddr)) {
        v->running = (state != 0u);
    }
}

void VjAudioAx::set_voice_addr(uint32_t vpb_vaddr, const Memory& mem, uint32_t addr_struct_vaddr) {
    std::lock_guard<std::mutex> lk(mtx_);
    auto* v = find_voice_locked(vpb_vaddr);
    if (!v || !mem.is_valid_range(addr_struct_vaddr, 16u)) return;
    v->loop_flag               = (mem.read_u16(addr_struct_vaddr + 0u) != 0u);
    v->format                  = static_cast<AxVoiceFormat>(mem.read_u16(addr_struct_vaddr + 2u));
    v->aram_loop_addr          = (static_cast<uint32_t>(mem.read_u16(addr_struct_vaddr + 4u)) << 16) | mem.read_u16(addr_struct_vaddr + 6u);
    v->aram_end_addr           = (static_cast<uint32_t>(mem.read_u16(addr_struct_vaddr + 8u)) << 16) | mem.read_u16(addr_struct_vaddr + 10u);
    v->aram_start_addr         = (static_cast<uint32_t>(mem.read_u16(addr_struct_vaddr + 12u)) << 16) | mem.read_u16(addr_struct_vaddr + 14u);
    v->cursor_units            = v->aram_start_addr;
    v->frac_pos                = 0u;
    v->adpcm_loop_just_wrapped = false;
    v->resample_cur            = 0;
    v->resample_next           = 0;
    v->resample_primed         = false;
}

void VjAudioAx::set_voice_loop(uint32_t vpb_vaddr, uint16_t loop_flag) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (auto* v = find_voice_locked(vpb_vaddr)) {
        v->loop_flag = (loop_flag != 0u);
    }
}

void VjAudioAx::set_voice_loop_addr(uint32_t vpb_vaddr, uint32_t loop_addr) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (auto* v = find_voice_locked(vpb_vaddr)) {
        v->aram_loop_addr = loop_addr;
    }
}

void VjAudioAx::set_voice_end_addr(uint32_t vpb_vaddr, uint32_t end_addr) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (auto* v = find_voice_locked(vpb_vaddr)) {
        v->aram_end_addr = end_addr;
    }
}

void VjAudioAx::set_voice_adpcm(uint32_t vpb_vaddr, const Memory& mem, uint32_t adpcm_vaddr) {
    std::lock_guard<std::mutex> lk(mtx_);
    auto* v = find_voice_locked(vpb_vaddr);
    if (!v || !mem.is_valid_range(adpcm_vaddr, 40u)) return;
    for (uint32_t i = 0; i < 16u; ++i) {
        v->adpcm_coef[i] = mem.read_s16(adpcm_vaddr + i * 2u);
    }
    v->adpcm_pred_scale = mem.read_u16(adpcm_vaddr + 34u);
    v->adpcm_yn1        = mem.read_s16(adpcm_vaddr + 36u);
    v->adpcm_yn2        = mem.read_s16(adpcm_vaddr + 38u);
}

void VjAudioAx::set_voice_adpcm_loop(uint32_t vpb_vaddr, const Memory& mem, uint32_t loop_vaddr) {
    std::lock_guard<std::mutex> lk(mtx_);
    auto* v = find_voice_locked(vpb_vaddr);
    if (!v || !mem.is_valid_range(loop_vaddr, 6u)) return;
    v->loop_pred_scale       = mem.read_u16(loop_vaddr + 0u);
    v->loop_yn1              = mem.read_s16(loop_vaddr + 2u);
    v->loop_yn2              = mem.read_s16(loop_vaddr + 4u);
    v->adpcm_loop_configured = true;
}

void VjAudioAx::set_voice_src_ratio(uint32_t vpb_vaddr, float ratio) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (auto* v = find_voice_locked(vpb_vaddr)) {
        const float clamped = std::clamp(ratio, 0.0f, 4.0f);
        v->src_ratio = static_cast<uint32_t>(std::lround(clamped * 65536.0f));
    }
}

void VjAudioAx::set_voice_gain(uint32_t vpb_vaddr, float gain_left, float gain_right) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (auto* v = find_voice_locked(vpb_vaddr)) {
        v->gain_left  = std::clamp(gain_left, 0.0f, 2.0f);
        v->gain_right = std::clamp(gain_right, 0.0f, 2.0f);
    }
}

void VjAudioAx::set_voice_aux_a_send(uint32_t vpb_vaddr, float send) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (auto* v = find_voice_locked(vpb_vaddr)) {
        v->aux_a_send = std::clamp(send, 0.0f, 1.0f);
    }
}

int16_t VjAudioAx::decode_next_sample_locked(AxVoiceState& v, const Memory& mem) noexcept {
    if (!v.running) return 0;

    int16_t sample = 0;
    if (v.format == AxVoiceFormat::Pcm16) {
        sample = read_aram_be_s16(mem, v.cursor_units * 2u);
        v.cursor_units += 1u;
    } else if (v.format == AxVoiceFormat::Pcm8) {
        sample = static_cast<int16_t>(static_cast<int8_t>(read_aram_u8(mem, v.cursor_units)) * 256);
        v.cursor_units += 1u;
    } else {
        if ((v.cursor_units & 15u) < 2u) {
            const uint32_t hdr_byte = (v.cursor_units & ~15u) >> 1;
            if (!(v.adpcm_loop_just_wrapped && v.adpcm_loop_configured && v.loop_pred_scale != 0u)) {
                v.adpcm_pred_scale = read_aram_u8(mem, hdr_byte);
            }
            v.cursor_units = (v.cursor_units & ~15u) + 2u;
        }
        v.adpcm_loop_just_wrapped = false;

        const uint32_t byte_off = v.cursor_units >> 1;
        const uint8_t  raw_byte = read_aram_u8(mem, byte_off);
        const int32_t  nibble_u = ((v.cursor_units & 1u) == 0u) ? ((raw_byte >> 4) & 0xFu) : (raw_byte & 0xFu);
        const int32_t  nibble_s = (nibble_u >= 8) ? (nibble_u - 16) : nibble_u;
        const uint32_t pred_idx = (v.adpcm_pred_scale >> 4) & 7u;
        const int64_t  scale    = 1LL << (v.adpcm_pred_scale & 0xFu);
        const int64_t  c1       = v.adpcm_coef[pred_idx * 2u + 0u];
        const int64_t  c2       = v.adpcm_coef[pred_idx * 2u + 1u];
        const int64_t  pred     = (static_cast<int64_t>(nibble_s) * scale * 2048LL)
                                + (c1 * static_cast<int64_t>(v.adpcm_yn1))
                                + (c2 * static_cast<int64_t>(v.adpcm_yn2))
                                + 1024LL;
        sample = clamp_s16(pred >> 11);
        v.adpcm_yn2 = v.adpcm_yn1;
        v.adpcm_yn1 = sample;
        v.cursor_units += 1u;
    }

    if (v.aram_end_addr > 0u && v.cursor_units > v.aram_end_addr) {
        if (v.loop_flag && (v.aram_loop_addr <= v.aram_end_addr || v.aram_loop_addr < 0x02000000u)) {
            v.cursor_units = v.aram_loop_addr;
            if (v.format == AxVoiceFormat::Adpcm) {
                adpcm_loop_wraps_ += 1ull;
                v.adpcm_loop_just_wrapped = true;
                if (v.adpcm_loop_configured) {
                    v.adpcm_pred_scale = v.loop_pred_scale;
                    v.adpcm_yn1        = v.loop_yn1;
                    v.adpcm_yn2        = v.loop_yn2;
                } else {
                    const uint32_t loop_hdr_byte = (v.aram_loop_addr & ~15u) >> 1;
                    v.adpcm_pred_scale = read_aram_u8(mem, loop_hdr_byte);
                }
            }
        } else {
            v.running = false;
        }
    }

    return sample;
}

void VjAudioAx::apply_aux_a_delay_locked(
    std::array<float, kAxSubframeSamples * 2u>& accum,
    const std::array<float, kAxSubframeSamples * 2u>& aux_send
) noexcept {
    if (!aux_a_cfg_.enabled || aux_a_ring_.size() != static_cast<size_t>(kAxAuxADelayStereoFrames) * 2u) {
        return;
    }

    // Map ms -> frames @ 32 kHz (32 frames/ms), strictly bounded inside the 12,480-frame (49,920-byte) ring.
    const uint32_t delay_l = std::clamp(aux_a_cfg_.delay_ms_left * 32u, 1u, kAxAuxADelayStereoFrames - 1u);
    const uint32_t delay_r = std::clamp(aux_a_cfg_.delay_ms_right * 32u, 1u, kAxAuxADelayStereoFrames - 1u);
    const float fb_l       = aux_a_cfg_.feedback_left;
    const float fb_r       = aux_a_cfg_.feedback_right;
    const float wet        = aux_a_cfg_.wet_mix;
    const float send_g     = aux_a_cfg_.send_gain;
    const float damp       = aux_a_cfg_.damping;
    const float one_m_damp = 1.0f - damp;

    for (uint32_t s = 0u; s < kAxSubframeSamples; ++s) {
        const uint32_t rd_l = (aux_a_write_pos_ + kAxAuxADelayStereoFrames - delay_l) % kAxAuxADelayStereoFrames;
        const uint32_t rd_r = (aux_a_write_pos_ + kAxAuxADelayStereoFrames - delay_r) % kAxAuxADelayStereoFrames;

        const float tap_l = static_cast<float>(aux_a_ring_[static_cast<size_t>(rd_l) * 2u + 0u]);
        const float tap_r = static_cast<float>(aux_a_ring_[static_cast<size_t>(rd_r) * 2u + 1u]);

        // One-pole low-pass damping in the feedback return prevents metallic harshness and high-freq buzz.
        aux_a_lp_left_  = aux_a_lp_left_ * damp + tap_l * one_m_damp;
        aux_a_lp_right_ = aux_a_lp_right_ * damp + tap_r * one_m_damp;

        const float in_l = aux_send[s * 2u + 0u] * send_g + aux_a_lp_left_ * fb_l;
        const float in_r = aux_send[s * 2u + 1u] * send_g + aux_a_lp_right_ * fb_r;

        aux_a_ring_[static_cast<size_t>(aux_a_write_pos_) * 2u + 0u] = clamp_float_to_s16(in_l);
        aux_a_ring_[static_cast<size_t>(aux_a_write_pos_) * 2u + 1u] = clamp_float_to_s16(in_r);

        accum[s * 2u + 0u] += tap_l * wet;
        accum[s * 2u + 1u] += tap_r * wet;

        aux_a_write_pos_ = (aux_a_write_pos_ + 1u) % kAxAuxADelayStereoFrames;
    }
    aux_a_processed_frames_ += kAxSubframeSamples;
}

void VjAudioAx::update_ring_watermark_locked(uint32_t queued_buffers) noexcept {
    ring_queued_buffers_ = queued_buffers;
    if (!ring_watermark_seen_) {
        ring_watermark_seen_ = true;
        ring_low_watermark_  = queued_buffers;
        ring_high_watermark_ = queued_buffers;
    } else {
        ring_low_watermark_  = (std::min)(ring_low_watermark_, queued_buffers);
        ring_high_watermark_ = (std::max)(ring_high_watermark_, queued_buffers);
        if (queued_buffers == 0u) {
            ring_underrun_count_ += 1ull;
        }
    }
}

void VjAudioAx::record_ring_watermark(uint32_t queued_buffers) noexcept {
    std::lock_guard<std::mutex> lk(mtx_);
    update_ring_watermark_locked(queued_buffers);
}

std::optional<int> VjAudioAx::desktop_pacing_adjustment_us() const {
#ifdef _WIN32
    std::lock_guard<std::mutex> lk(mtx_);
    const auto* ring = static_cast<const WaveOutRing*>(wave_ring_ctx_);
    if (!headless_ && !muted_ && ring) {
        const auto queued = ring->queued() * ring->blocks_per_packet + ring->pending_blocks;
        if (movie_dma_rate_) {
            const int deficit = static_cast<int>(ring->movie_target_depth - (std::min)(queued, ring->movie_target_depth));
            return std::clamp(deficit - 3, -3, 16) * 850;
        }
        // A single 20 ms packet completion must not shift the video deadline.
        // Recover promptly below 100 ms and gently slow down above 220 ms.
        const int blocks = static_cast<int>(queued);
        if (blocks < 20) return (std::min)(20 - blocks, 16) * 850;
        if (blocks > 44) return -(std::min)(blocks - 44, 8) * 320;
        return 0;
    }
#endif
    return std::nullopt;
}

void VjAudioAx::submit_to_host_output_locked(const int16_t* stereo_pcm, uint32_t frame_count) {
    if (headless_ || muted_ || !stereo_pcm || frame_count == 0u) return;
#ifdef _WIN32
    if (!wave_out_handle_) {
        auto now = std::chrono::steady_clock::now();
        if (now < retry_output_at_) return;
        WAVEFORMATEX wfx{};
        wfx.wFormatTag      = WAVE_FORMAT_PCM;
        wfx.nChannels       = 2;
        wfx.nSamplesPerSec  = kAxOutputSampleRate48kHz;
        wfx.wBitsPerSample  = 16;
        wfx.nBlockAlign     = 4;
        wfx.nAvgBytesPerSec = wfx.nSamplesPerSec * wfx.nBlockAlign;
        HWAVEOUT hwo = nullptr;
        if (waveOutOpen(&hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
            wave_out_handle_ = reinterpret_cast<void*>(hwo);
        } else {
            retry_output_at_ = now + std::chrono::seconds(1);
        }
    }
    if (wave_out_handle_) {
        HWAVEOUT hwo = reinterpret_cast<HWAVEOUT>(wave_out_handle_);
        if (!wave_ring_ctx_) {
            wave_ring_ctx_ = new WaveOutRing();
        }
        auto* ring = reinterpret_cast<WaveOutRing*>(wave_ring_ctx_);

        const uint32_t queued = ring->queued();
        if (host_frames_submitted_ || queued) update_ring_watermark_locked(queued);

        if (!host_frames_submitted_ && !ring->priming) {
            ring->priming = waveOutPause(hwo) == MMSYSERR_NOERROR;
        }
        if (queued == WaveOutRing::kNumBufs) {
            ++ring_full_drops_;
            return;
        }
        const size_t slot = ring->next_slot;
        WAVEHDR& hdr = ring->headers[slot];
        if (ring->prepared[slot] && (hdr.dwFlags & WHDR_INQUEUE) != 0u) {
            ++ring_full_drops_;
            return;
        }
        if (!ring->prepared[slot]) {
            hdr.lpData = reinterpret_cast<LPSTR>(ring->pcms[slot].data());
            hdr.dwBufferLength = sizeof(ring->pcms[slot]);
            if (waveOutPrepareHeader(hwo, &hdr, sizeof(hdr)) != MMSYSERR_NOERROR) { ++ring_full_drops_; return; }
            ring->prepared[slot] = true;
        }
        const uint32_t n = ring->write_pcm(slot, stereo_pcm, (std::min)(frame_count, kAxSubframeSamples48k),
                                           queued * ring->blocks_per_packet + ring->pending_blocks, desktop_clock_sync_, movie_dma_rate_ != 0u);
        ring->pending_frames += n;
        if (++ring->pending_blocks < ring->blocks_per_packet) return;
        const uint32_t packet_frames = ring->pending_frames;
        ring->pending_blocks = ring->pending_frames = 0;
        hdr.dwBufferLength = packet_frames * 4u;
        if (waveOutWrite(hwo, &hdr, sizeof(hdr)) == MMSYSERR_NOERROR) {
            if (ring->submitted_pcm.is_open()) ring->submitted_pcm.write(hdr.lpData, hdr.dwBufferLength);
            host_frames_submitted_ += packet_frames;
            ring->next_slot = (slot + 1u) % WaveOutRing::kNumBufs;
            update_ring_watermark_locked(queued + 1u);
            if (ring->priming && (queued + 1u) * ring->blocks_per_packet >= ring->target_depth - 4u && waveOutRestart(hwo) == MMSYSERR_NOERROR) {
                ring->priming = false;
                ++output_starts_;
            }
        } else {
            ring_full_drops_ += ring->blocks_per_packet;
        }
    }
#else
    (void)stereo_pcm;
    (void)frame_count;
#endif
}

void VjAudioAx::mix_voices_locked(const Memory& mem, std::array<float, kAxSubframeSamples * 2u>& accum) {
    std::array<float, kAxSubframeSamples * 2u> aux_send{};
    const float master_gain = muted_ ? 0.0f : volume_;
    for (auto& v : voices_) {
        if (!v.allocated || !v.running) continue;
        if (!v.resample_primed) {
            v.resample_cur = decode_next_sample_locked(v, mem);
            v.resample_next = v.running ? decode_next_sample_locked(v, mem) : 0;
            v.resample_primed = true;
        }
        const uint32_t ratio = v.src_ratio;
        const float v_send = v.aux_a_send;
        for (uint32_t s = 0; s < kAxSubframeSamples; ++s) {
            const float frac = static_cast<float>(v.frac_pos & 0xFFFFu) / 65536.0f;
            const float interp = static_cast<float>(v.resample_cur) * (1.0f - frac)
                               + static_cast<float>(v.resample_next) * frac;
            const float f = interp * master_gain;
            const float fl = f * v.gain_left;
            const float fr = f * v.gain_right;
            accum[s * 2u + 0u] += fl;
            accum[s * 2u + 1u] += fr;
            if (aux_a_cfg_.enabled && v_send > 0.0f) {
                aux_send[s * 2u + 0u] += fl * v_send;
                aux_send[s * 2u + 1u] += fr * v_send;
            }

            v.frac_pos += ratio;
            uint32_t adv = v.frac_pos >> 16;
            v.frac_pos &= 0xFFFFu;
            while (adv > 0u) {
                v.resample_cur = v.resample_next;
                v.resample_next = v.running ? decode_next_sample_locked(v, mem) : 0;
                --adv;
            }
            if (!v.running && v.resample_cur == 0 && v.resample_next == 0) break;
        }
    }

    if (aux_a_cfg_.enabled) {
        apply_aux_a_delay_locked(accum, aux_send);
    }

}

void VjAudioAx::resample_32k_to_48k_locked(
    const std::array<float, kAxSubframeSamples * 2u>& in_32k,
    std::array<float, kAxSubframeSamples48k * 2u>& out_48k
) noexcept {
    const float prev_l = resampler_48k_.primed ? resampler_48k_.prev_l : static_cast<float>(in_32k[0]);
    const float prev_r = resampler_48k_.primed ? resampler_48k_.prev_r : static_cast<float>(in_32k[1]);

    auto get_ext_l = [&](uint32_t idx) noexcept -> float {
        return (idx == 0u) ? prev_l : static_cast<float>(in_32k[(idx - 1u) * 2u + 0u]);
    };
    auto get_ext_r = [&](uint32_t idx) noexcept -> float {
        return (idx == 0u) ? prev_r : static_cast<float>(in_32k[(idx - 1u) * 2u + 1u]);
    };

    for (uint32_t k = 0u; k < kAxSubframeSamples48k; ++k) {
        const uint32_t num = 2u * (k + 1u);
        const uint32_t i0  = num / 3u;
        const uint32_t rem = num % 3u;

        float l = 0.0f;
        float r = 0.0f;
        if (rem == 0u) {
            l = get_ext_l(i0);
            r = get_ext_r(i0);
        } else {
            const float alpha = static_cast<float>(rem) / 3.0f;
            const float one_minus = 1.0f - alpha;
            l = get_ext_l(i0) * one_minus + get_ext_l(i0 + 1u) * alpha;
            r = get_ext_r(i0) * one_minus + get_ext_r(i0 + 1u) * alpha;
        }
        out_48k[k * 2u + 0u] = l;
        out_48k[k * 2u + 1u] = r;
    }

    resampler_48k_.prev_l = static_cast<float>(in_32k[(kAxSubframeSamples - 1u) * 2u + 0u]);
    resampler_48k_.prev_r = static_cast<float>(in_32k[(kAxSubframeSamples - 1u) * 2u + 1u]);
    resampler_48k_.primed = true;
}

void VjAudioAx::render_subframe(const Memory& mem, std::span<int16_t> out, const DmaCompletion& complete) {
    std::unique_lock lock(mtx_);
    const bool rate48 = output_sample_rate_hz_ == kAxOutputSampleRate48kHz;
    std::array<float, kAxSubframeSamples * 2u> voices{};
    std::array<float, kAxSubframeSamples48k * 2u> upsampled{};
    mix_voices_locked(mem, voices);
    if (rate48) resample_32k_to_48k_locked(voices, upsampled);
    auto accum = rate48 ? std::span<float>(upsampled) : std::span<float>(voices);

    const float gain = muted_ ? 0.0f : volume_;
    // title.h4m has 32,028 source frames/sec. Using 160 frames every 5 ms
    // eventually lets the guest movie producer overwrite an unread audio packet.
    const uint32_t source_rate = !rate48 && ai_dma_started_ && (active_dma_len_ || ai_dma_armed_)
        ? movie_dma_rate_ : 0u;
    std::array<float, (kAxSubframeSamples + 3u) * 2u> source;
    std::span<float> dma = accum;
    if (source_rate) {
        const auto frames = (dma_phase_ + kAxSubframeSamples * source_rate) / kAxSampleRateHz;
        std::copy(dma_history_.begin(), dma_history_.end(), source.begin());
        dma = std::span<float>(source).subspan(4u, frames * 2u);
        std::fill(dma.begin(), dma.end(), 0.f);
    }
    size_t offset = 0;
    while (offset < dma.size() && ai_dma_started_) {
        if (!active_dma_len_) {
            if (!ai_dma_armed_) break;
            ai_dma_armed_ = false;
            ++dma_latches_;
            active_dma_addr_ = ai_dma_addr_;
            active_dma_len_ = ai_dma_len_;
            ai_dma_cursor_ = 0u;
        }
        const size_t samples = (std::min)(dma.size() - offset, size_t((active_dma_len_ - ai_dma_cursor_) / 2u));
        const uint32_t start = active_dma_addr_ + ai_dma_cursor_;
        if (start <= kGcRamSize && samples * 2u <= kGcRamSize - start) {
            const auto* pcm = mem.raw_ram() + start;
            for (size_t i = 0; i < samples; ++i) {
                const auto sample = static_cast<int16_t>((uint16_t(pcm[2*i]) << 8) | pcm[2*i+1]);
                dma[offset + i] += static_cast<float>(sample) * gain;
            }
        }
        offset += samples;
        ai_dma_cursor_ += static_cast<uint32_t>(samples * 2u);
        dma_stereo_frames_ += samples / 2u;
        if (ai_dma_cursor_ == active_dma_len_) {
            active_dma_len_ = ai_dma_cursor_ = 0;
            if (!complete) continue;
            // Guest code may reprogram or stop DMA. Latch its descriptor on the next burst.
            lock.unlock();
            complete();
            lock.lock();
        }
    }

    if (source_rate) {
        uint32_t phase = dma_phase_;
        for (size_t i = 0; i < kAxSubframeSamples; ++i) {
            phase += source_rate;
            const size_t left = (phase / kAxSampleRateHz) * 2u;
            const float fraction = static_cast<float>(phase % kAxSampleRateHz) / kAxSampleRateHz;
            for (size_t ch = 0; ch < 2; ++ch)
                voices[2u*i+ch] += std::lerp(source[left+ch], source[left+2u+ch], fraction);
        }
        dma_phase_ = phase % kAxSampleRateHz;
        std::copy_n(dma.end() - 4, 4, dma_history_.begin());
    }

    std::array<int16_t, kAxSubframeSamples48k * 2u> pcm{};
    static const VjV3AudioSoftLimiter limiter{};
    constexpr float pcm_scale = 32768.0f;
    uint64_t nz = 0ull;
    for (size_t i = 0; i < accum.size(); ++i) {
        float sample = accum[i];
        if (!std::isfinite(sample)) {
            ++non_finite_samples_;
            sample = 0.0f;
        }
        if (soft_limiter_enabled_) {
            bool limited = false;
            sample = limiter.soft_limit_sample(sample / pcm_scale, &limited) * pcm_scale;
            if (limited) {
                ++soft_limited_samples_;
            }
        }
        peak_abs_ = (std::max)(peak_abs_, std::fabs(sample) / pcm_scale);
        if (sample < -pcm_scale || sample > pcm_scale - 1.0f) {
            ++clipped_samples_;
        }
        sample = std::clamp(sample, -pcm_scale, pcm_scale - 1.0f);
        const int16_t v = static_cast<int16_t>(std::lround(sample));
        pcm[i] = v;
        if (v != 0) ++nz;
    }

    subframes_mixed_ += 1ull;
    nonzero_samples_ += nz;

    // Keep WinMM at 48 kHz for the lifetime of the device. Changing the guest DSP
    // selector must never discard queued samples or reinterpret their sample rate.
    if (rate48) {
        submit_to_host_output_locked(pcm.data(), kAxSubframeSamples48k);
        if (out.size() == pcm.size()) {
            std::copy(pcm.begin(), pcm.end(), out.begin());
        } else {
            for (size_t i = 0; i < kAxSubframeSamples; ++i) {
                const size_t src = (3u*i/2u)*2u;
                for (size_t ch = 0; ch < 2; ++ch) {
                    const int sample = pcm[src + ch];
                    out[2*i+ch] = static_cast<int16_t>((i & 1u) ? (sample + pcm[src+2+ch])/2 : sample);
                }
            }
        }
    } else {
        if (out.size() == voices.size()) std::copy_n(pcm.begin(), out.size(), out.begin());
        if (!headless_ || out.size() == upsampled.size()) {
            std::copy_n(pcm.begin(), voices.size(), voices.begin());
            resample_32k_to_48k_locked(voices, upsampled);
            std::transform(upsampled.begin(), upsampled.end(), pcm.begin(), clamp_float_to_s16);
            if (out.size() == pcm.size()) std::copy(pcm.begin(), pcm.end(), out.begin());
            submit_to_host_output_locked(pcm.data(), kAxSubframeSamples48k);
        }
    }
}

void VjAudioAx::mix_subframe(const Memory& mem, std::array<int16_t, kAxSubframeSamples * 2u>& out,
                             const DmaCompletion& complete) {
    render_subframe(mem, out, complete);
}

void VjAudioAx::mix_subframe_48khz(const Memory& mem, std::array<int16_t, kAxSubframeSamples48k * 2u>& out,
                                   const DmaCompletion& complete) {
    render_subframe(mem, out, complete);
}

void VjAudioAx::sync_voices_to_guest_ram(Memory& mem) const {
    std::lock_guard<std::mutex> lk(mtx_);
    for (const auto& v : voices_) {
        if (!v.allocated || v.vpb_vaddr == 0u || !mem.is_valid_range(v.vpb_vaddr, 0x240u)) {
            continue;
        }
        const uint32_t cur_clamped = (!v.running && v.aram_end_addr > 0u && v.cursor_units > v.aram_end_addr)
            ? v.aram_end_addr
            : v.cursor_units;
        mem.write_u32(v.vpb_vaddr + 0x1B2u, cur_clamped);
        if (v.format == AxVoiceFormat::Adpcm) {
            mem.write_u16(v.vpb_vaddr + 0x1D8u, static_cast<uint16_t>(v.adpcm_pred_scale));
            mem.write_u16(v.vpb_vaddr + 0x1DAu, static_cast<uint16_t>(v.adpcm_yn1));
            mem.write_u16(v.vpb_vaddr + 0x1DCu, static_cast<uint16_t>(v.adpcm_yn2));
        }
        if (!v.running && mem.read_u16(v.vpb_vaddr + 0x146u) != 0u) {
            mem.write_u16(v.vpb_vaddr + 0x146u, 0u);
            mem.write_u32(v.vpb_vaddr + 0x20u, 1u);
        }
    }
}

AudioDiagStats VjAudioAx::stats() const {
    std::lock_guard<std::mutex> lk(mtx_);
    AudioDiagStats s{};
    s.ax_initialized         = ax_initialized_;
    s.ai_dma_started         = ai_dma_started_;
    s.ar_initialized         = ar_initialized_;
    s.headless_mode          = headless_;
    s.ai_dma_addr            = ai_dma_addr_;
    s.ai_dma_len             = ai_dma_len_;
    s.dma_writes = dma_writes_;
    s.dma_latches = dma_latches_;
    s.dma_stereo_frames = dma_stereo_frames_;
    s.subframes_mixed        = subframes_mixed_;
    s.nonzero_samples        = nonzero_samples_;
    s.clipped_samples        = clipped_samples_;
    s.soft_limited_samples   = soft_limited_samples_;
    s.non_finite_samples     = non_finite_samples_;
    s.peak_abs               = peak_abs_;
    s.soft_limiter_active    = soft_limiter_enabled_ && subframes_mixed_ > 0u;
    s.aram_dma_bytes         = aram_dma_bytes_;
    s.output_sample_rate_hz  = output_sample_rate_hz_;
    s.ring_queued_buffers    = ring_queued_buffers_;
    s.output_starts = output_starts_;
    s.host_frames_submitted  = host_frames_submitted_;
    s.ring_full_drops        = ring_full_drops_;
    s.ring_underrun_count    = ring_underrun_count_;
    s.ring_low_watermark     = ring_low_watermark_;
    s.ring_high_watermark    = ring_high_watermark_;
    s.adpcm_loop_wraps       = adpcm_loop_wraps_;
    s.aux_a_delay_enabled    = aux_a_cfg_.enabled;
    s.aux_a_buffer_bytes     = kAxAuxADelayBufferBytes;
    s.aux_a_processed_frames = aux_a_processed_frames_;
    for (const auto& v : voices_) {
        if (v.allocated) s.allocated_voices += 1u;
        if (v.allocated && v.running) s.active_voices += 1u;
    }
    return s;
}

} // namespace vj::runtime
