#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room GameCube .tpl Mipmap Texture & Palette
// Container Unpacker (CMPR / CI8 / RGBA8 / RGB565 / RGB5A3 -> RGBA8 planes)
// Standalone C++20; uses distinct TplMip* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vj::runtime {

inline constexpr uint32_t kTplMipMagic = 0x0020AF30u;

enum class TplMipTexFormat : uint32_t {
    Rgb565 = 4u,
    Rgb5a3 = 5u,
    Rgba8  = 6u,
    Ci8    = 9u,
    Cmpr   = 14u
};

enum class TplMipPalFormat : uint32_t {
    Ia8    = 0u,
    Rgb565 = 1u,
    Rgb5a3 = 2u
};

enum class TplMipStatus : uint8_t {
    Ok = 0u,
    BufferTooSmall,
    InvalidMagic,
    OutOfBoundsOffset,
    UnsupportedFormat,
    MissingPalette
};

struct TplMipPlane {
    uint32_t level = 0u;
    uint32_t width = 0u;
    uint32_t height = 0u;
    size_t source_offset = 0u;
    size_t source_bytes = 0u;
    std::vector<uint8_t> rgba8;
};

struct TplMipTexture {
    uint32_t index = 0u;
    uint16_t width = 0u;
    uint16_t height = 0u;
    uint32_t format = 0u;
    uint8_t min_lod = 0u;
    uint8_t max_lod = 0u;
    bool has_palette = false;
    uint32_t palette_format = 0u;
    uint16_t palette_entries = 0u;
    std::vector<TplMipPlane> mips;
};

struct TplMipUnpackResult {
    TplMipStatus status = TplMipStatus::BufferTooSmall;
    uint32_t texture_count = 0u;
    std::vector<TplMipTexture> textures;
};

class VjTplMipAtlasUnpacker {
public:
    [[nodiscard]] static size_t compute_mip_byte_size(
        uint32_t format,
        uint32_t width,
        uint32_t height
    ) noexcept;

    [[nodiscard]] static TplMipUnpackResult unpack(std::span<const uint8_t> tpl_bytes);

private:
    static void decode_palette_entry(uint32_t pal_fmt, uint16_t raw, uint8_t out_rgba[4]) noexcept;
    static bool decode_plane(
        uint32_t format,
        uint32_t width,
        uint32_t height,
        const uint8_t* src,
        const std::vector<uint8_t>& tlut_rgba8,
        std::vector<uint8_t>& out_rgba8
    );
};

} // namespace vj::runtime
