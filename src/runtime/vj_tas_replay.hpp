#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vj::runtime {

inline constexpr uint16_t kVjRecFormatVersion = 1u;

struct TasPadFrame {
    uint16_t buttons   = 0u;
    uint8_t  l_trigger = 0u;
    uint8_t  r_trigger = 0u;
    int8_t   stick_x   = 0;
    int8_t   stick_y   = 0;
    int8_t   c_x       = 0;
    int8_t   c_y       = 0;

    bool operator==(const TasPadFrame&) const noexcept = default;
};

struct TasRleRun {
    uint32_t    repeat_count = 0u; // Must be >= 1
    TasPadFrame input{};

    bool operator==(const TasRleRun&) const noexcept = default;
};

struct TasMovieMetadata {
    std::string game_id          = "GVFJ08";
    uint32_t    video_hz_millihz = 59940u; // 59.940 Hz NTSC / 50.000 Hz PAL50
    uint32_t    seed             = 0u;
    std::string description{};
};

struct TasMovie {
    TasMovieMetadata       meta{};
    std::vector<TasRleRun> runs{};
    uint32_t               total_frames = 0u;
};

struct TasCodecReport {
    bool        ok      = false;
    uint32_t    crc32   = 0u;
    std::string message{};
};

// IEEE 802.3 CRC32 helper
[[nodiscard]] uint32_t compute_tas_crc32(std::span<const uint8_t> data) noexcept;

// Binary .vjrec RLE serialization & strict validation
[[nodiscard]] std::vector<uint8_t> serialize_vjrec(const TasMovie& movie);
[[nodiscard]] TasCodecReport deserialize_vjrec(std::span<const uint8_t> raw_bytes, TasMovie& out_movie);

// Human-readable text script export & import
[[nodiscard]] std::string export_vjrec_text(const TasMovie& movie);
[[nodiscard]] TasCodecReport import_vjrec_text(std::string_view text, TasMovie& out_movie);

// Deterministic RLE frame recorder
class VjTasRecorder {
public:
    VjTasRecorder() = default;

    void begin(const TasMovieMetadata& meta);
    void record_frame(const TasPadFrame& input);
    void record_frames(const TasPadFrame& input, uint32_t count);

    [[nodiscard]] uint32_t total_frames() const noexcept { return movie_.total_frames; }
    [[nodiscard]] size_t run_count() const noexcept { return movie_.runs.size(); }
    [[nodiscard]] const TasMovie& movie() const noexcept { return movie_; }

private:
    TasMovie movie_{};
};

// Frame-exact deterministic playback stream with O(log R) seek-to-frame
class VjTasPlayer {
public:
    VjTasPlayer() = default;

    bool load_movie(const TasMovie& movie);
    void reset() noexcept;

    // Seeks playback cursor to exact 0-based frame_index (allows frame_index == total_frames for EOF).
    bool seek(uint32_t frame_index) noexcept;

    // Reads current frame and advances cursor by 1; returns false at EOF.
    bool next_frame(TasPadFrame& out_input, uint32_t& out_frame_index) noexcept;

    // Random-access read without mutating playback cursor.
    [[nodiscard]] bool peek_frame(uint32_t frame_index, TasPadFrame& out_input) const noexcept;

    [[nodiscard]] uint32_t current_frame() const noexcept { return current_frame_; }
    [[nodiscard]] uint32_t total_frames() const noexcept { return movie_.total_frames; }
    [[nodiscard]] bool is_finished() const noexcept { return current_frame_ >= movie_.total_frames; }

private:
    bool locate_frame(uint32_t frame_index, size_t& out_run_idx, uint32_t& out_offset_in_run) const noexcept;

    TasMovie              movie_{};
    std::vector<uint32_t> run_end_frames_{}; // Exclusive prefix sums for binary search
    uint32_t              current_frame_ = 0u;
    size_t                current_run_   = 0u;
    uint32_t              offset_in_run_ = 0u;
};

} // namespace vj::runtime
