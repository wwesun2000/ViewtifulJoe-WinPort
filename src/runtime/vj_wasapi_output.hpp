#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

// ============================================================================
// 1. Zero-Allocation Lock-Free SPSC Stereo Float Ring Buffer
// ============================================================================

class LockFreeAudioRing {
public:
    // Capacity is rounded up to a power of two (minimum 64 stereo frames).
    explicit LockFreeAudioRing(size_t min_capacity_frames = 4096u);

    LockFreeAudioRing(const LockFreeAudioRing&)            = delete;
    LockFreeAudioRing& operator=(const LockFreeAudioRing&) = delete;

    void reset() noexcept;

    // Producer-thread only: pushes interleaved stereo float frames (size == frames * 2).
    // Returns number of stereo frames written without allocating memory.
    size_t push_frames(std::span<const float> interleaved_lr) noexcept;

    // Consumer-thread only: pops up to (dst.size() / 2) stereo frames.
    // Any remaining tail frames on underrun are strictly zero-filled.
    // Returns actual valid frames popped (before zero-fill).
    size_t pop_frames(std::span<float> dst_interleaved_lr) noexcept;

    [[nodiscard]] size_t capacity_frames() const noexcept { return capacity_frames_; }
    [[nodiscard]] size_t available_read() const noexcept;
    [[nodiscard]] size_t available_write() const noexcept;

private:
    static size_t next_power_of_two(size_t n) noexcept;

    size_t               capacity_frames_ = 0u;
    size_t               index_mask_      = 0u;
    std::vector<float>   storage_{}; // Pre-allocated once: capacity_frames_ * 2 floats

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
    alignas(64) std::atomic<uint64_t> write_pos_{ 0u };
    alignas(64) std::atomic<uint64_t> read_pos_{ 0u };
#ifdef _MSC_VER
#pragma warning(pop)
#endif
};

// ============================================================================
// 2. WASAPI Shared-Mode Event-Driven Audio Sink with Headless CI Null-Sink
// ============================================================================

enum class AudioSinkMode : uint8_t {
    HeadlessNullSink  = 0u,
    WasapiSharedEvent = 1u
};

struct WasapiOutputConfig {
    uint32_t      sample_rate_hz          = 48000u;
    uint32_t      ring_capacity_frames    = 4096u;
    uint32_t      period_frames           = 480u; // 10 ms @ 48 kHz
    AudioSinkMode requested_mode          = AudioSinkMode::WasapiSharedEvent;
    bool          allow_headless_fallback = true;
    float         master_volume           = 1.0f; // Clamped to [0.0, 2.0]
    bool          muted                   = false;
};

struct WasapiOutputStats {
    AudioSinkMode active_mode     = AudioSinkMode::HeadlessNullSink;
    bool          running         = false;
    uint32_t      sample_rate_hz  = 48000u;
    uint64_t      frames_pushed   = 0u;
    uint64_t      frames_rendered = 0u;
    uint64_t      overrun_frames  = 0u;
    uint64_t      underrun_events = 0u;
    uint64_t      underrun_frames = 0u;
    size_t        buffered_frames = 0u;
};

class VjWasapiOutput {
public:
    explicit VjWasapiOutput(WasapiOutputConfig cfg = {});
    ~VjWasapiOutput();

    VjWasapiOutput(const VjWasapiOutput&)            = delete;
    VjWasapiOutput& operator=(const VjWasapiOutput&) = delete;

    bool start(std::string& err_msg);
    void stop() noexcept;

    // Pushes interleaved stereo floats into the lock-free SPSC ring buffer.
    size_t submit_stereo_frames(std::span<const float> interleaved_lr) noexcept;

    // Pulls one rendered block (applying master volume, mute attenuation, and underrun zero-fill).
    // Used directly by headless CI null-sink and internally by the WASAPI event callback pump.
    size_t pump_output_block(std::span<float> dst_interleaved_lr) noexcept;

    void set_master_volume(float volume) noexcept;
    [[nodiscard]] float master_volume() const noexcept { return master_volume_.load(std::memory_order_relaxed); }

    void set_muted(bool muted) noexcept { muted_.store(muted, std::memory_order_relaxed); }
    [[nodiscard]] bool is_muted() const noexcept { return muted_.load(std::memory_order_relaxed); }

    [[nodiscard]] bool is_running() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] AudioSinkMode active_mode() const noexcept { return active_mode_; }
    [[nodiscard]] WasapiOutputStats stats() const noexcept;

private:
    WasapiOutputConfig        cfg_{};
    LockFreeAudioRing         ring_;
    AudioSinkMode             active_mode_ = AudioSinkMode::HeadlessNullSink;
    std::atomic<bool>         running_{ false };
    std::atomic<float>        master_volume_{ 1.0f };
    std::atomic<bool>         muted_{ false };

    std::atomic<uint64_t>     frames_pushed_{ 0u };
    std::atomic<uint64_t>     frames_rendered_{ 0u };
    std::atomic<uint64_t>     overrun_frames_{ 0u };
    std::atomic<uint64_t>     underrun_events_{ 0u };
    std::atomic<uint64_t>     underrun_frames_{ 0u };
};

} // namespace vj::runtime
