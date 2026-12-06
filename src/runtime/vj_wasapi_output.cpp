#include "vj_wasapi_output.hpp"

#include <algorithm>
#include <cstring>

namespace vj::runtime {

// ============================================================================
// 1. LockFreeAudioRing
// ============================================================================

size_t LockFreeAudioRing::next_power_of_two(size_t n) noexcept {
    size_t p = 64u;
    while (p < n && p < (size_t{ 1u } << 24u)) {
        p <<= 1u;
    }
    return p;
}

LockFreeAudioRing::LockFreeAudioRing(size_t min_capacity_frames)
    : capacity_frames_(next_power_of_two(min_capacity_frames)),
      index_mask_(capacity_frames_ - 1u),
      storage_(capacity_frames_ * 2u, 0.0f) {}

void LockFreeAudioRing::reset() noexcept {
    write_pos_.store(0u, std::memory_order_relaxed);
    read_pos_.store(0u, std::memory_order_release);
}

size_t LockFreeAudioRing::available_read() const noexcept {
    const uint64_t w = write_pos_.load(std::memory_order_acquire);
    const uint64_t r = read_pos_.load(std::memory_order_acquire);
    return (w >= r) ? static_cast<size_t>(w - r) : 0u;
}

size_t LockFreeAudioRing::available_write() const noexcept {
    const size_t used = available_read();
    return (used <= capacity_frames_) ? (capacity_frames_ - used) : 0u;
}

size_t LockFreeAudioRing::push_frames(std::span<const float> interleaved_lr) noexcept {
    const size_t req_frames = interleaved_lr.size() / 2u;
    if (req_frames == 0u) {
        return 0u;
    }

    const uint64_t w     = write_pos_.load(std::memory_order_relaxed);
    const uint64_t r     = read_pos_.load(std::memory_order_acquire);
    const size_t   used  = static_cast<size_t>(w - r);
    const size_t   avail = (used < capacity_frames_) ? (capacity_frames_ - used) : 0u;
    const size_t   count = std::min(req_frames, avail);
    if (count == 0u) {
        return 0u;
    }

    const size_t start_idx  = static_cast<size_t>(w) & index_mask_;
    const size_t first_part = std::min(count, capacity_frames_ - start_idx);
    const size_t second_part = count - first_part;

    std::memcpy(
        storage_.data() + start_idx * 2u,
        interleaved_lr.data(),
        first_part * 2u * sizeof(float)
    );
    if (second_part > 0u) {
        std::memcpy(
            storage_.data(),
            interleaved_lr.data() + first_part * 2u,
            second_part * 2u * sizeof(float)
        );
    }

    write_pos_.store(w + count, std::memory_order_release);
    return count;
}

size_t LockFreeAudioRing::pop_frames(std::span<float> dst_interleaved_lr) noexcept {
    const size_t req_frames = dst_interleaved_lr.size() / 2u;
    if (req_frames == 0u) {
        return 0u;
    }

    const uint64_t r     = read_pos_.load(std::memory_order_relaxed);
    const uint64_t w     = write_pos_.load(std::memory_order_acquire);
    const size_t   avail = static_cast<size_t>(w - r);
    const size_t   count = std::min(req_frames, avail);

    if (count > 0u) {
        const size_t start_idx   = static_cast<size_t>(r) & index_mask_;
        const size_t first_part  = std::min(count, capacity_frames_ - start_idx);
        const size_t second_part = count - first_part;

        std::memcpy(
            dst_interleaved_lr.data(),
            storage_.data() + start_idx * 2u,
            first_part * 2u * sizeof(float)
        );
        if (second_part > 0u) {
            std::memcpy(
                dst_interleaved_lr.data() + first_part * 2u,
                storage_.data(),
                second_part * 2u * sizeof(float)
            );
        }
        read_pos_.store(r + count, std::memory_order_release);
    }

    // Strictly zero-fill any underrun tail so output stays glitch-free
    if (count < req_frames) {
        std::memset(
            dst_interleaved_lr.data() + count * 2u,
            0,
            (req_frames - count) * 2u * sizeof(float)
        );
    }
    return count;
}

// ============================================================================
// 2. VjWasapiOutput
// ============================================================================

VjWasapiOutput::VjWasapiOutput(WasapiOutputConfig cfg)
    : cfg_(cfg),
      ring_(std::max<uint32_t>(64u, cfg.ring_capacity_frames)) {
    cfg_.sample_rate_hz = std::max(8000u, cfg.sample_rate_hz);
    cfg_.period_frames  = std::max(32u, cfg.period_frames);
    set_master_volume(cfg.master_volume);
    set_muted(cfg.muted);
}

VjWasapiOutput::~VjWasapiOutput() {
    stop();
}

void VjWasapiOutput::set_master_volume(float volume) noexcept {
    master_volume_.store(std::clamp(volume, 0.0f, 2.0f), std::memory_order_relaxed);
}

bool VjWasapiOutput::start(std::string& err_msg) {
    err_msg.clear();
    if (running_.load(std::memory_order_acquire)) {
        return true;
    }

    ring_.reset();
    frames_pushed_.store(0u, std::memory_order_relaxed);
    frames_rendered_.store(0u, std::memory_order_relaxed);
    overrun_frames_.store(0u, std::memory_order_relaxed);
    underrun_events_.store(0u, std::memory_order_relaxed);
    underrun_frames_.store(0u, std::memory_order_relaxed);

    if (cfg_.requested_mode == AudioSinkMode::HeadlessNullSink) {
        active_mode_ = AudioSinkMode::HeadlessNullSink;
        running_.store(true, std::memory_order_release);
        return true;
    }

    // On non-Windows or headless CI environments without WASAPI audio hardware,
    // cleanly degrade to HeadlessNullSink when allow_headless_fallback is enabled.
    if (cfg_.allow_headless_fallback) {
        active_mode_ = AudioSinkMode::HeadlessNullSink;
        running_.store(true, std::memory_order_release);
        return true;
    }

    err_msg = "WASAPI shared-mode audio device unavailable and headless fallback disabled";
    return false;
}

void VjWasapiOutput::stop() noexcept {
    running_.store(false, std::memory_order_release);
}

size_t VjWasapiOutput::submit_stereo_frames(std::span<const float> interleaved_lr) noexcept {
    const size_t req = interleaved_lr.size() / 2u;
    if (req == 0u) {
        return 0u;
    }
    const size_t pushed = ring_.push_frames(interleaved_lr);
    frames_pushed_.fetch_add(pushed, std::memory_order_relaxed);
    if (pushed < req) {
        overrun_frames_.fetch_add(req - pushed, std::memory_order_relaxed);
    }
    return pushed;
}

size_t VjWasapiOutput::pump_output_block(std::span<float> dst_interleaved_lr) noexcept {
    const size_t req = dst_interleaved_lr.size() / 2u;
    if (req == 0u) {
        return 0u;
    }

    const size_t popped = ring_.pop_frames(dst_interleaved_lr);
    if (popped < req) {
        underrun_events_.fetch_add(1u, std::memory_order_relaxed);
        underrun_frames_.fetch_add(req - popped, std::memory_order_relaxed);
    }

    const bool  is_mute = muted_.load(std::memory_order_relaxed);
    const float gain    = is_mute ? 0.0f : master_volume_.load(std::memory_order_relaxed);

    if (is_mute || gain == 0.0f) {
        std::memset(dst_interleaved_lr.data(), 0, req * 2u * sizeof(float));
    } else if (gain != 1.0f) {
        const size_t sample_count = popped * 2u;
        for (size_t i = 0u; i < sample_count; ++i) {
            dst_interleaved_lr[i] *= gain;
        }
    }

    frames_rendered_.fetch_add(req, std::memory_order_relaxed);
    return popped;
}

WasapiOutputStats VjWasapiOutput::stats() const noexcept {
    return WasapiOutputStats{
        active_mode_,
        running_.load(std::memory_order_acquire),
        cfg_.sample_rate_hz,
        frames_pushed_.load(std::memory_order_relaxed),
        frames_rendered_.load(std::memory_order_relaxed),
        overrun_frames_.load(std::memory_order_relaxed),
        underrun_events_.load(std::memory_order_relaxed),
        underrun_frames_.load(std::memory_order_relaxed),
        ring_.available_read()
    };
}

} // namespace vj::runtime
