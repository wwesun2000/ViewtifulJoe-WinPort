#include "vj_recomp_v11_hot_hvqm4_yuv.hpp"

#include <algorithm>
#include <cmath>

namespace vj {
namespace {

constexpr int32_t kShift = 16;
constexpr int32_t kHalf = 1 << (kShift - 1);

[[nodiscard]] inline uint8_t clamp_u8(int32_t v) noexcept {
    if (v < 0) {
        return 0u;
    }
    if (v > 255) {
        return 255u;
    }
    return static_cast<uint8_t>(v);
}

// Precomputed 12-bit fixed-point cosine table for separable 8-point IDCT:
// C[u][x] = round(alpha(u) * cos((2x+1)*u*pi/16) * 4096) where alpha(0)=1/sqrt(2), alpha(u>0)=1
struct VjV11IdctCosTable {
    int32_t c[8][8]{};
    VjV11IdctCosTable() noexcept {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kInvSqrt2 = 0.70710678118654752440;
        for (int u = 0; u < 8; ++u) {
            const double alpha = (u == 0) ? kInvSqrt2 : 1.0;
            for (int x = 0; x < 8; ++x) {
                const double val = alpha * 0.5 * std::cos((static_cast<double>(2 * x + 1) * static_cast<double>(u) * kPi) / 16.0);
                c[u][x] = static_cast<int32_t>(std::llround(val * 4096.0));
            }
        }
    }
};

const VjV11IdctCosTable& idct_table() noexcept {
    static const VjV11IdctCosTable kTable{};
    return kTable;
}

} // namespace

VjV11Hvqm4FramePacer::VjV11Hvqm4FramePacer(double movie_fps) noexcept
    : frame_period_ms_(movie_fps > 1.0 ? (1000.0 / movie_fps) : 33.3667) {}

void VjV11Hvqm4FramePacer::reset() noexcept {
    accum_ms_ = 0.0;
    last_presented_vi_field_ = UINT64_MAX;
    presented_frames_ = 0ull;
}

VjV11Hvqm4PacingDecision VjV11Hvqm4FramePacer::step_vi_field(uint64_t vi_field_index, double elapsed_ms) noexcept {
    VjV11Hvqm4PacingDecision d{};
    if (elapsed_ms > 0.0) {
        accum_ms_ += elapsed_ms;
    }
    if (vi_field_index == last_presented_vi_field_) {
        // Strict single-Present deduplication within the same VI field
        return d;
    }
    if (accum_ms_ >= frame_period_ms_) {
        uint32_t steps = 0u;
        while (accum_ms_ >= frame_period_ms_ && steps < 4u) {
            accum_ms_ -= frame_period_ms_;
            ++steps;
        }
        d.should_decode_next_frame = true;
        d.should_present_now = true;
        d.frames_to_skip = (steps > 1u) ? (steps - 1u) : 0u;
        last_presented_vi_field_ = vi_field_index;
        ++presented_frames_;
    }
    return d;
}

VjV11HotHvqm4Yuv::VjV11HotHvqm4Yuv() noexcept {
    // BT.601 studio-swing fixed-point (Q16) tables:
    // R = 1.164383*(Y-16) + 1.596027*(V-128)
    // G = 1.164383*(Y-16) - 0.391762*(U-128) - 0.812968*(V-128)
    // B = 1.164383*(Y-16) + 2.017232*(U-128)
    for (int32_t i = 0; i < 256; ++i) {
        const int32_t y_adj = std::max(0, i - 16);
        const int32_t c_adj = i - 128;
        y_tab_[static_cast<size_t>(i)] = 76309 * y_adj + kHalf;
        cr_r_tab_[static_cast<size_t>(i)] = 104597 * c_adj;
        cb_g_tab_[static_cast<size_t>(i)] = -25675 * c_adj;
        cr_g_tab_[static_cast<size_t>(i)] = -53279 * c_adj;
        cb_b_tab_[static_cast<size_t>(i)] = 132201 * c_adj;
    }
}

void VjV11HotHvqm4Yuv::idct_8x8_block(const int16_t coeffs[64], uint8_t out_pixels[64]) noexcept {
    const auto& tab = idct_table();
    int32_t tmp[64]{};

    // Pass 1: 1D row IDCT
    for (int y = 0; y < 8; ++y) {
        const int16_t* row = coeffs + y * 8;
        // Fast DC-only shortcut
        if (row[1] == 0 && row[2] == 0 && row[3] == 0 && row[4] == 0 && row[5] == 0 && row[6] == 0 && row[7] == 0) {
            const int32_t dc = static_cast<int32_t>(row[0]) * tab.c[0][0];
            for (int x = 0; x < 8; ++x) {
                tmp[y * 8 + x] = dc;
            }
            continue;
        }
        for (int x = 0; x < 8; ++x) {
            int32_t sum = 0;
            for (int u = 0; u < 8; ++u) {
                sum += static_cast<int32_t>(row[u]) * tab.c[u][x];
            }
            tmp[y * 8 + x] = sum;
        }
    }

    // Pass 2: 1D column IDCT + +128 level shift + clamp [0, 255]
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            int64_t sum = 0;
            for (int v = 0; v < 8; ++v) {
                sum += static_cast<int64_t>(tmp[v * 8 + x]) * static_cast<int64_t>(tab.c[v][y]);
            }
            const int32_t val = static_cast<int32_t>((sum + (1LL << 23)) >> 24) + 128;
            out_pixels[y * 8 + x] = clamp_u8(val);
        }
    }
}

