#include "../../src/runtime/vj_v8_region_iso_adapter.hpp"

#include <cassert>
#include <iostream>

int main() {
    using namespace vj;

    // 1. GVFJ08 (Revival NTSC-J, Sweet Mode enabled, 60Hz)
    const auto hdr_j = VjV8RegionIsoAdapter::make_synthetic_header("GVFJ08", 0u, 0u, "Viewtiful Joe Revival");
    const auto res_j = VjV8RegionIsoAdapter::parse_header_fingerprint(hdr_j.data(), hdr_j.size());
    assert(res_j.valid);
    assert(res_j.profile.region == VjV8RegionKind::NtscJ_Revival_GVFJ08);
    assert(res_j.profile.sweet_mode_enabled);
    assert(res_j.profile.default_refresh_hz == 60u);
    assert(!res_j.profile.pal_50hz_selectable);
    assert(res_j.profile.default_locale == "ja-JP");

    // 2. GVFE08 (NTSC-U, 60Hz)
    const auto hdr_e = VjV8RegionIsoAdapter::make_synthetic_header("GVFE08", 0u, 0u, "Viewtiful Joe");
    const auto res_e = VjV8RegionIsoAdapter::parse_header_fingerprint(hdr_e.data(), hdr_e.size());
    assert(res_e.valid);
    assert(res_e.profile.region == VjV8RegionKind::NtscU_GVFE08);
    assert(!res_e.profile.sweet_mode_enabled);
    assert(res_e.profile.default_locale == "en-US");

    // 3. GVFP08 (PAL, 50/60Hz selectable)
    const auto hdr_p = VjV8RegionIsoAdapter::make_synthetic_header("GVFP08", 0u, 0u, "Viewtiful Joe PAL");
    const auto res_p = VjV8RegionIsoAdapter::parse_header_fingerprint(hdr_p.data(), hdr_p.size());
    assert(res_p.valid);
    assert(res_p.profile.region == VjV8RegionKind::Pal_GVFP08);
    assert(res_p.profile.pal_50hz_selectable);

    // 4. Reject bad magic, unsupported GameID, and truncated header
    auto bad_magic = hdr_j;
    bad_magic[0x1Cu] = 0x00u;
    const auto res_bad_magic = VjV8RegionIsoAdapter::parse_header_fingerprint(bad_magic.data(), bad_magic.size());
    assert(!res_bad_magic.valid && res_bad_magic.error == VjV8IsoValidationError::InvalidGcMagic);

    const auto hdr_other = VjV8RegionIsoAdapter::make_synthetic_header("GALE08", 0u, 0u, "Other Game");
    const auto res_other = VjV8RegionIsoAdapter::parse_header_fingerprint(hdr_other.data(), hdr_other.size());
    assert(!res_other.valid && res_other.error == VjV8IsoValidationError::UnsupportedGameId);

    const auto res_short = VjV8RegionIsoAdapter::parse_header_fingerprint(hdr_j.data(), 16u);
    assert(!res_short.valid && res_short.error == VjV8IsoValidationError::TruncatedHeader);

    std::cout << "[PASS] test_v8_region_iso_adapter (GVFJ08/GVFE08/GVFP08 + negative checks OK)\n";
    return 0;
}
