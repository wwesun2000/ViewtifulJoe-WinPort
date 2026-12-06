#include "vj_v8_region_iso_adapter.hpp"

#include <algorithm>

namespace vj {

namespace {
uint32_t read_be_u32(const uint8_t* p) noexcept {
    return (static_cast<uint32_t>(p[0]) << 24u) |
           (static_cast<uint32_t>(p[1]) << 16u) |
           (static_cast<uint32_t>(p[2]) << 8u) |
           static_cast<uint32_t>(p[3]);
}
} // namespace

VjV8IsoFingerprintResult VjV8RegionIsoAdapter::parse_header_fingerprint(const uint8_t* data, size_t len) {
    VjV8IsoFingerprintResult res{};
    if (data == nullptr || len < kVjV8GcHeaderFingerprintBytes) {
        res.error = VjV8IsoValidationError::TruncatedHeader;
        res.error_message = "Disc header is shorter than 64 bytes.";
        return res;
    }

    const uint32_t magic = read_be_u32(data + 0x1Cu);
    if (magic != kVjV8GcDvdMagicBe) {
        res.error = VjV8IsoValidationError::InvalidGcMagic;
        res.error_message = "Missing GameCube DVD magic word (0xC2339F3D at offset 0x1C).";
        return res;
    }

    std::string game_id_4(reinterpret_cast<const char*>(data), 4u);
    std::string maker_2(reinterpret_cast<const char*>(data + 4u), 2u);
    if (maker_2 != "08") {
        res.error = VjV8IsoValidationError::InvalidMakerCode;
        res.error_message = "Unexpected maker code (expected '08').";
        return res;
    }

    std::string title;
    for (size_t i = 0x20u; i < kVjV8GcHeaderFingerprintBytes; ++i) {
        const uint8_t ch = data[i];
        if (ch == 0u) {
            break;
        }
        if (ch < 0x20u || ch > 0x7Eu) {
            res.error = VjV8IsoValidationError::CorruptTitleBytes;
            res.error_message = "Non-printable byte detected in disc header title field.";
            return res;
        }
        title.push_back(static_cast<char>(ch));
    }

    res.profile.game_id_6 = game_id_4 + maker_2;
    res.profile.disc_number = data[0x06u];
    res.profile.revision = data[0x07u];
    res.profile.header_title = title;

    if (game_id_4 == "GVFJ") {
        res.profile.region = VjV8RegionKind::NtscJ_Revival_GVFJ08;
        res.profile.sweet_mode_enabled = true;
        res.profile.default_refresh_hz = 60u;
        res.profile.pal_50hz_selectable = false;
        res.profile.nominal_frame_period_ms = 1000.0 / 59.94005994;
        res.profile.default_locale = "ja-JP";
        res.valid = true;
        return res;
    }
    if (game_id_4 == "GVFE") {
        res.profile.region = VjV8RegionKind::NtscU_GVFE08;
        res.profile.sweet_mode_enabled = false;
        res.profile.default_refresh_hz = 60u;
        res.profile.pal_50hz_selectable = false;
        res.profile.nominal_frame_period_ms = 1000.0 / 59.94005994;
        res.profile.default_locale = "en-US";
        res.valid = true;
        return res;
    }
    if (game_id_4 == "GVFP") {
        res.profile.region = VjV8RegionKind::Pal_GVFP08;
        res.profile.sweet_mode_enabled = false;
        res.profile.default_refresh_hz = 60u;
        res.profile.pal_50hz_selectable = true;
        res.profile.nominal_frame_period_ms = 1000.0 / 50.0;
        res.profile.default_locale = "en-US";
        res.valid = true;
        return res;
    }

    res.error = VjV8IsoValidationError::UnsupportedGameId;
    res.error_message = "Unsupported GameID (expected GVFJ08, GVFE08, or GVFP08).";
    return res;
}

std::array<uint8_t, kVjV8GcHeaderFingerprintBytes> VjV8RegionIsoAdapter::make_synthetic_header(
    const char game_id_6[6],
    uint8_t disc_num,
    uint8_t revision,
    const std::string& title_ascii
) {
    std::array<uint8_t, kVjV8GcHeaderFingerprintBytes> hdr{};
    for (size_t i = 0u; i < 6u; ++i) {
        hdr[i] = static_cast<uint8_t>(game_id_6[i]);
    }
    hdr[0x06u] = disc_num;
    hdr[0x07u] = revision;
    hdr[0x1Cu] = 0xC2u;
    hdr[0x1Du] = 0x33u;
    hdr[0x1Eu] = 0x9Fu;
    hdr[0x1Fu] = 0x3Du;
    const size_t copy_len = std::min<size_t>(title_ascii.size(), 31u);
    for (size_t i = 0u; i < copy_len; ++i) {
        hdr[0x20u + i] = static_cast<uint8_t>(title_ascii[i]);
    }
    return hdr;
}

} // namespace vj