bool VjV11HotHvqm4Yuv::convert_yuv420_to_rgba8(
    const uint8_t* y_plane, uint32_t y_stride,
    const uint8_t* u_plane, uint32_t u_stride,
    const uint8_t* v_plane, uint32_t v_stride,
    uint32_t width, uint32_t height,
    uint8_t* rgba_out, uint32_t rgba_stride_bytes) const noexcept {
    if (y_plane == nullptr || u_plane == nullptr || v_plane == nullptr || rgba_out == nullptr) {
        return false;
    }
    if (width == 0u || height == 0u || y_stride < width || rgba_stride_bytes < (width * 4u)) {
        return false;
    }
    const uint32_t cw = (width + 1u) >> 1u;
    if (u_stride < cw || v_stride < cw) {
        return false;
    }

    for (uint32_t y = 0u; y < height; y += 2u) {
        const uint32_t cy = y >> 1u;
        const uint8_t* y_row0 = y_plane + static_cast<size_t>(y) * y_stride;
        const uint8_t* y_row1 = (y + 1u < height) ? (y_plane + static_cast<size_t>(y + 1u) * y_stride) : nullptr;
        const uint8_t* u_row = u_plane + static_cast<size_t>(cy) * u_stride;
        const uint8_t* v_row = v_plane + static_cast<size_t>(cy) * v_stride;
        uint8_t* dst0 = rgba_out + static_cast<size_t>(y) * rgba_stride_bytes;
        uint8_t* dst1 = (y_row1 != nullptr) ? (rgba_out + static_cast<size_t>(y + 1u) * rgba_stride_bytes) : nullptr;

        for (uint32_t x = 0u; x < width; x += 2u) {
            const uint32_t cx = x >> 1u;
            const uint8_t u = u_row[cx];
            const uint8_t v = v_row[cx];
            const int32_t r_add = cr_r_tab_[v];
            const int32_t g_add = cb_g_tab_[u] + cr_g_tab_[v];
            const int32_t b_add = cb_b_tab_[u];

            const uint32_t x1_valid = (x + 1u < width) ? 1u : 0u;
            // (x, y)
            {
                const int32_t yv = y_tab_[y_row0[x]];
                uint8_t* p = dst0 + static_cast<size_t>(x) * 4u;
                p[0] = clamp_u8((yv + r_add) >> kShift);
                p[1] = clamp_u8((yv + g_add) >> kShift);
                p[2] = clamp_u8((yv + b_add) >> kShift);
                p[3] = 255u;
            }
            if (x1_valid != 0u) {
                const int32_t yv = y_tab_[y_row0[x + 1u]];
                uint8_t* p = dst0 + static_cast<size_t>(x + 1u) * 4u;
                p[0] = clamp_u8((yv + r_add) >> kShift);
                p[1] = clamp_u8((yv + g_add) >> kShift);
                p[2] = clamp_u8((yv + b_add) >> kShift);
                p[3] = 255u;
            }
            if (y_row1 != nullptr) {
                const int32_t yv0 = y_tab_[y_row1[x]];
                uint8_t* p0 = dst1 + static_cast<size_t>(x) * 4u;
                p0[0] = clamp_u8((yv0 + r_add) >> kShift);
                p0[1] = clamp_u8((yv0 + g_add) >> kShift);
                p0[2] = clamp_u8((yv0 + b_add) >> kShift);
                p0[3] = 255u;
                if (x1_valid != 0u) {
                    const int32_t yv1 = y_tab_[y_row1[x + 1u]];
                    uint8_t* p1 = dst1 + static_cast<size_t>(x + 1u) * 4u;
                    p1[0] = clamp_u8((yv1 + r_add) >> kShift);
                    p1[1] = clamp_u8((yv1 + g_add) >> kShift);
                    p1[2] = clamp_u8((yv1 + b_add) >> kShift);
                    p1[3] = 255u;
                }
            }
        }
    }
    return true;
}

