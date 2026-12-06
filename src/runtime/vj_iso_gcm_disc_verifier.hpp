#pragma once

// ============================================================================
// Viewtiful Joe WinPort — Clean-Room ISO/GCM/CISO Disc Header Verifier,
// Apploader Parser, CISO Block-Map Translator & SHA-256 Fingerprint Digest
// Standalone C++20; uses distinct IsoVer* identifiers.
// ============================================================================

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace vj::runtime {

inline constexpr uint32_t kIsoVerGcMagic = 0xC2339F3Du;
inline constexpr uint32_t kIsoVerBootBinBytes = 0x0440u;
inline constexpr uint32_t kIsoVerBi2Offset = 0x0440u;
inline constexpr uint32_t kIsoVerApploaderOffset = 0x2440u;
inline constexpr size_t   kIsoVerCisoHeaderBytes = 0x8000u;
inline constexpr size_t   kIsoVerCisoMapEntries = 0x7FF8u;

enum class IsoVerRegion : uint8_t {
    Unknown = 0u,
    NtscJ,
    NtscU,
    PalE
};

enum class IsoVerStatus : uint8_t {
    Ok = 0u,
    BufferTooSmall,
    InvalidGcMagic,
    InvalidCisoHeader,
    OutOfBoundsDolOffset,
    OutOfBoundsFstRange,
    InvalidApploaderRange
};

struct IsoVerApploaderInfo {
    bool present = false;
    std::string build_date;
    uint32_t entry_point = 0u;
    uint32_t code_size = 0u;
    uint32_t trailer_size = 0u;
};

struct IsoVerDiscReport {
    IsoVerStatus status = IsoVerStatus::BufferTooSmall;
    bool is_ciso = false;
    std::string game_id;
    IsoVerRegion region = IsoVerRegion::Unknown;
    bool is_known_vj_disc = false;
    uint8_t disc_number = 0u;
    uint8_t revision = 0u;
    std::string title;
    uint32_t dol_offset = 0u;
    uint32_t fst_offset = 0u;
    uint32_t fst_size = 0u;
    uint32_t fst_max_size = 0u;
    uint32_t ciso_block_size = 0u;
    uint32_t ciso_present_blocks = 0u;
    IsoVerApploaderInfo apploader{};
    uint64_t header_fnv1a64 = 0ull;
    std::string header_sha256_hex;
};

struct IsoVerCisoMapping {
    bool ok = false;
    bool is_sparse_zero = false;
    uint64_t physical_offset = 0ull;
    uint32_t block_index = 0u;
    uint32_t offset_in_block = 0u;
};

class VjIsoGcmDiscVerifier {
public:
    [[nodiscard]] static IsoVerRegion classify_region(const std::string& game_id) noexcept;
    [[nodiscard]] static bool is_supported_vj_game_id(const std::string& game_id) noexcept;

    [[nodiscard]] static uint64_t compute_fnv1a64(std::span<const uint8_t> data) noexcept;
    [[nodiscard]] static std::array<uint8_t, 32u> compute_sha256(std::span<const uint8_t> data) noexcept;
    [[nodiscard]] static std::string compute_sha256_hex(std::span<const uint8_t> data);

    // Translates a logical GameCube disc offset into a physical CISO offset.
    [[nodiscard]] static IsoVerCisoMapping translate_ciso_offset(
        std::span<const uint8_t> ciso_header_32k,
        uint64_t logical_offset
    ) noexcept;

    // Verifies a raw ISO/GCM buffer (or synthetic truncated image with explicit logical_disc_size).
    [[nodiscard]] static IsoVerDiscReport verify_raw_iso(
        std::span<const uint8_t> image_bytes,
        uint64_t logical_disc_size = 0ull
    );

    // Verifies a CISO container buffer by translating its logical header/apploader blocks.
    [[nodiscard]] static IsoVerDiscReport verify_ciso_container(
        std::span<const uint8_t> ciso_bytes
    );

private:
    static std::string extract_cstr(const uint8_t* p, size_t max_len);
};

} // namespace vj::runtime
