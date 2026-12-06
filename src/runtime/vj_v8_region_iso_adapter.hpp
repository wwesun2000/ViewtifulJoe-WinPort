#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vj {

// Multi-Region GameCube Disc Header (64-byte) Fingerprint & GameID Adapter.
// Clean-room metadata parser; contains zero copyrighted game data.

inline constexpr size_t kVjV8GcHeaderFingerprintBytes = 64u;
inline constexpr uint32_t kVjV8GcDvdMagicBe           = 0xC2339F3Du;

enum class VjV8RegionKind : uint8_t {
    Unknown = 0u,
    NtscJ_Revival_GVFJ08 = 1u,
    NtscU_GVFE08 = 2u,
    Pal_GVFP08 = 3u
};

enum class VjV8IsoValidationError : uint8_t {
    None = 0u,
    TruncatedHeader = 1u,
    InvalidGcMagic = 2u,
    UnsupportedGameId = 3u,
    InvalidMakerCode = 4u,
    CorruptTitleBytes = 5u
};

struct VjV8RegionTimingProfile {
    VjV8RegionKind region = VjV8RegionKind::Unknown;
    std::string game_id_6;
    uint8_t disc_number = 0u;
    uint8_t revision = 0u;
    bool sweet_mode_enabled = false;
    uint32_t default_refresh_hz = 60u;
    bool pal_50hz_selectable = false;
    double nominal_frame_period_ms = 1000.0 / 59.94005994;
    std::string default_locale = "en-US";
    std::string header_title;
};

struct VjV8IsoFingerprintResult {
    bool valid = false;
    VjV8IsoValidationError error = VjV8IsoValidationError::None;
    std::string error_message;
    VjV8RegionTimingProfile profile{};
};

class VjV8RegionIsoAdapter {
public:
    VjV8RegionIsoAdapter() noexcept = default;

    // Parses a 64-byte GameCube disc header buffer cleanly in memory.
    [[nodiscard]] static VjV8IsoFingerprintResult parse_header_fingerprint(const uint8_t* data, size_t len);

    // Helper for constructing synthetic clean-room 64-byte test headers in unit tests.
    [[nodiscard]] static std::array<uint8_t, kVjV8GcHeaderFingerprintBytes> make_synthetic_header(
        const char game_id_6[6],
        uint8_t disc_num,
        uint8_t revision,
        const std::string& title_ascii
    );
};

} // namespace vj
