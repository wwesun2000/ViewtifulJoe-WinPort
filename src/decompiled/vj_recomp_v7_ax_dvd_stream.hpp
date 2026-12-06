#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj::decompiled {

// Verified GVFJ08 Rev 0 anchors strictly from re_data/re_anchors_phase4_gameplay.json
inline constexpr uint32_t kVjV7AddrAudioSeqTick       = 0x80122FC0u;
inline constexpr uint32_t kVjV7AddrDvdAramWorkerPoll  = 0x8000B480u;
inline constexpr uint32_t kVjV7AddrFiberSchedulerTick = 0x800E389Cu;
inline constexpr uint32_t kVjV7AddrDiscResetGate      = 0x800E529Cu;

inline constexpr uint32_t kVjV7AxMaxVoices            = 64u;
inline constexpr uint32_t kVjV7AxSourceHz             = 32000u;
inline constexpr uint32_t kVjV7AxTargetHz             = 48000u;
inline constexpr uint32_t kVjV7DvdMaxQueueSlots       = 32u;
inline constexpr uint32_t kVjV7FiberSyncMaxRounds     = 256u;

struct VjV7DspAdpcmState {
    std::array<int16_t, 16> coefs{};
    int16_t yn1 = 0;
    int16_t yn2 = 0;
    uint32_t nibble_pos = 0u;
    uint32_t loop_start_nibble = 0u;
    uint32_t end_nibble = 0u;
    bool loop_enabled = false;
};

struct VjV7AxVoice {
    bool active = false;
    uint32_t phase_16_16 = 0u;
    uint32_t step_16_16 = 0x0000AAAABu & 0xFFFFu; // 32000/48000 * 65536 = 43691
    float gain_left = 1.0f;
    float gain_right = 1.0f;
    const uint8_t* adpcm_bytes = nullptr;
    size_t adpcm_byte_len = 0u;
    VjV7DspAdpcmState adpcm{};
    int16_t current_sample = 0;
    int16_t next_sample = 0;
};

struct VjV7DvdAsyncJob {
    bool occupied = false;
    bool completed = false;
    uint32_t job_id = 0u;
    uint32_t total_bytes = 0u;
    uint32_t transferred_bytes = 0u;
    uint32_t bytes_per_poll = 4096u;
    uint32_t callback_tag = 0u;
};

struct VjV7DvdDrainResult {
    uint32_t rounds_executed = 0u;
    uint32_t jobs_completed = 0u;
    bool hit_round_ceiling = false;
};

class VjV7RecompAxDvdStream {
public:
    VjV7RecompAxDvdStream() noexcept = default;

    // Allocation-free DSP-ADPCM single nibble decode.
    [[nodiscard]] static int16_t decode_adpcm_nibble(const uint8_t* data, size_t byte_len, VjV7DspAdpcmState& st) noexcept;

    // Soft-clipping headroom limiter (-1.5 dBFS knee).
    [[nodiscard]] static float soft_clip_sample(float x) noexcept;

    // Resets all voices and DVD async slots.
    void reset() noexcept;

    // Allocates/configures a voice slot (0..63) without heap allocation.
    [[nodiscard]] bool start_voice(
        uint32_t slot,
        const uint8_t* adpcm_bytes,
        size_t adpcm_byte_len,
        const VjV7DspAdpcmState& initial_state,
        float gain_left,
        float gain_right,
        uint32_t src_rate_hz = kVjV7AxSourceHz
    ) noexcept;

    // Mixes active voices into interleaved stereo PCM16 (48 kHz target), allocation-free.
    void mix_stereo_48khz(int16_t* out_interleaved_stereo, size_t stereo_frames) noexcept;

    // Deterministic DVD async queue matching DEC-024 256-round cooperative fiber sync invariants.
    [[nodiscard]] bool enqueue_dvd_job(uint32_t job_id, uint32_t total_bytes, uint32_t bytes_per_poll, uint32_t callback_tag) noexcept;
    [[nodiscard]] VjV7DvdDrainResult drain_dvd_async_queue(uint32_t max_rounds = kVjV7FiberSyncMaxRounds) noexcept;
    [[nodiscard]] uint32_t pending_dvd_jobs() const noexcept;
    [[nodiscard]] uint32_t active_voice_count() const noexcept;

private:
    std::array<VjV7AxVoice, kVjV7AxMaxVoices> voices_{};
    std::array<VjV7DvdAsyncJob, kVjV7DvdMaxQueueSlots> dvd_queue_{};
};

} // namespace vj::decompiled
