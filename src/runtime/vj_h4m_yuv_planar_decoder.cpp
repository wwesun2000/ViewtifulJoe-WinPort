#include "runtime/vj_h4m_yuv_planar_decoder.hpp"

#include <algorithm>
#include <cmath>

namespace vj::runtime {

namespace {

[[nodiscard]] uint8_t clamp_u8(int32_t v) noexcept {
    return static_cast<uint8_t>(std::clamp<int32_t>(v, 0, 255));
}

} // namespace

void VjH4mYuvPlanarDecoder::yuv_to_rgba8(
    uint8_t y,
    uint8_t u,
    uint8_t v,
    H4mYuvRange range,
    uint8_t out_rgba[4]
) noexcept {
    const double d = static_cast<double>(u) - 128.0;
    const double e = static_cast<double>(v) - 128.0;
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;

    if (range == H4mYuvRange::Bt601Limited) {
        const double c = static_cast<double>(y) - 16.0;
        r = 1.16438356 * c + 1.59602678 * e;
        g = 1.16438356 * c - 0.39176229 * d - 0.81296765 * e;
        b = 1.16438356 * c + 2.01723214 * d;
    } else {
        const double c = static_cast<double>(y);
        r = c + 1.402000 * e;
        g = c - 0.344136 * d - 0.714136 * e;
        b = c + 1.772000 * d;
    }

    out_rgba[0] = clamp_u8(static_cast<int32_t>(std::lround(r)));
    out_rgba[1] = clamp_u8(static_cast<int32_t>(std::lround(g)));
    out_rgba[2] = clamp_u8(static_cast<int32_t>(std::lround(b)));
    out_rgba[3] = 255u;
}

H4mYuvMaskHint VjH4mYuvPlanarDecoder::compute_fmv_4x3_mask(
    uint32_t target_w,
    uint32_t target_h
) noexcept {
    H4mYuvMaskHint hint{};
    if (target_w == 0u || target_h == 0u) {
        return hint;
    }
    const uint64_t lhs = static_cast<uint64_t>(target_w) * 3ull;
    const uint64_t rhs = static_cast<uint64_t>(target_h) * 4ull;
    if (lhs > rhs) {
        // Wider than 4:3 -> pillarbox
        const uint32_t w43 = static_cast<uint32_t>((rhs) / 3ull);
        hint.viewport_w = w43;
        hint.viewport_h = target_h;
        hint.viewport_x = (target_w - w43) / 2u;
        hint.viewport_y = 0u;
        hint.strict_4x3_pillarboxed = true;
    } else if (lhs < rhs) {
        // Taller than 4:3 -> letterbox
        const uint32_t h43 = static_cast<uint32_t>((lhs) / 4ull);
        hint.viewport_w = target_w;
        hint.viewport_h = h43;
        hint.viewport_x = 0u;
        hint.viewport_y = (target_h - h43) / 2u;
        hint.strict_4x3_letterboxed = true;
    } else {
        hint.viewport_w = target_w;
        hint.viewport_h = target_h;
    }
    return hint;
}

bool VjH4mYuvPlanarDecoder::validate_planar_sizes(const H4mYuvPlanarFrame& frame) noexcept {
    if (frame.width == 0u || frame.height == 0u) {
        return false;
    }
    const size_t y_needed = static_cast<size_t>(frame.width) * frame.height;
    const size_t cw = (static_cast<size_t>(frame.width) + 1u) / 2u;
    const size_t ch = (static_cast<size_t>(frame.height) + 1u) / 2u;
    const size_t uv_needed = cw * ch;
    return frame.y_plane.size() >= y_needed &&
           frame.u_plane.size() >= uv_needed &&
           frame.v_plane.size() >= uv_needed;
}

H4mYuvConvertResult VjH4mYuvPlanarDecoder::convert_to_rgba8(
    const H4mYuvPlanarFrame& frame,
    std::vector<uint8_t>& out_rgba8,
    uint32_t target_viewport_w,
    uint32_t target_viewport_h
) {
    H4mYuvConvertResult res{};
    if (!validate_planar_sizes(frame)) {
        return res;
    }

    const size_t cw = (static_cast<size_t>(frame.width) + 1u) / 2u;
    out_rgba8.resize(static_cast<size_t>(frame.width) * frame.height * 4u);

    for (uint32_t y = 0u; y < frame.height; ++y) {
        const size_t y_row = static_cast<size_t>(y) * frame.width;
        const size_t c_row = static_cast<size_t>(y / 2u) * cw;
        for (uint32_t x = 0u; x < frame.width; ++x) {
            const uint8_t yy = frame.y_plane[y_row + x];
            const uint8_t uu = frame.u_plane[c_row + (x / 2u)];
            const uint8_t vv = frame.v_plane[c_row + (x / 2u)];
            const size_t dst_off = (y_row + x) * 4u;
            yuv_to_rgba8(yy, uu, vv, frame.range, out_rgba8.data() + dst_off);
        }
    }

    res.ok = true;
    res.width = frame.width;
    res.height = frame.height;
    res.fmv_mask = compute_fmv_4x3_mask(target_viewport_w, target_viewport_h);
    return res;
}

H4mYuvConvertResult VjH4mYuvPlanarDecoder::convert_to_yuy2_xfb(
    const H4mYuvPlanarFrame& frame,
    std::vector<uint8_t>& out_yuy2,
    uint32_t target_viewport_w,
    uint32_t target_viewport_h
) {
    H4mYuvConvertResult res{};
    if (!validate_planar_sizes(frame)) {
        return res;
    }

    const uint32_t even_w = (frame.width + 1u) & ~1u;
    const uint32_t stride = even_w * 2u; // 4 bytes per 2 pixels [Y0, U, Y1, V]
    const size_t cw = (static_cast<size_t>(frame.width) + 1u) / 2u;
    out_yuy2.resize(static_cast<size_t>(stride) * frame.height);

    for (uint32_t y = 0u; y < frame.height; ++y) {
        const size_t y_row = static_cast<size_t>(y) * frame.width;
        const size_t c_row = static_cast<size_t>(y / 2u) * cw;
        const size_t dst_row = static_cast<size_t>(y) * stride;
        for (uint32_t x = 0u; x < even_w; x += 2u) {
            const uint32_t x0 = x;
            const uint32_t x1 = (x + 1u < frame.width) ? (x + 1u) : (frame.width - 1u);
            const uint8_t y0 = frame.y_plane[y_row + x0];
            const uint8_t y1 = frame.y_plane[y_row + x1];
            const uint8_t u = frame.u_plane[c_row + (x0 / 2u)];
            const uint8_t v = frame.v_plane[c_row + (x0 / 2u)];
            const size_t d = dst_row + static_cast<size_t>(x) * 2u;
            out_yuy2[d + 0u] = y0;
            out_yuy2[d + 1u] = u;
            out_yuy2[d + 2u] = y1;
            out_yuy2[d + 3u] = v;
        }
    }

    res.ok = true;
    res.width = even_w;
    res.height = frame.height;
    res.yuy2_stride_bytes = stride;
    res.fmv_mask = compute_fmv_4x3_mask(target_viewport_w, target_viewport_h);
    return res;
}

} // namespace vj::runtime
