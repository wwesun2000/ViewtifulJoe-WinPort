#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vj {

// Fast Native x64 C++20 HVQM4 8x8 Integer IDCT & BT.601 YUV420/422 -> RGBA8 Pipeline (VjV11).
// Zero external dependencies, zero per-pixel float math, header-clean.

struct VjV11Hvqm4PacingDecision {
    bool should_decode_next_frame = false;
    bool should_present_now = false;
    uint32_t frames_to_skip = 0u;
};

class VjV11Hvqm4FramePacer {
public:
    explicit VjV11Hvqm4FramePacer(double movie_fps = 29.97) noexcept;

    void reset() noexcept;

    // Decides whether H4mPlayer should decode/present on this VI field without duplicate Present().
    [[nodiscard]] VjV11Hvqm4PacingDecision step_vi_field(uint64_t vi_field_index, double elapsed_ms) noexcept;

    [[nodiscard]] uint64_t presented_frames() const noexcept { return presented_frames_; }

private:
    double frame_period_ms_ = 33.3667;
    double accum_ms_ = 0.0;
    uint64_t last_presented_vi_field_ = UINT64_MAX;
    uint64_t presented_frames_ = 0ull;
};

class VjV11HotHvqm4Yuv {
public:
    VjV11HotHvqm4Yuv() noexcept;

    // Fast separable 8x8 integer 2D IDCT (Chen/LLM fixed-point) outputting clamped [0, 255].
    static void idct_8x8_block(const int16_t coeffs[64], uint8_t out_pixels[64]) noexcept;

    // Fast fixed-point BT.601 YUV420 planar -> RGBA8 (handles odd/non-multiple-of-8 dimensions).
    [[nodiscard]] bool convert_yuv420_to_rgba8(
        const uint8_t* y_plane, uint32_t y_stride,
        const uint8_t* u_plane, uint32_t u_stride,
        const uint8_t* v_plane, uint32_t v_stride,
        uint32_t width, uint32_t height,
        uint8_t* rgba_out, uint32_t rgba_stride_bytes) const noexcept;

    // Fast fixed-point BT.601 YUV422 planar -> RGBA8.
    [[nodiscard]] bool convert_yuv422_to_rgba8(
        const uint8_t* y_plane, uint32_t y_stride,
        const uint8_t* u_plane, uint32_t u_stride,
        const uint8_t* v_plane, uint32_t v_stride,
        uint32_t width, uint32_t height,
        uint8_t* rgba_out, uint32_t rgba_stride_bytes) const noexcept;

private:
    std::array<int32_t, 256> y_tab_{};
    std::array<int32_t, 256> cr_r_tab_{};
    std::array<int32_t, 256> cb_g_tab_{};
    std::array<int32_t, 256> cr_g_tab_{};
    std::array<int32_t, 256> cb_b_tab_{};
};

} // namespace vj
