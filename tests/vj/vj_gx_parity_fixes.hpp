#pragma once

// ============================================================================
// Viewtiful Joe Revival (GVFJ08 Rev 0) — Dual-Backend (D3D11 / Vulkan 1.3)
// Parity Fixes & Pure C++20 Math/GX Reference Helpers (Zero GPU Dependencies)
//
// Clean under g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror and MSVC /W4.
// ============================================================================

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace vj::gfx_parity {

// ----------------------------------------------------------------------------
// 1. Flipper XF TexMtx Transform (Fixes vj_gx_fifo.cpp double m[2]+m[3])
//    - GX_TG_MTX2x4 (is_stq == false): for standard Dolphin 2x4 Mtx
//      (PSMTXScale/Trans/RotZ), col 3 (m[3], m[7]) is translation and col 2
//      (m[2], m[6]) is Z (0 for 2D).
//    - For GX_TG_MTX3x4 (is_stq == true): homogeneous divide by q.
// ----------------------------------------------------------------------------
struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

[[nodiscard]] inline Vec2 transform_gx_texcoord_2x4(
    const float m[8], float u, float v) noexcept {
    return Vec2{
        m[0] * u + m[1] * v + m[3],
        m[4] * u + m[5] * v + m[7]
    };
}

[[nodiscard]] inline Vec2 transform_gx_texcoord_3x4_stq(
    const float m[12], float u, float v, float z = 1.0f) noexcept {
    const float nu = m[0] * u + m[1] * v + m[2] * z + m[3];
    const float nv = m[4] * u + m[5] * v + m[6] * z + m[7];
    const float nq = m[8] * u + m[9] * v + m[10] * z + m[11];
    if (std::fabs(nq) > 1e-6f) {
        return Vec2{nu / nq, nv / nq};
    }
    return Vec2{nu, nv};
}

// ----------------------------------------------------------------------------
// 2. True Widescreen 3D Perspective & Symmetric 512x448 2D Ortho Math
//    Fixes 512x448 vertical font squash and keeps VFX film bars edge-to-edge.
// ----------------------------------------------------------------------------
struct OrthoRect {
    float left   = 0.0f;
    float right  = 512.0f;
    float top    = 0.0f;
    float bottom = 448.0f;
};

// Computes symmetric centered horizontal expansion of a 512x448 4:3-PAR frame
// for target_aspect (e.g. 16/9 or 21/9), preserving exact 4:3 CRT glyph PAR.
[[nodiscard]] constexpr OrthoRect compute_symmetric_512x448_ortho(float target_aspect) noexcept {
    constexpr float kBaseW = 512.0f;
    constexpr float kBaseH = 448.0f;
    constexpr float kBase43 = 4.0f / 3.0f;
    if (target_aspect <= kBase43 + 0.001f) {
        return OrthoRect{0.0f, kBaseW, 0.0f, kBaseH};
    }
    const float span_w = kBaseW * (target_aspect / kBase43);
    const float pad_x  = (span_w - kBaseW) * 0.5f;
    return OrthoRect{-pad_x, kBaseW + pad_x, 0.0f, kBaseH};
}

// Builds a Flipper-compatible projection matrix from OrthoRect.
inline void build_ortho_matrix(float out[4][4], const OrthoRect& r, float near_z = 0.0f, float far_z = -100.0f) noexcept {
    std::memset(out, 0, sizeof(float) * 16u);
    const float w = (r.right - r.left);
    const float h = (r.bottom - r.top);
    const float dz = (far_z - near_z);
    out[0][0] =  2.0f / w;
    out[0][3] = -(r.right + r.left) / w;
    out[1][1] = -2.0f / h;
    out[1][3] =  (r.bottom + r.top) / h;
    out[2][2] = (std::fabs(dz) > 1e-6f) ? (-1.0f / dz) : 0.0f;
    out[2][3] = (std::fabs(dz) > 1e-6f) ? (near_z / dz) : 0.0f;
    out[3][3] =  1.0f;
}

// Builds a Flipper/GameCube right-handed 3D perspective matrix from vertical FOV (degrees).
inline void build_perspective_fov_y_matrix(
    float out[4][4], float fov_y_deg, float aspect, float near_z, float far_z) noexcept {
    std::memset(out, 0, sizeof(float) * 16u);
    constexpr float kPi = 3.14159265358979323846f;
    const float half_rad = (fov_y_deg * 0.5f) * (kPi / 180.0f);
    const float f = 1.0f / std::tan(half_rad);
    const float dz = far_z - near_z;
    out[0][0] = f / aspect;
    out[1][1] = f;
    out[2][2] = -near_z / dz;
    out[2][3] = -(far_z * near_z) / dz;
    out[3][2] = -1.0f;
}

// Widens a 4:3 Flipper perspective matrix horizontally (keeping vertical FOV
// constant so cel-shading inverted-hull outlines stay aligned with 3D meshes).
inline void widen_perspective_horizontal(float proj[4][4], float target_aspect, float native_aspect = 4.0f / 3.0f) noexcept {
    if (target_aspect > native_aspect + 0.001f) {
        proj[0][0] *= (native_aspect / target_aspect);
    }
}

// ----------------------------------------------------------------------------
// 3. Vulkan vs D3D11 Parity: Viewport Depth Range, Winding & Clip-Safe Scissor
// ----------------------------------------------------------------------------
struct HostViewport {
    float x         = 0.0f;
    float y         = 0.0f;
    float width     = 0.0f;
    float height    = 0.0f;
    float min_depth = 0.0f;
    float max_depth = 1.0f;
};

struct HostScissor {
    int32_t  x = 0;
    int32_t  y = 0;
    uint32_t w = 0;
    uint32_t h = 0;
};

// Fixes PARITY-01 (depth range propagation across D3D11 & Vulkan)
[[nodiscard]] inline HostViewport make_vulkan_flipped_viewport(
    float vx, float vy, float vw, float vh, float batch_min_z, float batch_max_z) noexcept {
    float min_d = std::clamp(batch_min_z, 0.0f, 1.0f);
    float max_d = std::clamp(batch_max_z, min_d, 1.0f);
    if (max_d <= min_d) {
        min_d = 0.0f;
        max_d = 1.0f;
    }
    return HostViewport{vx, vy + vh, vw, -vh, min_d, max_d};
}

// Legacy helper retained for compatibility; live hardware capture (m1d_f11.bmp)
// locked GVFJ08 Vulkan to VK_FRONT_FACE_COUNTER_CLOCKWISE (see PARITY-02).
[[nodiscard]] constexpr bool vulkan_front_face_is_cw_for_neg_viewport(bool neg_viewport_height) noexcept {
    return neg_viewport_height;
}

[[nodiscard]] constexpr bool vulkan_gvfj08_live_ccw_front_face_locked() noexcept {
    return true;
}

// Fixes PARITY-06: Clip-safe Scissor clamping identical across D3D11 and Vulkan
// (avoids shifting negative sc_x/sc_y and avoids std::clamp UB when sc_x == efb_w).
[[nodiscard]] inline HostScissor compute_parity_scissor(
    float eb_x, float eb_y, float sx, float sy,
    int32_t raw_x, int32_t raw_y, uint32_t raw_w, uint32_t raw_h,
    int32_t src_x, int32_t src_y, uint32_t efb_w, uint32_t efb_h) noexcept {
    const float fx0 = eb_x + static_cast<float>(raw_x - src_x) * sx;
    const float fy0 = eb_y + static_cast<float>(raw_y - src_y) * sy;
    const float fx1 = eb_x + static_cast<float>(raw_x - src_x + static_cast<int32_t>(raw_w)) * sx + 0.5f;
    const float fy1 = eb_y + static_cast<float>(raw_y - src_y + static_cast<int32_t>(raw_h)) * sy + 0.5f;

    const int32_t x0 = static_cast<int32_t>(std::clamp(fx0, 0.0f, static_cast<float>(efb_w)));
    const int32_t y0 = static_cast<int32_t>(std::clamp(fy0, 0.0f, static_cast<float>(efb_h)));
    const int32_t x1 = static_cast<int32_t>(std::clamp(fx1, static_cast<float>(x0), static_cast<float>(efb_w)));
    const int32_t y1 = static_cast<int32_t>(std::clamp(fy1, static_cast<float>(y0), static_cast<float>(efb_h)));
    return HostScissor{x0, y0, static_cast<uint32_t>(x1 - x0), static_cast<uint32_t>(y1 - y0)};
}

// ----------------------------------------------------------------------------
// 4. Flipper CMODE0 Write Mask, ZMODE Compare, AlphaCompare (BP 0xF3) & TEV/Konst
//    Fixes PARITY-03, PARITY-05, PARITY-08, PARITY-09
// ----------------------------------------------------------------------------
enum class GxCompare : uint8_t {
    Never = 0, Less = 1, Equal = 2, LEqual = 3,
    Greater = 4, NEqual = 5, GEqual = 6, Always = 7
};

enum class GxAlphaOp : uint8_t {
    And = 0, Or = 1, Xor = 2, Xnor = 3
};

[[nodiscard]] constexpr uint8_t compute_cmode0_write_mask(bool color_update, bool alpha_update) noexcept {
    return static_cast<uint8_t>((color_update ? 0x07u : 0x00u) | (alpha_update ? 0x08u : 0x00u));
}

[[nodiscard]] constexpr uint32_t gx_zfunc_to_d3d11_cmp(GxCompare cmp) noexcept {
    return 1u + static_cast<uint32_t>(cmp); // D3D11_COMPARISON_NEVER(1)..ALWAYS(8)
}

[[nodiscard]] constexpr uint32_t gx_zfunc_to_vk_cmp(GxCompare cmp) noexcept {
    return static_cast<uint32_t>(cmp); // VK_COMPARE_OP_NEVER(0)..ALWAYS(7)
}

[[nodiscard]] constexpr bool eval_gx_zmode_compare(float src_z, GxCompare cmp, float dst_z) noexcept {
    switch (cmp) {
        case GxCompare::Never:   return false;
        case GxCompare::Less:    return src_z < dst_z;
        case GxCompare::Equal:   return src_z == dst_z;
        case GxCompare::LEqual:  return src_z <= dst_z;
        case GxCompare::Greater: return src_z > dst_z;
        case GxCompare::NEqual:  return src_z != dst_z;
        case GxCompare::GEqual:  return src_z >= dst_z;
        case GxCompare::Always:  return true;
    }
    return true;
}

[[nodiscard]] constexpr bool eval_gx_compare(uint8_t val, GxCompare cmp, uint8_t ref) noexcept {
    switch (cmp) {
        case GxCompare::Never:   return false;
        case GxCompare::Less:    return val < ref;
        case GxCompare::Equal:   return val == ref;
        case GxCompare::LEqual:  return val <= ref;
        case GxCompare::Greater: return val > ref;
        case GxCompare::NEqual:  return val != ref;
        case GxCompare::GEqual:  return val >= ref;
        case GxCompare::Always:  return true;
    }
    return true;
}

[[nodiscard]] constexpr bool eval_gx_alpha_compare(
    uint8_t alpha, GxCompare comp0, uint8_t ref0, GxAlphaOp op, GxCompare comp1, uint8_t ref1) noexcept {
    const bool r0 = eval_gx_compare(alpha, comp0, ref0);
    const bool r1 = eval_gx_compare(alpha, comp1, ref1);
    switch (op) {
        case GxAlphaOp::And:  return r0 && r1;
        case GxAlphaOp::Or:   return r0 || r1;
        case GxAlphaOp::Xor:  return r0 != r1;
        case GxAlphaOp::Xnor: return r0 == r1;
    }
    return true;
}

[[nodiscard]] constexpr uint32_t pack_bp_f3_alpha_compare(
    GxCompare comp0, uint8_t ref0, GxAlphaOp op, GxCompare comp1, uint8_t ref1) noexcept {
    return 0x80000000u |
           static_cast<uint32_t>(ref0) |
           (static_cast<uint32_t>(ref1) << 8u) |
           ((static_cast<uint32_t>(comp0) & 7u) << 16u) |
           ((static_cast<uint32_t>(comp1) & 7u) << 19u) |
           ((static_cast<uint32_t>(op) & 3u) << 22u);
}

// Flipper TEV stage formula: clamp(d +/- lerp(a, b, c) + bias) * scale
struct Vec4 {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
};

[[nodiscard]] inline Vec4 eval_tev_stage_rgb(
    const Vec4& a, const Vec4& b, const Vec4& c, const Vec4& d,
    bool subtract, float bias, float scale, bool clamp_01) noexcept {
    auto calc = [&](float av, float bv, float cv, float dv) -> float {
        const float term = av * (1.0f - cv) + bv * cv;
        float out = (dv + (subtract ? -term : term) + bias) * scale;
        if (clamp_01) out = std::clamp(out, 0.0f, 1.0f);
        return out;
    };
    return Vec4{
        calc(a.r, b.r, c.r, d.r),
        calc(a.g, b.g, c.g, d.g),
        calc(a.b, b.b, c.b, d.b),
        d.a
    };
}

// Reference evaluator for TEV Konst modes 8 & 9 matching both HLSL kGxTevHlsl and GLSL 450
[[nodiscard]] inline Vec4 eval_tev_konst_mode(
    uint32_t tev_mode, const Vec4& tex, const Vec4& vcolor, const Vec4& konst, float tev_scale = 1.0f) noexcept {
    Vec4 out{};
    if (tev_mode == 8u) {
        out = Vec4{tex.r * konst.r, tex.g * konst.g, tex.b * konst.b, tex.a * konst.a};
    } else if (tev_mode == 9u) {
        out = Vec4{
            vcolor.r + (konst.r - vcolor.r) * tex.r,
            vcolor.g + (konst.g - vcolor.g) * tex.g,
            vcolor.b + (konst.b - vcolor.b) * tex.b,
            vcolor.a * konst.a
        };
    } else {
        out = Vec4{tex.r * vcolor.r, tex.g * vcolor.g, tex.b * vcolor.b, tex.a * vcolor.a};
    }
    out.r *= tev_scale;
    out.g *= tev_scale;
    out.b *= tev_scale;
    return out;
}

// ----------------------------------------------------------------------------
// 5. Bounds-Safe BT.601 Studio-Swing YUY2 -> RGBA8 XFB Converter
//    Fixes PARITY-07 (odd-width write-past-end guard)
// ----------------------------------------------------------------------------
[[nodiscard]] inline bool convert_yuy2_be_to_rgba8_safe(
    const uint8_t* yuy2_be, size_t src_len,
    uint32_t width, uint32_t height,
    std::vector<uint8_t>& out_rgba8, uint32_t src_stride = 0u) {
    if (!yuy2_be || width == 0u || height == 0u) return false;
    const uint32_t min_stride = ((width + 1u) & ~1u) * 2u;
    const uint32_t stride = (src_stride >= min_stride) ? src_stride : min_stride;
    if (src_len < static_cast<size_t>(stride) * static_cast<size_t>(height)) return false;

    out_rgba8.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    auto clamp_u8 = [](int v) -> uint8_t {
        return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
    };

    for (uint32_t y = 0u; y < height; ++y) {
        const uint8_t* srow = yuy2_be + static_cast<size_t>(y) * stride;
        uint8_t* drow = out_rgba8.data() + static_cast<size_t>(y) * width * 4u;
        for (uint32_t x = 0u; x < width; x += 2u) {
            const uint8_t* pair = srow + static_cast<size_t>(x) * 2u;
            const int y0 = static_cast<int>(pair[0]) - 16;
            const int u  = static_cast<int>(pair[1]) - 128;
            const int y1 = static_cast<int>(pair[2]) - 16;
            const int v  = static_cast<int>(pair[3]) - 128;

            const int r_off = 409 * v + 128;
            const int g_off = -100 * u - 208 * v + 128;
            const int b_off = 516 * u + 128;

            const int c0 = 298 * y0;
            drow[x * 4u + 0u] = clamp_u8((c0 + r_off) >> 8);
            drow[x * 4u + 1u] = clamp_u8((c0 + g_off) >> 8);
            drow[x * 4u + 2u] = clamp_u8((c0 + b_off) >> 8);
            drow[x * 4u + 3u] = 255u;

            if (x + 1u < width) {
                const int c1 = 298 * y1;
                drow[(x + 1u) * 4u + 0u] = clamp_u8((c1 + r_off) >> 8);
                drow[(x + 1u) * 4u + 1u] = clamp_u8((c1 + g_off) >> 8);
                drow[(x + 1u) * 4u + 2u] = clamp_u8((c1 + b_off) >> 8);
                drow[(x + 1u) * 4u + 3u] = 255u;
            }
        }
    }
    return true;
}

} // namespace vj::gfx_parity