bool VjV11HotHvqm4Yuv::convert_yuv422_to_rgba8(
    const uint8_t* y_plane, uint32_t y_stride,
    const uint8_t* u_plane, uint32_t u_stride,
    const uint8_t* v_plane, uint32_t v_stride,
    uint32_t width, uint32_t height,
    uint8_t* rgba_out, uint32_t rgba_stride_bytes) const noexcept {
    if (y_plane == nullptr || u_plane == nullptr || v_plane == nullptr || rgba_out == nullptr) {
        return false;
    }
    if (width == 0u || height == 0u || y_stride < width || rgba_stride_bytes < (width * 4u)) {
        return false;
    }
    const uint32_t cw = (width + 1u) >> 1u;
    if (u_stride < cw || v_stride < cw) {
        return false;
    }

    for (uint32_t y = 0u; y < height; ++y) {
        const uint8_t* y_row = y_plane + static_cast<size_t>(y) * y_stride;
        const uint8_t* u_row = u_plane + static_cast<size_t>(y) * u_stride;
        const uint8_t* v_row = v_plane + static_cast<size_t>(y) * v_stride;
        uint8_t* dst = rgba_out + static_cast<size_t>(y) * rgba_stride_bytes;
        for (uint32_t x = 0u; x < width; x += 2u) {
            const uint32_t cx = x >> 1u;
            const uint8_t u = u_row[cx];
            const uint8_t v = v_row[cx];
            const int32_t r_add = cr_r_tab_[v];
            const int32_t g_add = cb_g_tab_[u] + cr_g_tab_[v];
            const int32_t b_add = cb_b_tab_[u];

            const int32_t yv0 = y_tab_[y_row[x]];
            uint8_t* p0 = dst + static_cast<size_t>(x) * 4u;
            p0[0] = clamp_u8((yv0 + r_add) >> kShift);
            p0[1] = clamp_u8((yv0 + g_add) >> kShift);
            p0[2] = clamp_u8((yv0 + b_add) >> kShift);
            p0[3] = 255u;

            if (x + 1u < width) {
                const int32_t yv1 = y_tab_[y_row[x + 1u]];
                uint8_t* p1 = dst + static_cast<size_t>(x + 1u) * 4u;
                p1[0] = clamp_u8((yv1 + r_add) >> kShift);
                p1[1] = clamp_u8((yv1 + g_add) >> kShift);
                p1[2] = clamp_u8((yv1 + b_add) >> kShift);
                p1[3] = 255u;
            }
        }
    }
    return true;
}

} // namespace vj
