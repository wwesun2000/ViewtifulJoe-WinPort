#include "vj_region_compat.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

int g_pass = 0;
int g_fail = 0;

void check(bool cond, const char* name) {
    if (cond) {
        ++g_pass;
    } else {
        ++g_fail;
        std::fprintf(stderr, "[FAIL] %s\n", name);
    }
}

ngc::NgcGameAdapter make_dummy_populated_adapter() {
    ngc::NgcGameAdapter a{};
    a.widescreen.perspective_aspect_const_addrs = { 0x001F6880u, 0x0020DD18u };
    a.widescreen.cinesco_draw_fn_addr           = 0x001AACE8u;
    a.localization.font_draw_entry_addr         = 0x0000C1C8u;
    a.iso_and_input.pad_data_addr               = 0x0026F7A0u;
    return a;
}

std::array<uint8_t, 32> make_boot_bin_header(const char gid[6], uint8_t rev, uint32_t magic = vj::runtime::kGameCubeDvdMagic) {
    std::array<uint8_t, 32> hdr{};
    for (size_t i = 0u; i < 6u; ++i) {
        hdr[i] = static_cast<uint8_t>(gid[i]);
    }
    hdr[0x07] = rev;
    hdr[0x1C] = static_cast<uint8_t>((magic >> 24u) & 0xFFu);
    hdr[0x1D] = static_cast<uint8_t>((magic >> 16u) & 0xFFu);
    hdr[0x1E] = static_cast<uint8_t>((magic >> 8u) & 0xFFu);
    hdr[0x1F] = static_cast<uint8_t>(magic & 0xFFu);
    return hdr;
}

void test_gvfj08_rev0_verified_profile() {
    using namespace vj::runtime;

    DiscFingerprint fp{};
    fp.game_id    = "GVFJ08";
    fp.revision   = 0u;
    fp.bi2_region = 0u;
    fp.text_size  = kGvfj08Rev0ExpectedTextSpan;

    const RegionCompatProfile prof = resolve_region_compat(fp);
    check(prof.region_id == VjRegionId::JapanRevival_GVFJ08, "GVFJ08 Rev 0 resolves to JapanRevival_GVFJ08");
    check(prof.is_viewtiful_joe && prof.is_revival_edition, "GVFJ08 marked as Viewtiful Joe Revival");
    check(prof.supports_sweet_mode, "GVFJ08 Revival enables Sweet Mode capability");
    check(prof.revision_verified && prof.has_verified_static_anchors && prof.allow_static_text_hooks,
          "GVFJ08 Rev 0 enables verified static anchor policy");
    check(prof.binding_strategy == AnchorBindingStrategy::VerifiedStaticAndSignature,
          "GVFJ08 Rev 0 uses VerifiedStaticAndSignature");
    check(prof.degradation_reason == "VERIFIED_GVFJ08_REV0", "GVFJ08 Rev 0 records verified reason");
    check(std::fabs(prof.target_refresh_hz - (60.0 / 1.001)) < 1e-4, "GVFJ08 targets 59.94 Hz NTSC");
    check(prof.vi_timing.frame_duration_us == 16683u && prof.vi_timing.vi_lines_per_frame == 525u &&
          prof.vi_timing.xfb_height == 480u && prof.vi_timing.vi_tv_format == 0u,
          "GVFJ08 VI timing matches NTSC60");

    const auto sanitized = sanitize_adapter_for_region(make_dummy_populated_adapter(), prof);
    check(sanitized.widescreen.perspective_aspect_const_addrs.size() == 2u,
          "Sanitizer retains verified anchors for GVFJ08 Rev 0");
}

