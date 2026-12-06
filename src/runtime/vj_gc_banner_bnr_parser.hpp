#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room GameCube opening.bnr (BNR1/BNR2)
// 96x32 RGB5A3 Tiled Bitmap & Multi-Language Metadata Parser
// Standalone C++20; uses distinct GcBnr* identifiers.
// ============================================================================

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

inline constexpr uint32_t kGcBnrWidth = 96u;
inline constexpr uint32_t kGcBnrHeight = 32u;
inline constexpr size_t   kGcBnrPixelOffset = 0x0020u;
inline constexpr size_t   kGcBnrPixelBytes = kGcBnrWidth * kGcBnrHeight * 2u; // 0x1800
inline constexpr size_t   kGcBnrMetaOffset = 0x1820u;
inline constexpr size_t   kGcBnrMetaEntryBytes = 0x0140u; // 320 bytes
inline constexpr size_t   kGcBnr1TotalBytes = kGcBnrMetaOffset + kGcBnrMetaEntryBytes;        // 6496
inline constexpr size_t   kGcBnr2TotalBytes = kGcBnrMetaOffset + kGcBnrMetaEntryBytes * 6u;   // 8032

enum class GcBnrFormat : uint8_t {
    Unknown = 0u,
    Bnr1,
    Bnr2
};

enum class GcBnrLanguage : uint8_t {
    English = 0u,
    German = 1u,
    French = 2u,
    Spanish = 3u,
    Italian = 4u,
    Dutch = 5u
};

enum class GcBnrParseStatus : uint8_t {
    Ok = 0u,
    BufferTooSmall,
    InvalidMagic
};

struct GcBnrMetaEntry {
    std::string short_title;
    std::string short_maker;
    std::string long_title;
    std::string long_maker;
    std::string description;
};

struct GcBnrParsedBanner {
    GcBnrParseStatus status = GcBnrParseStatus::BufferTooSmall;
    GcBnrFormat format = GcBnrFormat::Unknown;
    uint32_t width = kGcBnrWidth;
    uint32_t height = kGcBnrHeight;
    std::vector<uint8_t> rgba8_pixels; // width * height * 4
    std::vector<GcBnrMetaEntry> languages;

    [[nodiscard]] const GcBnrMetaEntry* meta_for_language(GcBnrLanguage lang) const noexcept;
};

class VjGcBannerBnrParser {
public:
    static void decode_rgb5a3_pixel(uint16_t raw_be, uint8_t out_rgba[4]) noexcept;

    [[nodiscard]] static GcBnrParsedBanner parse(std::span<const uint8_t> raw_bnr);

private:
    static std::string extract_clean_cstr(const uint8_t* data, size_t max_len);
    static void decode_tiled_96x32_rgb5a3(const uint8_t* src_pixels, std::vector<uint8_t>& out_rgba8);
};

} // namespace vj::runtime
