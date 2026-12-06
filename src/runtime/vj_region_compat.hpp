#pragma once

#include "ngc_game_adapter.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace vj::runtime {

enum class VjRegionId : uint8_t {
    Unknown = 0u,
    JapanRevival_GVFJ08 = 1u, // NTSC-J (Viewtiful Joe: Revival, includes Sweet Mode)
    Usa_GVFE08          = 2u, // NTSC-U (Viewtiful Joe, Rev 0 / Rev 1)
    Europe_GVFP08       = 3u  // PAL    (Viewtiful Joe, PAL50 / PAL60)
};

enum class VideoStandard : uint8_t {
    Ntsc60 = 0u, // 59.94 Hz (VI_NTSC)
    Pal50  = 1u, // 50.00 Hz (VI_PAL)
    Pal60  = 2u  // 59.94 Hz (VI_EURGB60)
};

enum class AnchorBindingStrategy : uint8_t {
    // Only enabled when Game ID, revision, BI2 region, and .text bounds match verified GVFJ08 Rev 0.
    VerifiedStaticAndSignature = 0u,
    // Safe fallback for GVFE08, GVFP08, alternate revisions, or unrecognized discs:
    // never injects unverified static addresses; relies on SDK signatures + generic projection rewrite.
    SdkSignatureAndGenericProjection = 1u
};

// Dolphin VI timing & pacing parameters derived from the active video standard.
struct ViTimingParams {
    VideoStandard standard            = VideoStandard::Ntsc60;
    double        refresh_hz          = 60.0 / 1.001;
    uint32_t      frame_duration_us   = 16683u; // ~16.683 ms @ 59.94 Hz, 20.000 ms @ 50.00 Hz
    uint32_t      vi_lines_per_frame  = 525u;   // 525 (NTSC/PAL60) vs 625 (PAL50)
    uint32_t      xfb_height          = 480u;   // 480 (NTSC/PAL60) vs 528 (PAL50 active XFB)
    uint32_t      vi_tv_format        = 0u;     // 0 = VI_NTSC, 1 = VI_PAL, 5 = VI_EURGB60
    double        audio_subframes_per_vi = (32000.0 / (60.0 / 1.001)) / 160.0; // 5ms AX subframes per VI
};

struct DiscFingerprint {
    std::string game_id;            // 6-char disc ID from boot.bin (e.g. "GVFJ08", "GVFE08", "GVFP08")
    uint8_t     revision       = 0u;
    uint32_t    bi2_region     = 0u; // Dolphin BI2 region code: 0=NTSC-J, 1=NTSC-U, 2=PAL
    uint32_t    dol_crc32      = 0u; // Optional IEEE 802.3 CRC32 of main.dol
    uint32_t    text_size      = 0u; // Total main.dol .text byte size
    std::string apploader_date;      // Optional apploader build string
    bool        prefer_pal60   = true;
};

struct RegionCompatProfile {
    VjRegionId            region_id                       = VjRegionId::Unknown;
    uint8_t               detected_revision               = 0u;
    bool                  is_viewtiful_joe                = false;
    bool                  is_revival_edition              = false;
    bool                  supports_sweet_mode             = false;
    bool                  supports_pal50                  = false;
    bool                  supports_pal60                  = false;
    VideoStandard         active_video_standard           = VideoStandard::Ntsc60;
    double                target_refresh_hz               = 60.0 / 1.001;
    ViTimingParams        vi_timing{};
    AnchorBindingStrategy binding_strategy                = AnchorBindingStrategy::SdkSignatureAndGenericProjection;
    bool                  revision_verified               = false;
    bool                  has_verified_static_anchors     = false;
    bool                  allow_static_text_hooks         = false;
    bool                  use_sdk_signature_matching      = true;
    bool                  use_generic_projection_override = true;
    bool                  preserve_fmv_43_pillarbox       = true;
    std::string_view      canonical_game_id               = "UNKNOWN";
    std::string_view      region_label                    = "Unknown / Safe Fallback";
    std::string_view      default_locale                  = "en_US";
    std::string_view      degradation_reason              = "UNKNOWN_DISC";
};

