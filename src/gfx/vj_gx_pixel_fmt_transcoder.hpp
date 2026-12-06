#pragma once

// ============================================================================
// Viewtiful Joe WinPort — GX Texture / EFB / XFB SIMD-Friendly Batch Pixel
// Format Transcoder
// Supports all 11 GameCube GX tiled formats (I4, I8, IA4, IA8, RGB565, RGB5A3,
// RGBA8, CMPR/DXT1, C4/C8/C14X2 + TLUT) plus XFB YUY2 -> RGBA8/BGRA8 and
// 4x4 / 8x8 tile swizzle/unswizzle helpers.
// Standalone C++20, zero Win32 header dependency.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "vj_gx_types.hpp"

namespace vj::gfx {

enum class GxOutputPixelOrder : uint8_t {
    Rgba8 = 0u,
    Bgra8 = 1u
};

enum class GxTlutPixelFmt : uint32_t {
    Ia8    = 0u,
    Rgb565 = 1u,
    Rgb5a3 = 2u
};

struct GxTileGeometry {
    uint32_t tile_w     = 4u;
    uint32_t tile_h     = 4u;
    uint32_t tile_bytes = 32u;
};

struct GxTranscodeJob {
    uint16_t                 width        = 0u;
    uint16_t                 height       = 0u;
    uint32_t                 gx_format    = vj::GX_TF_RGBA8;
    std::span<const uint8_t> src_bytes{};
    std::span<const uint8_t> tlut_bytes{};
    GxTlutPixelFmt           tlut_format  = GxTlutPixelFmt::Rgb565;
    GxOutputPixelOrder       output_order = GxOutputPixelOrder::Rgba8;
};

struct GxTranscodeBatchResult {
    bool                              all_ok             = false;
    std::size_t                       jobs_completed     = 0u;
    std::size_t                       total_pixels       = 0u;
    std::vector<std::vector<uint8_t>> decoded_surfaces{};
};

class VjGxPixelFmtTranscoder {
public:
    static constexpr uint16_t kMaxDimension = 2048u;

    // Tile dimensions and byte sizes for all 11 GameCube GX formats.
    [[nodiscard]] static bool query_tile_geometry(uint32_t gx_format, GxTileGeometry& out_geom) noexcept;
    [[nodiscard]] static std::size_t compute_tiled_byte_size(uint16_t width, uint16_t height, uint32_t gx_format) noexcept;

    // Scalar pixel color codecs (big-endian 16-bit Flipper formats).
    static void decode_rgb565(uint16_t c, uint8_t out_rgba[4]) noexcept;
    [[nodiscard]] static uint16_t encode_rgb565(uint8_t r, uint8_t g, uint8_t b) noexcept;

    static void decode_rgb5a3(uint16_t c, uint8_t out_rgba[4]) noexcept;
    [[nodiscard]] static uint16_t encode_rgb5a3(uint8_t r, uint8_t g, uint8_t b, uint8_t a) noexcept;

    static void decode_tlut_entry(uint16_t raw_be16, GxTlutPixelFmt tlut_fmt, uint8_t out_rgba[4]) noexcept;

    // 4x4 and 8x8 linear <-> tiled block swizzle/unswizzle helpers (4-byte RGBA pixels).
    static bool unswizzle_tile_4x4(
        std::span<const uint8_t> tiled_rgba,
        uint16_t width,
        uint16_t height,
        std::vector<uint8_t>& out_linear_rgba);

    static bool swizzle_tile_4x4(
        std::span<const uint8_t> linear_rgba,
        uint16_t width,
        uint16_t height,
        std::vector<uint8_t>& out_tiled_rgba);

    static bool unswizzle_tile_8x8(
        std::span<const uint8_t> tiled_rgba,
        uint16_t width,
        uint16_t height,
        std::vector<uint8_t>& out_linear_rgba);

    static bool swizzle_tile_8x8(
        std::span<const uint8_t> linear_rgba,
        uint16_t width,
        uint16_t height,
        std::vector<uint8_t>& out_tiled_rgba);

    // Decodes any of the 11 GameCube GX formats to linear RGBA8 or BGRA8.
    [[nodiscard]] static bool decode_gx_surface(
        const GxTranscodeJob& job,
        std::vector<uint8_t>& out_pixels);

    // Encodes linear RGBA8 into GameCube tiled format (I4, I8, IA4, IA8, RGB565, RGB5A3, RGBA8).
    [[nodiscard]] static bool encode_gx_surface_from_rgba8(
        std::span<const uint8_t> linear_rgba8,
        uint16_t width,
        uint16_t height,
        uint32_t gx_format,
        std::vector<uint8_t>& out_tiled_bytes);

    // Decodes GameCube XFB YUY2 (Y0 U Y1 V, 4:2:2) to linear RGBA8 or BGRA8 with BT.601 clamping.
    [[nodiscard]] static bool transcode_yuy2_to_rgba(
        std::span<const uint8_t> yuy2_bytes,
        uint16_t width,
        uint16_t height,
        GxOutputPixelOrder order,
        std::vector<uint8_t>& out_pixels);

    // High-throughput batch transcoder over multiple heterogeneous GX surfaces.
    [[nodiscard]] static GxTranscodeBatchResult transcode_batch(
        std::span<const GxTranscodeJob> jobs);

private:
    static uint16_t read_be16_safe(std::span<const uint8_t> src, std::size_t off) noexcept;
    static uint8_t read_u8_safe(std::span<const uint8_t> src, std::size_t off) noexcept;
    static void store_pixel(uint8_t* dst, const uint8_t rgba[4], GxOutputPixelOrder order) noexcept;
    static void decode_cmpr_subblock_4x4(
        std::span<const uint8_t> src,
        std::size_t block_off,
        uint8_t out_block_rgba[16][4]) noexcept;
};

} // namespace vj::gfx