void test_gvfj08_unverified_revision_and_mismatches_degrade() {
    using namespace vj::runtime;

    // 1. Alternate revision (Rev 1)
    DiscFingerprint fp_rev1{};
    fp_rev1.game_id    = "GVFJ08";
    fp_rev1.revision   = 1u;
    fp_rev1.bi2_region = 0u;
    fp_rev1.text_size  = 0x1F4000u;

    const RegionCompatProfile prof_rev1 = resolve_region_compat(fp_rev1);
    check(prof_rev1.region_id == VjRegionId::JapanRevival_GVFJ08 && prof_rev1.detected_revision == 1u,
          "Alternate GVFJ08 revision still identifies JP region");
    check(!prof_rev1.revision_verified && !prof_rev1.has_verified_static_anchors && !prof_rev1.allow_static_text_hooks,
          "Alternate GVFJ08 revision disables static text hooks");
    check(prof_rev1.binding_strategy == AnchorBindingStrategy::SdkSignatureAndGenericProjection,
          "Alternate GVFJ08 revision degrades to SDK signature + generic projection");
    check(prof_rev1.degradation_reason == "UNVERIFIED_GVFJ08_REVISION", "Records unverified revision reason");

    const auto sanitized = sanitize_adapter_for_region(make_dummy_populated_adapter(), prof_rev1);
    check(sanitized.widescreen.perspective_aspect_const_addrs.empty() &&
          sanitized.widescreen.cinesco_draw_fn_addr == 0u &&
          sanitized.localization.font_draw_entry_addr == 0u &&
          sanitized.iso_and_input.pad_data_addr == 0u,
          "Sanitizer strips all static hook addresses on unverified revision");

    // 2. Rev 0 with mismatched .text span
    DiscFingerprint fp_bad_span{};
    fp_bad_span.game_id    = "GVFJ08";
    fp_bad_span.revision   = 0u;
    fp_bad_span.bi2_region = 0u;
    fp_bad_span.text_size  = kGvfj08Rev0ExpectedTextSpan + 0x100u;
    const RegionCompatProfile prof_span = resolve_region_compat(fp_bad_span);
    check(!prof_span.allow_static_text_hooks && prof_span.degradation_reason == "GVFJ08_TEXT_SPAN_MISMATCH",
          "Mismatched .text span forces safe degradation");

    // 3. Rev 0 with foreign BI2 region mismatch
    DiscFingerprint fp_bad_bi2{};
    fp_bad_bi2.game_id    = "GVFJ08";
    fp_bad_bi2.revision   = 0u;
    fp_bad_bi2.bi2_region = 2u; // PAL BI2 mismatch
    fp_bad_bi2.text_size  = kGvfj08Rev0ExpectedTextSpan;
    const RegionCompatProfile prof_bi2 = resolve_region_compat(fp_bad_bi2);
    check(!prof_bi2.allow_static_text_hooks && prof_bi2.degradation_reason == "GVFJ08_BI2_REGION_MISMATCH",
          "Mismatched BI2 region forces safe degradation");
}

void test_gvfe08_usa_rev0_and_rev1_safe_degradation() {
    using namespace vj::runtime;

    DiscFingerprint fp0{};
    fp0.game_id    = "GVFE08";
    fp0.revision   = 0u;
    fp0.bi2_region = 1u;

    const RegionCompatProfile prof0 = resolve_region_compat(fp0);
    check(prof0.region_id == VjRegionId::Usa_GVFE08 && prof0.detected_revision == 0u,
          "GVFE08 Rev 0 resolves to Usa_GVFE08");
    check(prof0.is_viewtiful_joe && !prof0.is_revival_edition && !prof0.supports_sweet_mode,
          "GVFE08 does not claim Revival Sweet Mode");
    check(!prof0.has_verified_static_anchors && !prof0.allow_static_text_hooks,
          "GVFE08 Rev 0 disables GVFJ08 static hooks");
    check(prof0.use_sdk_signature_matching && prof0.use_generic_projection_override,
          "GVFE08 Rev 0 enables SDK signature matching and generic projection rewrite");
    check(prof0.degradation_reason == "CROSS_REGION_NTSC_U_REV0", "GVFE08 Rev 0 reason recorded");
    check(prof0.preserve_fmv_43_pillarbox, "GVFE08 preserves 4:3 pillarbox FMV mask");

    DiscFingerprint fp1 = fp0;
    fp1.revision = 1u;
    const RegionCompatProfile prof1 = resolve_region_compat(fp1);
    check(prof1.region_id == VjRegionId::Usa_GVFE08 && prof1.detected_revision == 1u,
          "GVFE08 Rev 1 resolves to Usa_GVFE08");
    check(!prof1.allow_static_text_hooks && prof1.degradation_reason == "CROSS_REGION_NTSC_U_REV1",
          "GVFE08 Rev 1 degrades safely and distinguishes Rev 1");

    DiscFingerprint fp2 = fp0;
    fp2.revision = 2u;
    const RegionCompatProfile prof2 = resolve_region_compat(fp2);
    check(!prof2.allow_static_text_hooks && prof2.degradation_reason == "CROSS_REGION_NTSC_U_UNKNOWN_REV",
          "GVFE08 unknown Rev 2 degrades safely");

    const auto sanitized = sanitize_adapter_for_region(make_dummy_populated_adapter(), prof1);
    check(sanitized.widescreen.perspective_aspect_const_addrs.empty() &&
          sanitized.iso_and_input.game_id == "GVFE08",
          "Sanitizer clears GVFJ08 static addresses for GVFE08 Rev 1");
}