// Standard IEEE 802.3 CRC32 helper for DOL / section fingerprinting
inline uint32_t compute_dol_crc32(const uint8_t* data, size_t len) noexcept {
    if (data == nullptr || len == 0u) {
        return 0u;
    }
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0u; i < len; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

inline constexpr double refresh_hz_for_standard(VideoStandard std_mode) noexcept {
    return (std_mode == VideoStandard::Pal50) ? 50.0 : (60.0 / 1.001);
}

inline constexpr ViTimingParams resolve_vi_timing(VideoStandard std_mode) noexcept {
    ViTimingParams t{};
    t.standard = std_mode;
    if (std_mode == VideoStandard::Pal50) {
        t.refresh_hz             = 50.0;
        t.frame_duration_us      = 20000u;
        t.vi_lines_per_frame     = 625u;
        t.xfb_height             = 528u;
        t.vi_tv_format           = 1u; // VI_PAL
        t.audio_subframes_per_vi = (32000.0 / 50.0) / 160.0; // exactly 4.0 subframes (640 samples)
        return t;
    }
    t.refresh_hz             = 60.0 / 1.001;
    t.frame_duration_us      = 16683u;
    t.vi_lines_per_frame     = 525u;
    t.xfb_height             = 480u;
    t.vi_tv_format           = (std_mode == VideoStandard::Pal60) ? 5u : 0u; // VI_EURGB60 vs VI_NTSC
    t.audio_subframes_per_vi = (32000.0 / (60.0 / 1.001)) / 160.0;
    return t;
}

// Known verified .text span size for GVFJ08 Rev 0 main.dol (0x1F3660 bytes).
// Used only as a non-address integrity check before enabling static verified anchors.
inline constexpr uint32_t kGvfj08Rev0ExpectedTextSpan = 0x1F3660u;
inline constexpr uint32_t kGameCubeDvdMagic           = 0xC2339F3Du;

// Parses a raw GameCube boot.bin header (>= 32 bytes) into a DiscFingerprint.
// Returns true if the 6-byte Game ID is ASCII alphanumeric and DVD magic matches.
inline bool parse_boot_bin_fingerprint(
    const uint8_t* boot_bin,
    size_t len,
    uint32_t bi2_region,
    bool prefer_pal60,
    DiscFingerprint& out_fp
) {
    out_fp = DiscFingerprint{};
    out_fp.bi2_region = bi2_region;
    out_fp.prefer_pal60 = prefer_pal60;
    if (boot_bin == nullptr || len < 32u) {
        return false;
    }

    const uint32_t magic =
        (static_cast<uint32_t>(boot_bin[0x1C]) << 24u) |
        (static_cast<uint32_t>(boot_bin[0x1D]) << 16u) |
        (static_cast<uint32_t>(boot_bin[0x1E]) << 8u)  |
        static_cast<uint32_t>(boot_bin[0x1F]);
    if (magic != kGameCubeDvdMagic) {
        return false;
    }

    std::string gid(6u, '\0');
    for (size_t i = 0u; i < 6u; ++i) {
        const uint8_t b = boot_bin[i];
        const bool alnum = (b >= '0' && b <= '9') || (b >= 'A' && b <= 'Z');
        if (!alnum) {
            return false;
        }
        gid[i] = static_cast<char>(b);
    }

    out_fp.game_id  = std::move(gid);
    out_fp.revision = boot_bin[0x07];
    return true;
}

inline RegionCompatProfile resolve_region_compat(const DiscFingerprint& fp) noexcept {
    RegionCompatProfile p{};
    p.detected_revision               = fp.revision;
    p.binding_strategy                = AnchorBindingStrategy::SdkSignatureAndGenericProjection;
    p.revision_verified               = false;
    p.has_verified_static_anchors     = false;
    p.allow_static_text_hooks         = false;
    p.use_sdk_signature_matching      = true;
    p.use_generic_projection_override = true;
    p.preserve_fmv_43_pillarbox       = true;
    p.active_video_standard           = VideoStandard::Ntsc60;
    p.vi_timing                       = resolve_vi_timing(VideoStandard::Ntsc60);
    p.target_refresh_hz               = p.vi_timing.refresh_hz;

    if (fp.game_id == "GVFJ08") {
        p.region_id             = VjRegionId::JapanRevival_GVFJ08;
        p.is_viewtiful_joe      = true;
        p.is_revival_edition    = true;
        p.supports_sweet_mode   = true;
        p.active_video_standard = VideoStandard::Ntsc60;
        p.vi_timing             = resolve_vi_timing(VideoStandard::Ntsc60);
        p.target_refresh_hz     = p.vi_timing.refresh_hz;
        p.canonical_game_id     = "GVFJ08";
        p.region_label          = "Japan Revival (NTSC-J, Sweet Mode)";
        p.default_locale        = "ja_JP";

        // Enable static verified anchors ONLY for Rev 0 when BI2 region is NTSC-J (0) and
        // text_size is either unpopulated (metadata-only probe) or matches GVFJ08 Rev 0.
        const bool text_span_ok = (fp.text_size == 0u || fp.text_size == kGvfj08Rev0ExpectedTextSpan);
        const bool bi2_ok       = (fp.bi2_region == 0u);
        if (fp.revision == 0u && text_span_ok && bi2_ok) {
            p.binding_strategy            = AnchorBindingStrategy::VerifiedStaticAndSignature;
            p.revision_verified           = true;
            p.has_verified_static_anchors = true;
            p.allow_static_text_hooks     = true;
            p.degradation_reason          = "VERIFIED_GVFJ08_REV0";
        } else if (fp.revision != 0u) {
            p.degradation_reason = "UNVERIFIED_GVFJ08_REVISION";
        } else if (!text_span_ok) {
            p.degradation_reason = "GVFJ08_TEXT_SPAN_MISMATCH";
        } else {
            p.degradation_reason = "GVFJ08_BI2_REGION_MISMATCH";
        }
        return p;
    }

    if (fp.game_id == "GVFE08") {
        p.region_id             = VjRegionId::Usa_GVFE08;
        p.is_viewtiful_joe      = true;
        p.is_revival_edition    = false;
        p.supports_sweet_mode   = false;
        p.active_video_standard = VideoStandard::Ntsc60;
        p.vi_timing             = resolve_vi_timing(VideoStandard::Ntsc60);
        p.target_refresh_hz     = p.vi_timing.refresh_hz;
        p.canonical_game_id     = "GVFE08";
        p.default_locale        = "en_US";
        if (fp.revision == 0u) {
            p.region_label       = "North America (NTSC-U Rev 0, SDK Signature Safe Mode)";
            p.degradation_reason = "CROSS_REGION_NTSC_U_REV0";
        } else if (fp.revision == 1u) {
            p.region_label       = "North America (NTSC-U Rev 1, SDK Signature Safe Mode)";
            p.degradation_reason = "CROSS_REGION_NTSC_U_REV1";
        } else {
            p.region_label       = "North America (NTSC-U Alternate Rev, SDK Signature Safe Mode)";
            p.degradation_reason = "CROSS_REGION_NTSC_U_UNKNOWN_REV";
        }
        return p;
    }

    if (fp.game_id == "GVFP08") {
        p.region_id             = VjRegionId::Europe_GVFP08;
        p.is_viewtiful_joe      = true;
        p.is_revival_edition    = false;
        p.supports_sweet_mode   = false;
        p.supports_pal50        = true;
        p.supports_pal60        = true;
        p.active_video_standard = fp.prefer_pal60 ? VideoStandard::Pal60 : VideoStandard::Pal50;
        p.vi_timing             = resolve_vi_timing(p.active_video_standard);
        p.target_refresh_hz     = p.vi_timing.refresh_hz;
        p.canonical_game_id     = "GVFP08";
        p.default_locale        = "en_US";
        if (fp.prefer_pal60) {
            p.region_label       = "Europe (PAL60 59.94Hz, SDK Signature Safe Mode)";
            p.degradation_reason = (fp.revision == 0u) ? "CROSS_REGION_PAL60_REV0" : "CROSS_REGION_PAL60_ALT_REV";
        } else {
            p.region_label       = "Europe (PAL50 50.00Hz, SDK Signature Safe Mode)";
            p.degradation_reason = (fp.revision == 0u) ? "CROSS_REGION_PAL50_REV0" : "CROSS_REGION_PAL50_ALT_REV";
        }
        return p;
    }

    // Unknown or non-VJ disc: remain in strict safe fallback with zero static address hooks.
    if (fp.bi2_region == 2u) {
        p.supports_pal50        = true;
        p.supports_pal60        = true;
        p.active_video_standard = fp.prefer_pal60 ? VideoStandard::Pal60 : VideoStandard::Pal50;
        p.vi_timing             = resolve_vi_timing(p.active_video_standard);
        p.target_refresh_hz     = p.vi_timing.refresh_hz;
    }
    p.degradation_reason = "UNKNOWN_DISC";
    return p;
}

// Sanitizes a template NgcGameAdapter according to the resolved region profile:
// when static anchors are not verified for the mounted disc, clears all per-build
// static hook addresses so runtime falls back cleanly to SDK signature + generic projection rewrite.
inline ngc::NgcGameAdapter sanitize_adapter_for_region(
    const ngc::NgcGameAdapter& base_adapter,
    const RegionCompatProfile& profile
) {
    ngc::NgcGameAdapter out = base_adapter;
    out.iso_and_input.game_id = profile.canonical_game_id;
    if (!profile.allow_static_text_hooks) {
        out.widescreen.perspective_aspect_const_addrs.clear();
        out.widescreen.sda_ortho_left_addr  = 0u;
        out.widescreen.sda_ortho_right_addr = 0u;
        out.widescreen.cinesco_draw_fn_addr = 0u;

        out.localization.mes_trans_entry_addr = 0u;
        out.localization.font_draw_entry_addr = 0u;
        out.localization.set_lang_entry_addr  = 0u;

        out.audio.fadeout_fn_addr = 0u;

        out.iso_and_input.pad_data_addr         = 0u;
        out.iso_and_input.vib_level_addr        = 0u;
        out.iso_and_input.lzs_decode_entry_addr = 0u;
    }
    return out;
}

} // namespace vj::runtime
