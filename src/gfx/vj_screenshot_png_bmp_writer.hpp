#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Lossless RGBA8/BGRA8 -> BMP (24/32-bit) &
// Minimal Zlib-Stored CRC32-Valid PNG Screenshot Writer
// Standalone C++20, zero external libpng/zlib/<windows.h> dependency.
// Uses distinct ShotWriter* identifiers to coexist cleanly with
// vj_host_common.hpp and vj_config.hpp.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace vj::gfx {

enum class ShotWriterPixelFormat : uint8_t {
    Rgba8 = 0u,
    Bgra8 = 1u
};

enum class ShotWriterBmpDepth : uint8_t {
    Bpp24 = 24u,
    Bpp32 = 32u
};

class VjScreenshotPngBmpWriter {
public:
    static constexpr uint32_t kMaxImageDim = 16384u;

    [[nodiscard]] static uint32_t compute_crc32(std::span<const uint8_t> data) noexcept;
    [[nodiscard]] static uint32_t compute_adler32(std::span<const uint8_t> data) noexcept;

    // Encodes RGBA8/BGRA8 pixels into a valid zlib-stored PNG byte vector.
    static bool encode_png(
        uint32_t width,
        uint32_t height,
        ShotWriterPixelFormat fmt,
        std::span<const uint8_t> pixels,
        std::vector<uint8_t>& out_png,
        std::string& out_err
    );

    // Encodes RGBA8/BGRA8 pixels into a 24-bit or 32-bit Windows BMP byte vector.
    static bool encode_bmp(
        uint32_t width,
        uint32_t height,
        ShotWriterPixelFormat fmt,
        ShotWriterBmpDepth depth,
        std::span<const uint8_t> pixels,
        std::vector<uint8_t>& out_bmp,
        std::string& out_err
    );

    // Writes PNG/BMP to disk, explicitly closing std::ofstream before returning.
    static bool write_png_file(
        const std::filesystem::path& path,
        uint32_t width,
        uint32_t height,
        ShotWriterPixelFormat fmt,
        std::span<const uint8_t> pixels,
        std::string& out_err
    );

    static bool write_bmp_file(
        const std::filesystem::path& path,
        uint32_t width,
        uint32_t height,
        ShotWriterPixelFormat fmt,
        ShotWriterBmpDepth depth,
        std::span<const uint8_t> pixels,
        std::string& out_err
    );

    // Verifies PNG 8-byte signature and CRC32 of IHDR, IDAT, and IEND chunks.
    [[nodiscard]] static bool verify_png_stream(
        std::span<const uint8_t> png_bytes,
        uint32_t* out_width = nullptr,
        uint32_t* out_height = nullptr
    ) noexcept;

private:
    static void append_be32(std::vector<uint8_t>& dst, uint32_t val);
    static void append_le16(std::vector<uint8_t>& dst, uint16_t val);
    static void append_le32(std::vector<uint8_t>& dst, uint32_t val);
    static uint32_t read_be32(const uint8_t* ptr) noexcept;
    static void append_png_chunk(
        std::vector<uint8_t>& dst,
        const char type[4],
        std::span<const uint8_t> payload
    );
    static bool write_bytes_to_file(
        const std::filesystem::path& path,
        std::span<const uint8_t> data,
        std::string& out_err
    );
};

} // namespace vj::gfx