void test_gvfp08_pal50_and_pal60_vi_timing() {
    using namespace vj::runtime;

    DiscFingerprint fp50{};
    fp50.game_id      = "GVFP08";
    fp50.revision     = 0u;
    fp50.bi2_region   = 2u;
    fp50.prefer_pal60 = false;

    const RegionCompatProfile prof50 = resolve_region_compat(fp50);
    check(prof50.region_id == VjRegionId::Europe_GVFP08, "GVFP08 resolves to Europe_GVFP08");
    check(prof50.supports_pal50 && prof50.supports_pal60, "GVFP08 supports both PAL50 and PAL60");
    check(prof50.active_video_standard == VideoStandard::Pal50 &&
          std::fabs(prof50.target_refresh_hz - 50.0) < 1e-4,
          "GVFP08 respects PAL50 50.0 Hz mode");
    check(prof50.vi_timing.frame_duration_us == 20000u &&
          prof50.vi_timing.vi_lines_per_frame == 625u &&
          prof50.vi_timing.xfb_height == 528u &&
          prof50.vi_timing.vi_tv_format == 1u &&
          std::fabs(prof50.vi_timing.audio_subframes_per_vi - 4.0) < 1e-6,
          "GVFP08 PAL50 VI timing params match 50Hz / 625 lines / 528 XFB / 4.0 AX subframes");
    check(!prof50.allow_static_text_hooks &&
          prof50.binding_strategy == AnchorBindingStrategy::SdkSignatureAndGenericProjection &&
          prof50.degradation_reason == "CROSS_REGION_PAL50_REV0",
          "GVFP08 PAL50 degrades safely to SDK signature + generic projection");

    DiscFingerprint fp60 = fp50;
    fp60.prefer_pal60 = true;
    const RegionCompatProfile prof60 = resolve_region_compat(fp60);
    check(prof60.active_video_standard == VideoStandard::Pal60 &&
          std::fabs(prof60.target_refresh_hz - (60.0 / 1.001)) < 1e-4,
          "GVFP08 respects PAL60 59.94 Hz mode");
    check(prof60.vi_timing.frame_duration_us == 16683u &&
          prof60.vi_timing.vi_lines_per_frame == 525u &&
          prof60.vi_timing.xfb_height == 480u &&
          prof60.vi_timing.vi_tv_format == 5u &&
          prof60.degradation_reason == "CROSS_REGION_PAL60_REV0",
          "GVFP08 PAL60 VI timing params match EURGB60 / 525 lines / 480 XFB");

    // PAL alternate revision
    DiscFingerprint fp60_r1 = fp60;
    fp60_r1.revision = 1u;
    const RegionCompatProfile prof60_r1 = resolve_region_compat(fp60_r1);
    check(!prof60_r1.allow_static_text_hooks && prof60_r1.degradation_reason == "CROSS_REGION_PAL60_ALT_REV",
          "GVFP08 PAL60 alternate revision degrades safely");
}

void test_boot_bin_parser_and_unknown_disc_crc32() {
    using namespace vj::runtime;

    const auto hdr_us_r1 = make_boot_bin_header("GVFE08", 1u);
    DiscFingerprint parsed{};
    check(parse_boot_bin_fingerprint(hdr_us_r1.data(), hdr_us_r1.size(), 1u, true, parsed),
          "parse_boot_bin_fingerprint parses valid GVFE08 Rev 1 header");
    check(parsed.game_id == "GVFE08" && parsed.revision == 1u, "Parsed Game ID and revision match");

    const auto hdr_bad_magic = make_boot_bin_header("GVFJ08", 0u, 0x12345678u);
    check(!parse_boot_bin_fingerprint(hdr_bad_magic.data(), hdr_bad_magic.size(), 0u, true, parsed),
          "parse_boot_bin_fingerprint rejects invalid DVD magic");

    DiscFingerprint unknown{};
    unknown.game_id      = "XXXX00";
    unknown.bi2_region   = 2u;
    unknown.prefer_pal60 = false;
    const RegionCompatProfile prof = resolve_region_compat(unknown);
    check(prof.region_id == VjRegionId::Unknown && !prof.is_viewtiful_joe,
          "Unknown disc ID resolves to Unknown / non-VJ");
    check(!prof.allow_static_text_hooks && prof.use_sdk_signature_matching,
          "Unknown disc stays in safe fallback mode");
    check(prof.active_video_standard == VideoStandard::Pal50 && prof.vi_timing.frame_duration_us == 20000u,
          "Unknown PAL disc still receives accurate PAL50 VI timing");

    // Standard IEEE 802.3 CRC32 check vector: "123456789" -> 0xCBF43926
    const char* sample = "123456789";
    const uint32_t crc = compute_dol_crc32(reinterpret_cast<const uint8_t*>(sample), std::strlen(sample));
    check(crc == 0xCBF43926u, "compute_dol_crc32 matches IEEE 802.3 standard test vector");
}

} // namespace

int main() {
    test_gvfj08_rev0_verified_profile();
    test_gvfj08_unverified_revision_and_mismatches_degrade();
    test_gvfe08_usa_rev0_and_rev1_safe_degradation();
    test_gvfp08_pal50_and_pal60_vi_timing();
    test_boot_bin_parser_and_unknown_disc_crc32();

    std::printf("[test_region_compat] passed=%d failed=%d\n", g_pass, g_fail);
    return (g_fail == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
