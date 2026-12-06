#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room HVQM4 YUV420 Planar Macroblock ->
// RGBA8 / GameCube YUY2 XFB Frame Converter & Strict 4:3 FMV Mask Hint
// Standalone C++20; uses distinct H4mYuv* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

enum class H4mYuvRange : uint8_t {
    Bt601Limited = 0u,
    Bt601Full = 1u
};

struct H4mYuvPlanarFrame {
    uint32_t width = 0u;
    uint32_t height = 0u;
    H4mYuvRange range = H4mYuvRange::Bt601Limited;
    std::span<const uint8_t> y_plane;
    std::span<const uint8_t> u_plane;
    std::span<const uint8_t> v_plane;
};

struct H4mYuvMaskHint {
    uint32_t viewport_x = 0u;
    uint32_t viewport_y = 0u;
    uint32_t viewport_w = 0u;
    uint32_t viewport_h = 0u;
    bool strict_4x3_pillarboxed = false;
    bool strict_4x3_letterboxed = false;
};

struct H4mYuvConvertResult {
    bool ok = false;
    uint32_t width = 0u;
    uint32_t height = 0u;
    uint32_t yuy2_stride_bytes = 0u;
    H4mYuvMaskHint fmv_mask{};
};

class VjH4mYuvPlanarDecoder {
public:
    static void yuv_to_rgba8(
        uint8_t y,
        uint8_t u,
        uint8_t v,
        H4mYuvRange range,
        uint8_t out_rgba[4]
    ) noexcept;

    [[nodiscard]] static H4mYuvMaskHint compute_fmv_4x3_mask(
        uint32_t target_w,
        uint32_t target_h
    ) noexcept;

    [[nodiscard]] static H4mYuvConvertResult convert_to_rgba8(
        const H4mYuvPlanarFrame& frame,
        std::vector<uint8_t>& out_rgba8,
        uint32_t target_viewport_w = 1920u,
        uint32_t target_viewport_h = 1080u
    );

    [[nodiscard]] static H4mYuvConvertResult convert_to_yuy2_xfb(
        const H4mYuvPlanarFrame& frame,
        std::vector<uint8_t>& out_yuy2,
        uint32_t target_viewport_w = 1920u,
        uint32_t target_viewport_h = 1080u
    );

private:
    [[nodiscard]] static bool validate_planar_sizes(const H4mYuvPlanarFrame& frame) noexcept;
};

} // namespace vj::runtime
